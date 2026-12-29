#include <base/net.h>
#include <base/secure.h>
#include <engine/client/snapshot_timing.h>
#include <engine/client/link_probe.h>
#include <engine/shared/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

static int UnpackUncompressedPacket(int Size, CNetPacketConstruct *pPacket, bool AllowDecompression = true)
{
	unsigned char aBuffer[NET_MAX_PACKETSIZE] = {};
	aBuffer[0] = 0; // no flags, ack 0
	aBuffer[1] = 0; // ack 0
	aBuffer[2] = 1; // one chunk
	bool Sixup = false;
	return CNetBase::UnpackPacket(aBuffer, Size, pPacket, Sixup, AllowDecompression);
}

namespace
{
constexpr int64_t PROBE_REPLAY_FREQUENCY = 1000;
constexpr int64_t PROBE_REPLAY_INTERVAL_MS = 500;

uint64_t ReplayProbeOutcomes(const std::array<bool, 6> &aUnconfirmed)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);

	int ProbeIndex = 0;
	int MaxUnconfirmedStreak = 0;
	const int64_t EndTime = ((int64_t)aUnconfirmed.size() - 1) * PROBE_REPLAY_INTERVAL_MS + 2 * PROBE_REPLAY_FREQUENCY;
	for(int64_t Now = 0; Now <= EndTime; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(ProbeIndex < (int)aUnconfirmed.size() && Now == ProbeIndex * PROBE_REPLAY_INTERVAL_MS)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex;
			const bool Recorded = Tracker.RecordSent(Id, Now);
			EXPECT_TRUE(Recorded);
			if(Recorded && !aUnconfirmed[ProbeIndex])
				EXPECT_TRUE(Tracker.Confirm(Id, Now));
			ProbeIndex++;
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
		if(Tracker.UnconfirmedStreak() > MaxUnconfirmedStreak)
			MaxUnconfirmedStreak = Tracker.UnconfirmedStreak();
	}

	EXPECT_EQ(ProbeIndex, (int)aUnconfirmed.size());
	EXPECT_EQ(Tracker.TotalSamples(), aUnconfirmed.size());
	EXPECT_EQ(Tracker.UnconfirmedStreak(), 0);
	return MaxUnconfirmedStreak;
}
}

static int UnpackCompressedPacket(CNetPacketConstruct *pPacket, bool AllowDecompression, bool *pDecompressed = nullptr, int PayloadSize = 64)
{
	CNetBase::Init();

	const unsigned char aPayload[4 * NET_MAX_PACKETSIZE] = {};
	unsigned char aBuffer[NET_MAX_PACKETSIZE] = {};
	aBuffer[0] = (NET_PACKETFLAG_COMPRESSION << 2) & 0xfc; // compression, ack 0
	aBuffer[1] = 0; // ack 0
	aBuffer[2] = 1; // one chunk
	const int CompressedSize = CNetBase::Compress(aPayload, PayloadSize,
		&aBuffer[NET_PACKETHEADERSIZE], NET_MAX_PACKETSIZE - NET_PACKETHEADERSIZE);
	bool Sixup = false;
	return CNetBase::UnpackPacket(aBuffer, NET_PACKETHEADERSIZE + CompressedSize, pPacket, Sixup, AllowDecompression, nullptr, nullptr, pDecompressed);
}

TEST(Network, ProbeScheduleJitterRemainsNearTwoSamplesPerSecond)
{
	int TotalIntervalMs = 0;
	int MinimumIntervalMs = 1000;
	int MaximumIntervalMs = 0;
	for(int RandomByte = 0; RandomByte <= 255; RandomByte++)
	{
		const int IntervalMs = LinkProbeIntervalMs((unsigned char)RandomByte);
		EXPECT_GE(IntervalMs, 350);
		EXPECT_LE(IntervalMs, 650);
		TotalIntervalMs += IntervalMs;
		MinimumIntervalMs = std::min(MinimumIntervalMs, IntervalMs);
		MaximumIntervalMs = std::max(MaximumIntervalMs, IntervalMs);
	}
	EXPECT_EQ(MinimumIntervalMs, 350);
	EXPECT_EQ(MaximumIntervalMs, 650);
	EXPECT_EQ(TotalIntervalMs, 256 * 500);
}

