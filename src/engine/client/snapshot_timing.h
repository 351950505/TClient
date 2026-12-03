#ifndef ENGINE_CLIENT_SNAPSHOT_TIMING_H
#define ENGINE_CLIENT_SNAPSHOT_TIMING_H

#include <algorithm>
#include <cstdint>

// The update in which the later validated snapshot was dequeued. Its pump
// duration includes all connections; chunk and snapshot counts are for the selected one.
class CSnapshotDequeueGapFrame
{
public:
	int m_FromTick = -1;
	int m_ToTick = -1;
	int64_t m_FrameIntervalUs = -1;
	int64_t m_PumpUs = -1;
	int m_Chunks = 0;
	int m_Snapshots = 0;
};

class CSnapshotTimingSummary
{
public:
	CSnapshotDequeueGapFrame m_WidestGapFrame;
	int m_ValidatedSnapshots = 0;
	int m_DequeueIntervals = 0;
	int64_t m_AvgDequeueIntervalUs = 0;
	int64_t m_MaxDequeueIntervalUs = 0;
	int m_DecodeSamples = 0;
	int64_t m_AvgDecodeUs = 0;
	int64_t m_MaxDecodeUs = 0;
	int m_SnapshotApplySamples = 0;
	int64_t m_AvgSnapshotApplyUs = 0;
	int64_t m_MaxSnapshotApplyUs = 0;
	int m_UpdatePredictionSamples = 0;
	int64_t m_AvgUpdatePredictionUs = 0;
	int64_t m_MaxUpdatePredictionUs = 0;
	int m_RepredictSamples = 0;
	int64_t m_AvgRepredictUs = 0;
	int64_t m_MaxRepredictUs = 0;
	int m_MaxSnapshotsPerFrame = 0;
	int m_MaxSnapshotApplyPerFrame = 0;
	int m_MaxUpdatePredictionPerFrame = 0;
	int m_MaxRepredictPerFrame = 0;
	int m_FrameIntervalSamples = 0;
	int64_t m_AvgFrameIntervalUs = 0;
	int64_t m_MaxFrameIntervalUs = 0;
	int m_PumpNetworkSamples = 0;
	int64_t m_AvgPumpNetworkUs = 0;
	int64_t m_MaxPumpNetworkUs = 0;
	int m_MaxNetworkChunksPerFrame = 0;
	int64_t m_WindowDurationMs = 0;
};

// Bounded per-window aggregates for opt-in snapshot timing diagnostics.
class CSnapshotTimingTracker
{
	int64_t m_WindowStartNs = -1;
	int64_t m_LastSnapshotDequeueNs = -1;
	int m_LastSnapshotTick = -1;
	int64_t m_LastFrameStartNs = -1;

	int m_ValidatedSnapshots = 0;
	int m_DequeueIntervals = 0;
	int64_t m_TotalDequeueIntervalNs = 0;
	int64_t m_MaxDequeueIntervalNs = 0;
	int m_DecodeSamples = 0;
	int64_t m_TotalDecodeNs = 0;
	int64_t m_MaxDecodeNs = 0;
	int m_SnapshotApplySamples = 0;
	int64_t m_TotalSnapshotApplyNs = 0;
	int64_t m_MaxSnapshotApplyNs = 0;
	int m_UpdatePredictionSamples = 0;
	int64_t m_TotalUpdatePredictionNs = 0;
	int64_t m_MaxUpdatePredictionNs = 0;
	int m_RepredictSamples = 0;
	int64_t m_TotalRepredictNs = 0;
	int64_t m_MaxRepredictNs = 0;
	int m_FrameIntervalSamples = 0;
	int64_t m_TotalFrameIntervalNs = 0;
	int64_t m_MaxFrameIntervalNs = 0;
	int m_PumpNetworkSamples = 0;
	int64_t m_TotalPumpNetworkNs = 0;
	int64_t m_MaxPumpNetworkNs = 0;

	int m_FrameSnapshots = 0;
	int64_t m_FrameIntervalNs = -1;
	int64_t m_FramePumpUs = -1;
	bool m_FrameHasWidestGap = false;
	CSnapshotDequeueGapFrame m_WidestGapFrame;
	int m_FrameSnapshotApply = 0;
	int m_FrameUpdatePrediction = 0;
	int m_FrameRepredict = 0;
	int m_FrameNetworkChunks = 0;
	int m_MaxSnapshotsPerFrame = 0;
	int m_MaxSnapshotApplyPerFrame = 0;
	int m_MaxUpdatePredictionPerFrame = 0;
	int m_MaxRepredictPerFrame = 0;
	int m_MaxNetworkChunksPerFrame = 0;

	static void AddSample(int64_t DurationNs, int &Count, int64_t &TotalNs, int64_t &MaxNs)
	{
		DurationNs = std::max<int64_t>(DurationNs, 0);
		Count++;
		TotalNs += DurationNs;
		MaxNs = std::max(MaxNs, DurationNs);
	}

