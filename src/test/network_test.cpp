#include <engine/client/snapshot_timing.h>
#include <engine/shared/network.h>

#include <gtest/gtest.h>

static int UnpackUncompressedPacket(int Size, CNetPacketConstruct *pPacket, bool AllowDecompression = true)
{
	unsigned char aBuffer[NET_MAX_PACKETSIZE] = {};
	aBuffer[0] = 0; // no flags, ack 0
	aBuffer[1] = 0; // ack 0
	aBuffer[2] = 1; // one chunk
	bool Sixup = false;
	return CNetBase::UnpackPacket(aBuffer, Size, pPacket, Sixup, AllowDecompression);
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

TEST(Network, UnpackMaximumUncompressedPacket)
{
	CNetPacketConstruct Packet;
	EXPECT_EQ(UnpackUncompressedPacket(NET_PACKETHEADERSIZE + (int)sizeof(Packet.m_aChunkData), &Packet), 0);
	EXPECT_EQ(Packet.m_DataSize, (int)sizeof(Packet.m_aChunkData));
	EXPECT_EQ(UnpackUncompressedPacket(NET_MAX_PACKETSIZE, &Packet), 0);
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