TEST(Network, UnpackMaximumUncompressedPacket)
{
	CNetPacketConstruct Packet;
	EXPECT_EQ(UnpackUncompressedPacket(NET_PACKETHEADERSIZE + (int)sizeof(Packet.m_aChunkData), &Packet), 0);
	EXPECT_EQ(Packet.m_DataSize, (int)sizeof(Packet.m_aChunkData));
	EXPECT_EQ(UnpackUncompressedPacket(NET_MAX_PACKETSIZE, &Packet), 0);
}

TEST(Network, DeterministicProbeReplayDistinguishesBurstFromScatteredFailures)
{
	const uint64_t BurstStreak = ReplayProbeOutcomes({false, false, true, true, true, false});
	const uint64_t ScatteredStreak = ReplayProbeOutcomes({true, false, true, false, true, false});

	EXPECT_EQ(BurstStreak, 3);
	EXPECT_EQ(ScatteredStreak, 1);
}

TEST(Network, ProbeStreakResetsWhenClientStalls)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	Tracker.OnFrame(0, PROBE_REPLAY_FREQUENCY);

	for(int ProbeIndex = 0; ProbeIndex < 3; ProbeIndex++)
	{
		const int64_t SentTime = ProbeIndex * PROBE_REPLAY_INTERVAL_MS;
		CUuid Id{};
		Id.m_aData[0] = (unsigned char)ProbeIndex;
		ASSERT_TRUE(Tracker.RecordSent(Id, SentTime));
		Tracker.Update(SentTime + 2 * PROBE_REPLAY_FREQUENCY, PROBE_REPLAY_FREQUENCY);
	}
	ASSERT_EQ(Tracker.UnconfirmedStreak(), 3);

	Tracker.OnFrame(3 * PROBE_REPLAY_FREQUENCY + PROBE_REPLAY_FREQUENCY / 4 + 1, PROBE_REPLAY_FREQUENCY);
	EXPECT_EQ(Tracker.UnconfirmedStreak(), 0);
}

TEST(Network, ThreeConsecutiveProbeTimeoutsEscalateCopiesWithoutStableEstimate)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	int ProbeIndex = 0;

	for(int64_t Now = 0; Now <= 3 * PROBE_REPLAY_FREQUENCY; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(Now < 3 * PROBE_REPLAY_INTERVAL_MS && Now % PROBE_REPLAY_INTERVAL_MS == 0)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex++;
			ASSERT_TRUE(Tracker.RecordSent(Id, Now));
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
	}

	EXPECT_FALSE(Tracker.HasEstimate());
	EXPECT_FALSE(Tracker.HasStableEstimate());
	EXPECT_EQ(Tracker.UnconfirmedStreak(), 3);
	EXPECT_EQ(Tracker.Copies(3, 1, 1.0f, 5.0f, 30, 3 * PROBE_REPLAY_FREQUENCY, PROBE_REPLAY_FREQUENCY), 3);
}

TEST(Network, TwoRecentProbeTimeoutsEscalateCopiesBeforeStableWindow)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	int ProbeIndex = 0;

	for(int64_t Now = 0; Now <= 9 * PROBE_REPLAY_FREQUENCY / 2; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(ProbeIndex < 6 && Now == ProbeIndex * PROBE_REPLAY_INTERVAL_MS)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex;
			ASSERT_TRUE(Tracker.RecordSent(Id, Now));
			if(ProbeIndex != 0 && ProbeIndex != 2)
				ASSERT_TRUE(Tracker.Confirm(Id, Now));
			ProbeIndex++;
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
	}

	EXPECT_EQ(ProbeIndex, 6);
	EXPECT_TRUE(Tracker.HasEstimate());
	EXPECT_FALSE(Tracker.HasStableEstimate());
	EXPECT_EQ(Tracker.UnconfirmedStreak(), 0);
	EXPECT_FLOAT_EQ(Tracker.UnconfirmedPercent(), 100.0f / 3.0f);
	EXPECT_EQ(Tracker.Copies(3, 1, 1.0f, 5.0f, 30, 9 * PROBE_REPLAY_FREQUENCY / 2, PROBE_REPLAY_FREQUENCY), 3);
}