	static int64_t AverageMicroseconds(int64_t TotalNs, int Count)
	{
		return Count > 0 ? TotalNs / Count / 1000 : 0;
	}

	static int64_t MaximumMicroseconds(int64_t MaxNs)
	{
		return MaxNs / 1000;
	}

	void ResetWindow()
	{
		m_WidestGapFrame = {};
		m_ValidatedSnapshots = 0;
		m_DequeueIntervals = 0;
		m_TotalDequeueIntervalNs = 0;
		m_MaxDequeueIntervalNs = 0;
		m_DecodeSamples = 0;
		m_TotalDecodeNs = 0;
		m_MaxDecodeNs = 0;
		m_SnapshotApplySamples = 0;
		m_TotalSnapshotApplyNs = 0;
		m_MaxSnapshotApplyNs = 0;
		m_UpdatePredictionSamples = 0;
		m_TotalUpdatePredictionNs = 0;
		m_MaxUpdatePredictionNs = 0;
		m_RepredictSamples = 0;
		m_TotalRepredictNs = 0;
		m_MaxRepredictNs = 0;
		m_FrameIntervalSamples = 0;
		m_TotalFrameIntervalNs = 0;
		m_MaxFrameIntervalNs = 0;
		m_PumpNetworkSamples = 0;
		m_TotalPumpNetworkNs = 0;
		m_MaxPumpNetworkNs = 0;
		m_MaxSnapshotsPerFrame = 0;
		m_MaxSnapshotApplyPerFrame = 0;
		m_MaxUpdatePredictionPerFrame = 0;
		m_MaxRepredictPerFrame = 0;
		m_MaxNetworkChunksPerFrame = 0;
	}

public:
	void Reset(int64_t NowNs)
	{
		m_WindowStartNs = NowNs;
		m_LastSnapshotDequeueNs = -1;
		m_LastSnapshotTick = -1;
		m_LastFrameStartNs = -1;
		ResetWindow();
		BeginFrame();
	}

	void BeginFrame()
	{
		m_FrameIntervalNs = -1;
		m_FramePumpUs = -1;
		m_FrameHasWidestGap = false;
		m_FrameSnapshots = 0;
		m_FrameSnapshotApply = 0;
		m_FrameUpdatePrediction = 0;
		m_FrameRepredict = 0;
		m_FrameNetworkChunks = 0;
	}

	void RecordFrameStart(int64_t StartNs)
	{
		if(StartNs <= 0)
			return;
		if(m_LastFrameStartNs >= 0 && StartNs >= m_LastFrameStartNs)
		{
			m_FrameIntervalNs = StartNs - m_LastFrameStartNs;
			AddSample(m_FrameIntervalNs, m_FrameIntervalSamples, m_TotalFrameIntervalNs, m_MaxFrameIntervalNs);
		}
		m_LastFrameStartNs = StartNs;
	}

	void RecordNetworkChunk()
	{
		m_FrameNetworkChunks++;
	}

	void RecordPumpNetwork(int64_t DurationNs)
	{
		m_FramePumpUs = DurationNs / 1000;
		AddSample(DurationNs, m_PumpNetworkSamples, m_TotalPumpNetworkNs, m_MaxPumpNetworkNs);
	}

	void RecordValidatedSnapshot(int64_t DequeueTimeNs, int Tick)
	{
		m_ValidatedSnapshots++;
		m_FrameSnapshots++;
		if(m_LastSnapshotDequeueNs > 0 && DequeueTimeNs >= m_LastSnapshotDequeueNs && Tick > m_LastSnapshotTick)
		{
			const int64_t GapNs = DequeueTimeNs - m_LastSnapshotDequeueNs;
			if(m_DequeueIntervals == 0 || GapNs > m_MaxDequeueIntervalNs)
			{
				m_FrameHasWidestGap = true;
				m_WidestGapFrame.m_FromTick = m_LastSnapshotTick;
				m_WidestGapFrame.m_ToTick = Tick;
			}
			AddSample(GapNs, m_DequeueIntervals, m_TotalDequeueIntervalNs, m_MaxDequeueIntervalNs);
		}
		m_LastSnapshotDequeueNs = DequeueTimeNs;
		m_LastSnapshotTick = Tick;
	}

	void RecordSnapshotDecode(int64_t DurationNs)
	{
		AddSample(DurationNs, m_DecodeSamples, m_TotalDecodeNs, m_MaxDecodeNs);
	}

	void RecordSnapshotApply(int64_t DurationNs)
	{
		AddSample(DurationNs, m_SnapshotApplySamples, m_TotalSnapshotApplyNs, m_MaxSnapshotApplyNs);
		m_FrameSnapshotApply++;
	}

	void RecordUpdatePrediction(int64_t DurationNs)
	{
		AddSample(DurationNs, m_UpdatePredictionSamples, m_TotalUpdatePredictionNs, m_MaxUpdatePredictionNs);
		m_FrameUpdatePrediction++;
	}

