#ifndef ENGINE_CLIENT_FRAME_TIMING_H
#define ENGINE_CLIENT_FRAME_TIMING_H

#include <array>
#include <cstdint>

namespace ClientFrameTiming
{
enum class EPhase
{
	UNATTRIBUTED,
	UPDATE,
	RENDER,
	SWAP_CPU,
	MAINTENANCE,
	WAIT,
	NUM_PHASES,
};

class CContext
{
public:
	bool m_Enabled = true;
	int m_Mode = 0;
	int m_Connection = 0;
	int m_State = 0;
	bool m_Online = false;
	bool m_Focus = true;
	bool m_WindowOpen = true;
	bool m_Editor = false;
	int m_RefreshRate = 0;
	int m_InactiveRefreshRate = 0;
	int m_GfxRefreshRate = 0;
	bool m_Vsync = false;
	bool m_AsyncRender = false;
	bool m_BackgroundRender = false;

	bool operator==(const CContext &Other) const
	{
		return m_Enabled == Other.m_Enabled && m_Mode == Other.m_Mode &&
			m_Connection == Other.m_Connection && m_State == Other.m_State &&
			m_Online == Other.m_Online && m_Focus == Other.m_Focus &&
			m_WindowOpen == Other.m_WindowOpen && m_Editor == Other.m_Editor &&
			m_RefreshRate == Other.m_RefreshRate && m_InactiveRefreshRate == Other.m_InactiveRefreshRate &&
			m_GfxRefreshRate == Other.m_GfxRefreshRate && m_Vsync == Other.m_Vsync &&
			m_AsyncRender == Other.m_AsyncRender && m_BackgroundRender == Other.m_BackgroundRender;
	}
};

class CSample
{
public:
	CContext m_Context;
	std::array<int64_t, static_cast<int>(EPhase::NUM_PHASES)> m_aPhaseNs{};
	int64_t m_TotalNs = 0;
	int64_t m_BusyNs = 0;
	int64_t m_InterLoopGapNs = 0; // Outside measured phases; not CPU work.
	uint64_t m_LoopId = 0;
	uint64_t m_SequenceId = 0;
	uint64_t m_LastRenderId = 0;
	uint64_t m_RenderId = 0; // Zero means this loop did not render, not the previous frame.
	uint64_t m_UpdateCalls = 0;
	uint64_t m_RenderCalls = 0;
	bool m_HasRender = false;
	bool m_Valid = false;
	bool m_Spike = false;
};

class CTotals
{
public:
	std::array<int64_t, static_cast<int>(EPhase::NUM_PHASES)> m_aPhaseNs{};
	int64_t m_TotalNs = 0;
	int64_t m_BusyNs = 0;
	int64_t m_MaxBusyNs = 0;
	int64_t m_InterLoopGapNs = 0;
	int64_t m_MaxInterLoopGapNs = 0;
	uint64_t m_Loops = 0;
	uint64_t m_FirstLoopId = 0;
	uint64_t m_LastLoopId = 0;
	uint64_t m_FirstRenderId = 0;
	uint64_t m_LastRenderId = 0;
	uint64_t m_UpdateCalls = 0;
	uint64_t m_RenderCalls = 0;

	void Add(const CSample &Sample)
	{
		if(m_Loops++ == 0)
			m_FirstLoopId = Sample.m_LoopId;
		m_LastLoopId = Sample.m_LoopId;
		if(Sample.m_HasRender)
		{
			if(m_FirstRenderId == 0)
				m_FirstRenderId = Sample.m_RenderId;
			m_LastRenderId = Sample.m_RenderId;
		}
		for(int Phase = 0; Phase < static_cast<int>(EPhase::NUM_PHASES); ++Phase)
			m_aPhaseNs[Phase] += Sample.m_aPhaseNs[Phase];
		m_TotalNs += Sample.m_TotalNs;
		m_BusyNs += Sample.m_BusyNs;
		m_InterLoopGapNs += Sample.m_InterLoopGapNs;
		if(Sample.m_BusyNs > m_MaxBusyNs)
			m_MaxBusyNs = Sample.m_BusyNs;
		if(Sample.m_InterLoopGapNs > m_MaxInterLoopGapNs)
			m_MaxInterLoopGapNs = Sample.m_InterLoopGapNs;
		m_UpdateCalls += Sample.m_UpdateCalls;
		m_RenderCalls += Sample.m_RenderCalls;
	}
};

class CReport
{
public:
	enum class EKind
	{
		NONE,
		SPIKE,
		SUMMARY,
	};
	EKind m_Kind = EKind::NONE;
	CSample m_LastLoop;
	CTotals m_Totals; // All totals refer to this explicit loop range, never a nested phase sum.
};

// Timestamp input is the deterministic test seam; no clocks, allocation or engine/game dependencies.
// Phases partition one Run iteration. Swap is only its CPU call, not GPU presentation.
class CLoopTimer
{
	static constexpr int64_t ms_SecondNs = 1000000000;
	static constexpr int64_t ms_SpikeNs = 50000000;
	CSample m_Sample;
	CTotals m_Totals;
	CContext m_Context;
	EPhase m_Phase = EPhase::UNATTRIBUTED;
	int64_t m_LastClockNs = -1;
	int64_t m_WindowStartNs = 0;
	std::array<int64_t, 2> m_aLogTimes{};
	int m_LogCount = 0;
	uint64_t m_LoopId = 0;
	uint64_t m_SequenceId = 0;
	bool m_Active = false;
	bool m_HaveContext = false;