TEST(Network, OneRecentProbeTimeoutRaisesCopiesOnlyToDouble)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	int ProbeIndex = 0;

	for(int64_t Now = 0; Now <= 9 * PROBE_REPLAY_FREQUENCY / 2; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(ProbeIndex < 6 && Now == ProbeIndex * PROBE_REPLAY_INTERVAL_MS)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex;
			ASSERT_TRUE(Tracker.RecordSent(Id, Now));
			if(ProbeIndex > 0)
				ASSERT_TRUE(Tracker.Confirm(Id, Now));
			ProbeIndex++;
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
	}

	ASSERT_EQ(ProbeIndex, 6);
	ASSERT_TRUE(Tracker.HasEstimate());
	ASSERT_FALSE(Tracker.HasStableEstimate());
	EXPECT_FLOAT_EQ(Tracker.UnconfirmedPercent(), 100.0f / 6.0f);
	EXPECT_EQ(Tracker.Copies(3, 1, 1.0f, 5.0f, 30, 9 * PROBE_REPLAY_FREQUENCY / 2, PROBE_REPLAY_FREQUENCY), 2);
}

TEST(Network, OneStableProbeTimeoutDoesNotEscalateToTripleCopies)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	int ProbeIndex = 0;
	int Copies = 1;

	for(int64_t Now = 0; Now <= 12 * PROBE_REPLAY_FREQUENCY; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(ProbeIndex < 20 && Now == ProbeIndex * PROBE_REPLAY_INTERVAL_MS)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex;
			ASSERT_TRUE(Tracker.RecordSent(Id, Now));
			if(ProbeIndex > 0)
				ASSERT_TRUE(Tracker.Confirm(Id, Now));
			ProbeIndex++;
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
		Copies = Tracker.Copies(3, 1, 1.0f, 5.0f, 30, Now, PROBE_REPLAY_FREQUENCY);
	}

	EXPECT_EQ(ProbeIndex, 20);
	EXPECT_TRUE(Tracker.HasStableEstimate());
	EXPECT_EQ(Tracker.StableWindowSamples(), 17);
	EXPECT_NEAR(Tracker.StableUnconfirmedPercent(), 100.0f / 17.0f, 0.01f);
	EXPECT_EQ(Copies, 2);
}

TEST(Network, TwoStableProbeTimeoutsEscalateToTripleCopies)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	int ProbeIndex = 0;
	int Copies = 1;

	for(int64_t Now = 0; Now <= 12 * PROBE_REPLAY_FREQUENCY; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(ProbeIndex < 20 && Now == ProbeIndex * PROBE_REPLAY_INTERVAL_MS)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex;
			ASSERT_TRUE(Tracker.RecordSent(Id, Now));
			if(ProbeIndex != 0 && ProbeIndex != 10)
				ASSERT_TRUE(Tracker.Confirm(Id, Now));
			ProbeIndex++;
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
		Copies = Tracker.Copies(3, 1, 1.0f, 5.0f, 30, Now, PROBE_REPLAY_FREQUENCY);
	}

	EXPECT_EQ(ProbeIndex, 20);
	EXPECT_TRUE(Tracker.HasStableEstimate());
	EXPECT_EQ(Tracker.StableWindowSamples(), 17);
	EXPECT_NEAR(Tracker.StableUnconfirmedPercent(), 200.0f / 17.0f, 0.01f);
	EXPECT_EQ(Copies, 3);
}