	void RecordRepredict(int64_t DurationNs)
	{
		AddSample(DurationNs, m_RepredictSamples, m_TotalRepredictNs, m_MaxRepredictNs);
		m_FrameRepredict++;
	}

	bool EndFrame(int64_t NowNs, CSnapshotTimingSummary *pSummary)
	{
		if(m_FrameHasWidestGap)
		{
			m_WidestGapFrame.m_FrameIntervalUs = m_FrameIntervalNs < 0 ? -1 : m_FrameIntervalNs / 1000;
			m_WidestGapFrame.m_PumpUs = m_FramePumpUs;
			m_WidestGapFrame.m_Chunks = m_FrameNetworkChunks;
			m_WidestGapFrame.m_Snapshots = m_FrameSnapshots;
		}
		m_MaxSnapshotsPerFrame = std::max(m_MaxSnapshotsPerFrame, m_FrameSnapshots);
		m_MaxSnapshotApplyPerFrame = std::max(m_MaxSnapshotApplyPerFrame, m_FrameSnapshotApply);
		m_MaxUpdatePredictionPerFrame = std::max(m_MaxUpdatePredictionPerFrame, m_FrameUpdatePrediction);
		m_MaxRepredictPerFrame = std::max(m_MaxRepredictPerFrame, m_FrameRepredict);
		m_MaxNetworkChunksPerFrame = std::max(m_MaxNetworkChunksPerFrame, m_FrameNetworkChunks);
		BeginFrame();

		if(m_WindowStartNs < 0)
			m_WindowStartNs = NowNs;
		if(NowNs < m_WindowStartNs)
		{
			Reset(NowNs);
			return false;
		}
		const int64_t DurationNs = NowNs - m_WindowStartNs;
		if(DurationNs < 1000000000LL || pSummary == nullptr)
			return false;

		pSummary->m_ValidatedSnapshots = m_ValidatedSnapshots;
		pSummary->m_WidestGapFrame = m_WidestGapFrame;
		pSummary->m_DequeueIntervals = m_DequeueIntervals;
		pSummary->m_AvgDequeueIntervalUs = AverageMicroseconds(m_TotalDequeueIntervalNs, m_DequeueIntervals);
		pSummary->m_MaxDequeueIntervalUs = MaximumMicroseconds(m_MaxDequeueIntervalNs);
		pSummary->m_DecodeSamples = m_DecodeSamples;
		pSummary->m_AvgDecodeUs = AverageMicroseconds(m_TotalDecodeNs, m_DecodeSamples);
		pSummary->m_MaxDecodeUs = MaximumMicroseconds(m_MaxDecodeNs);
		pSummary->m_SnapshotApplySamples = m_SnapshotApplySamples;
		pSummary->m_AvgSnapshotApplyUs = AverageMicroseconds(m_TotalSnapshotApplyNs, m_SnapshotApplySamples);
		pSummary->m_MaxSnapshotApplyUs = MaximumMicroseconds(m_MaxSnapshotApplyNs);
		pSummary->m_UpdatePredictionSamples = m_UpdatePredictionSamples;
		pSummary->m_AvgUpdatePredictionUs = AverageMicroseconds(m_TotalUpdatePredictionNs, m_UpdatePredictionSamples);
		pSummary->m_MaxUpdatePredictionUs = MaximumMicroseconds(m_MaxUpdatePredictionNs);
		pSummary->m_RepredictSamples = m_RepredictSamples;
		pSummary->m_AvgRepredictUs = AverageMicroseconds(m_TotalRepredictNs, m_RepredictSamples);
		pSummary->m_MaxRepredictUs = MaximumMicroseconds(m_MaxRepredictNs);
		pSummary->m_MaxSnapshotsPerFrame = m_MaxSnapshotsPerFrame;
		pSummary->m_MaxSnapshotApplyPerFrame = m_MaxSnapshotApplyPerFrame;
		pSummary->m_MaxUpdatePredictionPerFrame = m_MaxUpdatePredictionPerFrame;
		pSummary->m_MaxRepredictPerFrame = m_MaxRepredictPerFrame;
		pSummary->m_FrameIntervalSamples = m_FrameIntervalSamples;
		pSummary->m_AvgFrameIntervalUs = AverageMicroseconds(m_TotalFrameIntervalNs, m_FrameIntervalSamples);
		pSummary->m_MaxFrameIntervalUs = MaximumMicroseconds(m_MaxFrameIntervalNs);
		pSummary->m_PumpNetworkSamples = m_PumpNetworkSamples;
		pSummary->m_AvgPumpNetworkUs = AverageMicroseconds(m_TotalPumpNetworkNs, m_PumpNetworkSamples);
		pSummary->m_MaxPumpNetworkUs = MaximumMicroseconds(m_MaxPumpNetworkNs);
		pSummary->m_MaxNetworkChunksPerFrame = m_MaxNetworkChunksPerFrame;
		pSummary->m_WindowDurationMs = DurationNs / 1000000;

		m_WindowStartNs = NowNs;
		ResetWindow();
		return true;
	}
};

#endif