	bool Advance(int64_t NowNs)
	{
		if(!m_Active)
			return false;
		if(NowNs < m_LastClockNs)
		{
			Disable();
			return false;
		}
		const int64_t Delta = NowNs - m_LastClockNs;
		m_Sample.m_aPhaseNs[static_cast<int>(m_Phase)] += Delta;
		m_Sample.m_TotalNs += Delta;
		m_LastClockNs = NowNs;
		return true;
	}

	bool AllowLog(int64_t NowNs)
	{
		// Retained across context/enable changes: toggling cannot evade the rolling limit.
		if(m_LogCount == 2 && NowNs - m_aLogTimes[0] < ms_SecondNs)
			return false;
		if(m_LogCount < 2)
			m_aLogTimes[m_LogCount++] = NowNs;
		else
		{
			m_aLogTimes[0] = m_aLogTimes[1];
			m_aLogTimes[1] = NowNs;
		}
		return true;
	}

public:
	void Disable()
	{
		m_Active = false;
		m_HaveContext = false;
		m_Totals = {};
	}

	bool BeginLoop(int64_t NowNs, const CContext &Context = {}, uint64_t LastRenderId = 0)
	{
		if(!Context.m_Enabled || NowNs < 0 || NowNs < m_LastClockNs)
		{
			Disable();
			return false;
		}
		const bool Continuous = !m_Active && m_HaveContext && Context == m_Context;
		const int64_t InterLoopGapNs = Continuous ? NowNs - m_LastClockNs : 0;
		if(!Continuous)
		{
			m_Totals = {};
			m_WindowStartNs = NowNs;
			++m_SequenceId;
		}
		m_Context = Context;
		m_HaveContext = true;
		m_Active = true;
		m_LastClockNs = NowNs;
		m_Phase = EPhase::UNATTRIBUTED;
		m_Sample = {};
		m_Sample.m_Context = Context;
		m_Sample.m_InterLoopGapNs = InterLoopGapNs;
		m_Sample.m_LoopId = ++m_LoopId;
		m_Sample.m_SequenceId = m_SequenceId;
		m_Sample.m_LastRenderId = LastRenderId;
		return true;
	}

	// Validate again at real boundaries: an input/FIFO/network callback may change context mid-loop.
	bool Continue(const CContext &Context)
	{
		if(m_Active && Context.m_Enabled && Context == m_Context)
			return true;
		Disable();
		return false;
	}

	void BeginPhase(EPhase Phase, int64_t NowNs)
	{
		if(!Advance(NowNs))
			return;
		m_Phase = Phase;
		if(Phase == EPhase::UPDATE)
			++m_Sample.m_UpdateCalls;
		else if(Phase == EPhase::RENDER)
			++m_Sample.m_RenderCalls;
	}

	void BindRender(uint64_t RenderId)
	{
		if(m_Active && m_Phase == EPhase::RENDER)
		{
			m_Sample.m_HasRender = true;
			m_Sample.m_RenderId = RenderId;
		}
	}

	CSample EndLoop(int64_t NowNs, CReport *pReport = nullptr)
	{
		if(pReport)
			*pReport = {};
		if(!Advance(NowNs))
			return {};
		m_Active = false;
		m_Sample.m_Valid = true;
		m_Sample.m_BusyNs = m_Sample.m_TotalNs - m_Sample.m_aPhaseNs[static_cast<int>(EPhase::WAIT)];
		m_Sample.m_Spike = m_Sample.m_BusyNs >= ms_SpikeNs || m_Sample.m_InterLoopGapNs >= ms_SpikeNs;
		m_Totals.Add(m_Sample);
		const bool SummaryDue = NowNs - m_WindowStartNs >= 5 * ms_SecondNs;
		if(pReport && (SummaryDue || m_Sample.m_Spike) && AllowLog(NowNs))
		{
			pReport->m_LastLoop = m_Sample;
			if(SummaryDue)
			{
				pReport->m_Kind = CReport::EKind::SUMMARY;
				pReport->m_Totals = m_Totals;
				m_Totals = {};
				m_WindowStartNs = NowNs;
			}
			else
			{
				pReport->m_Kind = CReport::EKind::SPIKE;
				pReport->m_Totals.Add(m_Sample);
			}
		}
		return m_Sample;
	}
};
}

#endif // ENGINE_CLIENT_FRAME_TIMING_H