TEST(Network, RecentProbeWindowDoesNotDowngradeBeforeStableEstimate)
{
	CLinkProbeTracker Tracker;
	Tracker.Reset(0);
	int ProbeIndex = 0;
	int Copies = 1;

	for(int64_t Now = 0; Now <= 17 * PROBE_REPLAY_FREQUENCY / 2; Now += 100)
	{
		Tracker.OnFrame(Now, PROBE_REPLAY_FREQUENCY);
		if(ProbeIndex < 12 && Now == ProbeIndex * PROBE_REPLAY_INTERVAL_MS)
		{
			CUuid Id{};
			Id.m_aData[0] = (unsigned char)ProbeIndex;
			ASSERT_TRUE(Tracker.RecordSent(Id, Now));
			if(ProbeIndex >= 3)
				ASSERT_TRUE(Tracker.Confirm(Id, Now));
			ProbeIndex++;
		}
		Tracker.Update(Now, PROBE_REPLAY_FREQUENCY);
		Copies = Tracker.Copies(3, 1, 100.0f, 100.0f, 0, Now, PROBE_REPLAY_FREQUENCY);
	}

	EXPECT_EQ(ProbeIndex, 12);
	EXPECT_TRUE(Tracker.HasEstimate());
	EXPECT_FALSE(Tracker.HasStableEstimate());
	EXPECT_FLOAT_EQ(Tracker.UnconfirmedPercent(), 25.0f);
	EXPECT_EQ(Copies, 3);
}

TEST(Network, SpreadModeSendsAtMostOneCopyFromBatchPerFlush)
{
	NETADDR Target = {};
	ASSERT_FALSE(net_addr_from_str(&Target, "127.0.0.1"));

	NETADDR BindAddress = {};
	BindAddress.type = NETTYPE_IPV4;
	NETSOCKET Sender = net_udp_create(BindAddress);
	ASSERT_TRUE(Sender);

	NETSOCKET Receiver;
	do
	{
		BindAddress.port = secure_rand_below(65535 - 1024) + 1024;
		Receiver = net_udp_create(BindAddress);
	} while(!Receiver);

	Target.port = BindAddress.port;

	const int PreviousSpreadMs = g_NetDupSpreadMs;
	const int64_t PreviousDeferred = g_NetDupCopiesDeferred;
	g_NetDupSpreadMs = 4;
	net_dup_clear_copies();
	net_dup_flush_copies(time_get());
	EXPECT_EQ(net_udp_send(Sender, &Target, "dup", 3, 3), 3);

	NETADDR From;
	unsigned char *pData = nullptr;
	EXPECT_EQ(net_socket_read_wait(Receiver, std::chrono::seconds(1)), 1);
	EXPECT_EQ(net_udp_recv(Receiver, &From, &pData), 3);

	const int64_t FirstFlush = time_get() + time_freq() / 20;
	net_dup_flush_copies(FirstFlush);
	EXPECT_EQ(net_socket_read_wait(Receiver, std::chrono::milliseconds(10)), 1);
	EXPECT_EQ(net_udp_recv(Receiver, &From, &pData), 3);
	EXPECT_EQ(net_socket_read_wait(Receiver, std::chrono::nanoseconds::zero()), 0);
	EXPECT_EQ(g_NetDupCopiesDeferred, PreviousDeferred + 1);

	const int64_t SecondFlush = time_get() + time_freq() / 20;
	net_dup_flush_copies(SecondFlush);
	EXPECT_EQ(net_socket_read_wait(Receiver, std::chrono::milliseconds(10)), 1);
	EXPECT_EQ(net_udp_recv(Receiver, &From, &pData), 3);
	EXPECT_EQ(net_socket_read_wait(Receiver, std::chrono::nanoseconds::zero()), 0);
	EXPECT_EQ(g_NetDupCopiesDeferred, PreviousDeferred + 1);

	net_dup_clear_copies();
	g_NetDupSpreadMs = PreviousSpreadMs;
	net_udp_close(Receiver);
	net_udp_close(Sender);
}

TEST(Network, NewPacketCancelsOlderCopiesOnlyForSamePeer)
{
	NETADDR SenderAddress = {};
	SenderAddress.type = NETTYPE_IPV4;
	NETSOCKET Sender = net_udp_create(SenderAddress);
	ASSERT_TRUE(Sender);

	NETADDR BindAddressA = {};
	BindAddressA.type = NETTYPE_IPV4;
	NETSOCKET ReceiverA;
	do
	{
		BindAddressA.port = secure_rand_below(65535 - 1024) + 1024;
		ReceiverA = net_udp_create(BindAddressA);
	} while(!ReceiverA);

	NETADDR BindAddressB = {};
	BindAddressB.type = NETTYPE_IPV4;
	NETSOCKET ReceiverB;
	do
	{
		BindAddressB.port = secure_rand_below(65535 - 1024) + 1024;
		ReceiverB = net_udp_create(BindAddressB);
	} while(!ReceiverB);

	NETADDR TargetA = {};
	ASSERT_FALSE(net_addr_from_str(&TargetA, "127.0.0.1"));
	TargetA.port = BindAddressA.port;
	NETADDR TargetB = {};
	ASSERT_FALSE(net_addr_from_str(&TargetB, "127.0.0.1"));
	TargetB.port = BindAddressB.port;

	const int PreviousCopies = g_NetDupUpstream;
	const int PreviousSpreadMs = g_NetDupSpreadMs;
	net_dup_clear_copies();
	net_dup_flush_copies(time_get());
	g_NetDupUpstream = 3;
	g_NetDupSpreadMs = 4;
	CNetBase::Init();

	const int64_t DroppedBefore = g_NetDupCopiesDropped;
	const int64_t SentBefore = g_NetDupCopiesSent;
	const int64_t QueuedBefore = g_NetDupCopiesQueued;
	auto SendPacket = [&](NETADDR *pTarget, unsigned char Payload, bool HasNonVitalChunks) {
		CNetPacketConstruct Packet = {};
		Packet.m_NumChunks = 1;
		Packet.m_DataSize = 1;
		Packet.m_HasNonVitalChunks = HasNonVitalChunks;
		Packet.m_aChunkData[0] = Payload;
		CNetBase::SendPacket(Sender, pTarget, &Packet, NET_SECURITY_TOKEN_UNSUPPORTED);
	};

	SendPacket(&TargetA, 1, true);
	SendPacket(&TargetB, 2, true);
	SendPacket(&TargetA, 3, true);
	EXPECT_EQ(g_NetDupCopiesQueued, QueuedBefore + 6);
	EXPECT_EQ(g_NetDupCopiesDropped, DroppedBefore + 2);

	const int64_t FirstFlush = time_get() + time_freq() / 20;
	net_dup_flush_copies(FirstFlush);
	net_dup_flush_copies(FirstFlush + time_freq() / 20);
	EXPECT_EQ(g_NetDupCopiesSent, SentBefore + 4);

	const int64_t QueuedAfterNonVital = g_NetDupCopiesQueued;
	const int64_t SentAfterNonVital = g_NetDupCopiesSent;
	SendPacket(&TargetA, 4, false);
	EXPECT_EQ(g_NetDupCopiesQueued, QueuedAfterNonVital);
	EXPECT_EQ(g_NetDupCopiesSent, SentAfterNonVital);

	net_dup_clear_copies();
	g_NetDupUpstream = PreviousCopies;
	g_NetDupSpreadMs = PreviousSpreadMs;
	net_udp_close(ReceiverB);
	net_udp_close(ReceiverA);
	net_udp_close(Sender);
}

TEST(Network, UnpackOversizedUncompressedPacket)
{
	CNetPacketConstruct Packet;
	EXPECT_EQ(UnpackUncompressedPacket(NET_PACKETHEADERSIZE + (int)sizeof(Packet.m_aChunkData) + 1, &Packet), -1);
}

TEST(Network, UnpackCompressedPacket)
{
	CNetPacketConstruct Packet;
	bool Decompressed = false;
	EXPECT_EQ(UnpackCompressedPacket(&Packet, true, &Decompressed), 0);
	EXPECT_EQ(Packet.m_DataSize, 64);
	EXPECT_TRUE(Decompressed);
}

TEST(Network, UnpackCompressedPacketWithoutDecompression)
{
	CNetPacketConstruct Packet;
	bool Decompressed = true;
	EXPECT_EQ(UnpackCompressedPacket(&Packet, false, &Decompressed), -1);
	EXPECT_FALSE(Decompressed);
}

TEST(Network, UnpackOversizedCompressedPacket)
{
	// Decoding data that does not fit the packet buffer costs the same, so it counts
	// as a decompression all the same.
	CNetPacketConstruct Packet;
	bool Decompressed = false;
	EXPECT_EQ(UnpackCompressedPacket(&Packet, true, &Decompressed, (int)sizeof(Packet.m_aChunkData) + 1), -1);
	EXPECT_TRUE(Decompressed);
}

TEST(Network, UnpackUncompressedPacketWithoutDecompression)
{
	CNetPacketConstruct Packet;
	EXPECT_EQ(UnpackUncompressedPacket(NET_MAX_PACKETSIZE, &Packet, false), 0);
}

TEST(Network, UnpackChunks)
{
	// Three non-vital chunks of different sizes, each filled with its own byte.
	constexpr int NumChunks = 3;
	const int aSizes[NumChunks] = {1, 100, 7};

	CNetPacketConstruct Packet = {};
	Packet.m_NumChunks = NumChunks;
	unsigned char *pData = Packet.m_aChunkData;
	for(int i = 0; i < NumChunks; i++)
	{
		CNetChunkHeader Header;
		Header.m_Flags = 0;
		Header.m_Size = aSizes[i];
		Header.m_Sequence = 0;
		pData = Header.Pack(pData);
		memset(pData, i, aSizes[i]);
		pData += aSizes[i];
	}
	Packet.m_DataSize = (int)(pData - Packet.m_aChunkData);

	CNetConnection Connection;
	Connection.m_Sixup = false;

	CPacketChunkUnpacker Unpacker;
	constexpr int64_t ReceiveTimeNs = 123456789;
	Unpacker.FeedPacket(NETADDR{}, Packet, &Connection, 0, ReceiveTimeNs);
	for(int i = 0; i < NumChunks; i++)
	{
		CNetChunk Chunk;
		int64_t ChunkReceiveTimeNs = 0;
		ASSERT_TRUE(Unpacker.UnpackNextChunk(&Chunk, &ChunkReceiveTimeNs));
		EXPECT_EQ(ChunkReceiveTimeNs, ReceiveTimeNs);
		EXPECT_EQ(Chunk.m_DataSize, aSizes[i]);
		for(int j = 0; j < Chunk.m_DataSize; j++)
		{
			EXPECT_EQ(((const unsigned char *)Chunk.m_pData)[j], i);
		}
	}
	CNetChunk Chunk;
	int64_t NoChunkReceiveTimeNs = -1;
	EXPECT_FALSE(Unpacker.UnpackNextChunk(&Chunk, &NoChunkReceiveTimeNs));
	EXPECT_EQ(NoChunkReceiveTimeNs, 0);
}

TEST(SnapshotTiming, AggregatesStageTimingsAndBurstCounts)
{
	CSnapshotTimingTracker Tracker;
	Tracker.Reset(0);

	CSnapshotTimingSummary Summary;
	Tracker.BeginFrame();
	Tracker.RecordValidatedSnapshot(100000000, 10);
	Tracker.RecordSnapshotDecode(400000);
	Tracker.RecordValidatedSnapshot(200000000, 12);
	Tracker.RecordSnapshotDecode(600000);
	Tracker.RecordSnapshotApply(200000);
	Tracker.RecordSnapshotApply(800000);
	Tracker.RecordUpdatePrediction(300000);
	Tracker.RecordUpdatePrediction(700000);
	Tracker.RecordRepredict(5000000);
	EXPECT_FALSE(Tracker.EndFrame(500000000, &Summary));

	Tracker.BeginFrame();
	Tracker.RecordValidatedSnapshot(650000000, 14);
	Tracker.RecordSnapshotDecode(2000000);
	Tracker.RecordUpdatePrediction(2000000);
	Tracker.RecordRepredict(9000000);
	ASSERT_TRUE(Tracker.EndFrame(1100000000, &Summary));

	EXPECT_EQ(Summary.m_ValidatedSnapshots, 3);
	EXPECT_EQ(Summary.m_DequeueIntervals, 2);
	EXPECT_EQ(Summary.m_AvgDequeueIntervalUs, 275000);
	EXPECT_EQ(Summary.m_MaxDequeueIntervalUs, 450000);
	EXPECT_EQ(Summary.m_DecodeSamples, 3);
	EXPECT_EQ(Summary.m_AvgDecodeUs, 1000);
	EXPECT_EQ(Summary.m_MaxDecodeUs, 2000);
	EXPECT_EQ(Summary.m_SnapshotApplySamples, 2);
	EXPECT_EQ(Summary.m_AvgSnapshotApplyUs, 500);
	EXPECT_EQ(Summary.m_MaxSnapshotApplyUs, 800);
	EXPECT_EQ(Summary.m_UpdatePredictionSamples, 3);
	EXPECT_EQ(Summary.m_AvgUpdatePredictionUs, 1000);
	EXPECT_EQ(Summary.m_MaxUpdatePredictionUs, 2000);
	EXPECT_EQ(Summary.m_MaxSnapshotsPerFrame, 2);
	EXPECT_EQ(Summary.m_MaxSnapshotApplyPerFrame, 2);
	EXPECT_EQ(Summary.m_MaxUpdatePredictionPerFrame, 2);
	EXPECT_EQ(Summary.m_RepredictSamples, 2);
	EXPECT_EQ(Summary.m_AvgRepredictUs, 7000);
	EXPECT_EQ(Summary.m_MaxRepredictUs, 9000);
	EXPECT_EQ(Summary.m_MaxRepredictPerFrame, 1);
}

TEST(SnapshotTiming, AggregatesFrameIntervalsAndNetworkWork)
{
	CSnapshotTimingTracker Tracker;
	Tracker.Reset(0);

	CSnapshotTimingSummary Summary;
	Tracker.BeginFrame();
	Tracker.RecordFrameStart(100000000);
	Tracker.RecordNetworkChunk();
	Tracker.RecordNetworkChunk();
	Tracker.RecordPumpNetwork(500000);
	EXPECT_FALSE(Tracker.EndFrame(300000000, &Summary));

	Tracker.BeginFrame();
	Tracker.RecordFrameStart(150000000);
	Tracker.RecordNetworkChunk();
	Tracker.RecordNetworkChunk();
	Tracker.RecordNetworkChunk();
	Tracker.RecordPumpNetwork(1500000);
	ASSERT_TRUE(Tracker.EndFrame(1100000000, &Summary));

	EXPECT_EQ(Summary.m_FrameIntervalSamples, 1);
	EXPECT_EQ(Summary.m_AvgFrameIntervalUs, 50000);
	EXPECT_EQ(Summary.m_MaxFrameIntervalUs, 50000);
	EXPECT_EQ(Summary.m_PumpNetworkSamples, 2);
	EXPECT_EQ(Summary.m_AvgPumpNetworkUs, 1000);
	EXPECT_EQ(Summary.m_MaxPumpNetworkUs, 1500);
	EXPECT_EQ(Summary.m_MaxNetworkChunksPerFrame, 3);
}

TEST(SnapshotTiming, WidestDequeueGapKeepsOnlyItsOwnFrame)
{
	// Identical snapshot dequeue times and window maxima, different local evidence.
	for(const bool BurstAtGap : {false, true})
	{
		CSnapshotTimingTracker Tracker;
		Tracker.Reset(0);
		CSnapshotTimingSummary Summary;
		Tracker.BeginFrame();
		Tracker.RecordFrameStart(1000000);
		Tracker.RecordValidatedSnapshot(1000000, 10);
		EXPECT_FALSE(Tracker.EndFrame(2000000, &Summary));

		if(!BurstAtGap)
		{
			for(int64_t FrameNs = 11000000; FrameNs < 211000000; FrameNs += 10000000)
			{
				Tracker.BeginFrame();
				Tracker.RecordFrameStart(FrameNs);
				EXPECT_FALSE(Tracker.EndFrame(FrameNs + 1000000, &Summary));
			}
		}
		Tracker.BeginFrame();
		Tracker.RecordFrameStart(211000000);
		Tracker.RecordValidatedSnapshot(211000000, 16);
		if(BurstAtGap)
			Tracker.RecordValidatedSnapshot(211000000, 18); // Another chunk in the same datagram.
		for(int i = 0; i < (BurstAtGap ? 4 : 1); i++)
			Tracker.RecordNetworkChunk();
		Tracker.RecordPumpNetwork(BurstAtGap ? 7000000 : 1000000);
		EXPECT_FALSE(Tracker.EndFrame(219000000, &Summary));

		Tracker.BeginFrame();
		Tracker.RecordFrameStart(BurstAtGap ? 221000000 : 421000000);
		for(int i = 0; i < (BurstAtGap ? 1 : 4); i++)
			Tracker.RecordNetworkChunk();
		Tracker.RecordPumpNetwork(BurstAtGap ? 1000000 : 7000000);
		ASSERT_TRUE(Tracker.EndFrame(1000000000, &Summary));
		EXPECT_EQ(Summary.m_MaxDequeueIntervalUs, 210000);
		EXPECT_EQ(Summary.m_MaxFrameIntervalUs, 210000);
		EXPECT_EQ(Summary.m_MaxNetworkChunksPerFrame, 4);
		EXPECT_EQ(Summary.m_MaxPumpNetworkUs, 7000);
		EXPECT_EQ(Summary.m_WidestGapFrame.m_FrameIntervalUs, BurstAtGap ? 210000 : 10000);
		EXPECT_EQ(Summary.m_WidestGapFrame.m_Chunks, BurstAtGap ? 4 : 1);
		EXPECT_EQ(Summary.m_WidestGapFrame.m_Snapshots, BurstAtGap ? 2 : 1);
		EXPECT_EQ(Summary.m_WidestGapFrame.m_PumpUs, BurstAtGap ? 7000 : 1000);
		EXPECT_EQ(Summary.m_WidestGapFrame.m_FromTick, 10);
		EXPECT_EQ(Summary.m_WidestGapFrame.m_ToTick, 16);
	}
}

TEST(SnapshotTiming, MissingStampsAndResetsBreakTheValidatedTickPair)
{
	CSnapshotTimingTracker Tracker;
	CSnapshotTimingSummary Summary;
	Tracker.Reset(0);
	Tracker.RecordValidatedSnapshot(100000000, 10);
	ASSERT_TRUE(Tracker.EndFrame(1000000000, &Summary));
	EXPECT_EQ(Summary.m_DequeueIntervals, 0);

	// A window boundary alone must not break a pair. A zero-length gap is valid.
	Tracker.RecordValidatedSnapshot(100000000, 12);
	ASSERT_TRUE(Tracker.EndFrame(2000000000, &Summary));
	EXPECT_EQ(Summary.m_DequeueIntervals, 1);
	EXPECT_EQ(Summary.m_MaxDequeueIntervalUs, 0);
	EXPECT_EQ(Summary.m_WidestGapFrame.m_FromTick, 10);
	EXPECT_EQ(Summary.m_WidestGapFrame.m_ToTick, 12);

	Tracker.RecordValidatedSnapshot(0, 14);
	Tracker.RecordValidatedSnapshot(2100000000, 16);
	ASSERT_TRUE(Tracker.EndFrame(3000000000, &Summary));
	EXPECT_EQ(Summary.m_DequeueIntervals, 0);
	EXPECT_EQ(Summary.m_WidestGapFrame.m_FromTick, -1);

	Tracker.Reset(3000000000);
	Tracker.RecordValidatedSnapshot(3100000000, 100);
	ASSERT_TRUE(Tracker.EndFrame(4000000000LL, &Summary));
	EXPECT_EQ(Summary.m_DequeueIntervals, 0);
	EXPECT_EQ(Summary.m_WidestGapFrame.m_ToTick, -1);
}

TEST(SnapshotTiming, EmptyWindowDoesNotInventDiagnosticSamples)
{
	CSnapshotTimingTracker Tracker;
	Tracker.Reset(0);

	CSnapshotTimingSummary Summary;
	Tracker.BeginFrame();
	ASSERT_TRUE(Tracker.EndFrame(1000000000, &Summary));

	EXPECT_EQ(Summary.m_FrameIntervalSamples, 0);
	EXPECT_EQ(Summary.m_PumpNetworkSamples, 0);
	EXPECT_EQ(Summary.m_MaxNetworkChunksPerFrame, 0);
}
