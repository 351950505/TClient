#include <engine/client/frame_timing.h>

#include <gtest/gtest.h>

TEST(ClientFrameTiming, SeparatesRealWorkFromIntentionalWait)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	Timer.BeginLoop(0);
	Timer.BeginPhase(EPhase::UPDATE, 0);
	Timer.BeginPhase(EPhase::WAIT, 100 * Ms);
	const CSample Work = Timer.EndLoop(101 * Ms);
	ASSERT_TRUE(Work.m_Valid);
	EXPECT_EQ(Work.m_TotalNs, 101 * Ms);
	EXPECT_EQ(Work.m_aPhaseNs[static_cast<int>(EPhase::UPDATE)], 100 * Ms);
	EXPECT_EQ(Work.m_aPhaseNs[static_cast<int>(EPhase::WAIT)], Ms);
	EXPECT_EQ(Work.m_BusyNs, 100 * Ms);
	EXPECT_TRUE(Work.m_Spike);

	Timer.BeginLoop(101 * Ms);
	Timer.BeginPhase(EPhase::UPDATE, 101 * Ms);
	Timer.BeginPhase(EPhase::WAIT, 102 * Ms);
	const CSample Wait = Timer.EndLoop(202 * Ms);
	ASSERT_TRUE(Wait.m_Valid);
	EXPECT_EQ(Wait.m_TotalNs, 101 * Ms);
	EXPECT_EQ(Wait.m_aPhaseNs[static_cast<int>(EPhase::UPDATE)], Ms);
	EXPECT_EQ(Wait.m_aPhaseNs[static_cast<int>(EPhase::WAIT)], 100 * Ms);
	EXPECT_EQ(Wait.m_BusyNs, Ms);
	EXPECT_FALSE(Wait.m_Spike);
}

TEST(ClientFrameTiming, BetweenLoopsStallRemainsObservable)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	Timer.BeginLoop(0);
	Timer.EndLoop(Ms);
	Timer.BeginLoop(101 * Ms);
	CReport Report;
	const CSample Sample = Timer.EndLoop(102 * Ms, &Report);
	EXPECT_TRUE(Sample.m_Spike);
	EXPECT_EQ(Report.m_Kind, CReport::EKind::SPIKE);
	EXPECT_EQ(Sample.m_InterLoopGapNs, 100 * Ms);
	EXPECT_EQ(Sample.m_TotalNs, Ms);
	EXPECT_EQ(Sample.m_BusyNs, Ms);
	EXPECT_EQ(Sample.m_aPhaseNs[static_cast<int>(EPhase::UNATTRIBUTED)], Ms);
	EXPECT_EQ(Report.m_Totals.m_InterLoopGapNs, 100 * Ms);
	EXPECT_EQ(Report.m_Totals.m_MaxInterLoopGapNs, 100 * Ms);
	EXPECT_EQ(Report.m_Totals.m_TotalNs, Ms);
	EXPECT_EQ(Report.m_Totals.m_BusyNs, Ms);
}

TEST(ClientFrameTiming, ExclusivePhasesCountTwoUpdatesAndBindOnlyTheActualRender)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	Timer.BeginLoop(0, {}, 40);
	Timer.BeginPhase(EPhase::UPDATE, Ms);
	Timer.BeginPhase(EPhase::UNATTRIBUTED, 2 * Ms);
	Timer.BeginPhase(EPhase::UPDATE, 3 * Ms);
	Timer.BeginPhase(EPhase::RENDER, 6 * Ms);
	Timer.BindRender(41);
	Timer.BeginPhase(EPhase::SWAP_CPU, 8 * Ms);
	Timer.BeginPhase(EPhase::MAINTENANCE, 11 * Ms);
	Timer.BeginPhase(EPhase::WAIT, 15 * Ms);
	Timer.BeginPhase(EPhase::UNATTRIBUTED, 20 * Ms);
	const CSample Frame = Timer.EndLoop(21 * Ms);
	ASSERT_TRUE(Frame.m_Valid);
	EXPECT_EQ(Frame.m_LoopId, 1u);
	EXPECT_EQ(Frame.m_LastRenderId, 40u);
	EXPECT_EQ(Frame.m_RenderId, 41u);
	EXPECT_TRUE(Frame.m_HasRender);
	EXPECT_EQ(Frame.m_UpdateCalls, 2u);
	EXPECT_EQ(Frame.m_RenderCalls, 1u);
	EXPECT_EQ(Frame.m_TotalNs, 21 * Ms);
	EXPECT_EQ(Frame.m_BusyNs, 16 * Ms);
	EXPECT_EQ(Frame.m_aPhaseNs[static_cast<int>(EPhase::UNATTRIBUTED)], 3 * Ms);
	EXPECT_EQ(Frame.m_aPhaseNs[static_cast<int>(EPhase::UPDATE)], 4 * Ms);
	EXPECT_EQ(Frame.m_aPhaseNs[static_cast<int>(EPhase::RENDER)], 2 * Ms);
	EXPECT_EQ(Frame.m_aPhaseNs[static_cast<int>(EPhase::SWAP_CPU)], 3 * Ms);
	EXPECT_EQ(Frame.m_aPhaseNs[static_cast<int>(EPhase::MAINTENANCE)], 4 * Ms);
	EXPECT_EQ(Frame.m_aPhaseNs[static_cast<int>(EPhase::WAIT)], 5 * Ms);

	Timer.BeginLoop(22 * Ms, {}, 41);
	Timer.BeginPhase(EPhase::UPDATE, 22 * Ms);
	const CSample UpdateOnly = Timer.EndLoop(24 * Ms);
	ASSERT_TRUE(UpdateOnly.m_Valid);
	EXPECT_EQ(UpdateOnly.m_LoopId, 2u);
	EXPECT_EQ(UpdateOnly.m_LastRenderId, 41u);
	EXPECT_EQ(UpdateOnly.m_RenderId, 0u);
	EXPECT_FALSE(UpdateOnly.m_HasRender);
	EXPECT_EQ(UpdateOnly.m_RenderCalls, 0u);
	EXPECT_EQ(UpdateOnly.m_aPhaseNs[static_cast<int>(EPhase::RENDER)], 0);
	EXPECT_EQ(UpdateOnly.m_UpdateCalls, 1u);
	EXPECT_EQ(UpdateOnly.m_aPhaseNs[static_cast<int>(EPhase::UPDATE)], 2 * Ms);
}

TEST(ClientFrameTiming, TwoUpdateLoopsAndOneRenderKeepTheirOwnFrameIdentity)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	CReport Report;
	Timer.BeginLoop(0, {}, 8);
	Timer.BeginPhase(EPhase::UPDATE, 0);
	const CSample First = Timer.EndLoop(Ms, &Report);
	EXPECT_FALSE(First.m_HasRender);
	EXPECT_EQ(First.m_RenderId, 0u);
	Timer.BeginLoop(2 * Ms, {}, 8);
	Timer.BeginPhase(EPhase::UPDATE, 2 * Ms);
	Timer.BeginPhase(EPhase::RENDER, 3 * Ms);
	Timer.BindRender(9);
	Timer.BeginPhase(EPhase::WAIT, 4 * Ms);
	const CSample Second = Timer.EndLoop(5000 * Ms, &Report);
	ASSERT_EQ(Report.m_Kind, CReport::EKind::SUMMARY);
	EXPECT_EQ(First.m_LoopId, 1u);
	EXPECT_EQ(Second.m_LoopId, 2u);
	EXPECT_EQ(Second.m_RenderId, 9u);
	EXPECT_EQ(Second.m_InterLoopGapNs, Ms);
	EXPECT_FALSE(Second.m_Spike);
	EXPECT_EQ(Report.m_Totals.m_InterLoopGapNs, Ms);
	EXPECT_EQ(Report.m_Totals.m_MaxInterLoopGapNs, Ms);
	EXPECT_EQ(Report.m_Totals.m_FirstLoopId, 1u);
	EXPECT_EQ(Report.m_Totals.m_LastLoopId, 2u);
	EXPECT_EQ(Report.m_Totals.m_Loops, 2u);
	EXPECT_EQ(Report.m_Totals.m_UpdateCalls, 2u);
	EXPECT_EQ(Report.m_Totals.m_RenderCalls, 1u);
	EXPECT_EQ(Report.m_Totals.m_FirstRenderId, 9u);
	EXPECT_EQ(Report.m_Totals.m_LastRenderId, 9u);
	EXPECT_EQ(Report.m_Totals.m_aPhaseNs[static_cast<int>(EPhase::UPDATE)], 2 * Ms);
	EXPECT_EQ(Report.m_Totals.m_aPhaseNs[static_cast<int>(EPhase::RENDER)], Ms);
	EXPECT_EQ(Report.m_Totals.m_TotalNs, 4999 * Ms); // The inter-loop gap is not fabricated work.
}

TEST(ClientFrameTiming, ContextChangesDiscardPartialLoopsAndOldSummaryFrames)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	for(int Change = 0; Change < 7; ++Change)
	{
		SCOPED_TRACE(Change);
		CLoopTimer Timer;
		CContext Context;
		Context.m_Mode = 17;
		Context.m_Online = true;
		Timer.BeginLoop(0, Context, 10);
		Timer.BeginPhase(EPhase::RENDER, 0);
		Timer.BindRender(11);
		const CSample Old = Timer.EndLoop(Ms);
		Timer.BeginLoop(2 * Ms, Context, 11);
		Timer.BeginPhase(EPhase::UPDATE, 2 * Ms);
		switch(Change)
		{
		case 0: Context.m_Mode = 20; break;
		case 1: Context.m_Focus = false; break;
		case 2: Context.m_Connection = 1; break;
		case 3: Context.m_State = 3; break;
		case 4: Context.m_Online = false; break;
		case 5: Context.m_Enabled = false; break;
		case 6: Context.m_RefreshRate = 60; break;
		}
		EXPECT_FALSE(Timer.Continue(Context));
		CReport Report;
		EXPECT_FALSE(Timer.EndLoop(3 * Ms, &Report).m_Valid);
		EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
		if(!Context.m_Enabled)
		{
			EXPECT_FALSE(Timer.BeginLoop(4 * Ms, Context, 11));
			Context.m_Enabled = true;
		}
		ASSERT_TRUE(Timer.BeginLoop(5 * Ms, Context, 11));
		Timer.BeginPhase(EPhase::WAIT, 5 * Ms);
		const CSample Fresh = Timer.EndLoop(5005 * Ms, &Report);
		EXPECT_GT(Fresh.m_SequenceId, Old.m_SequenceId);
		ASSERT_EQ(Report.m_Kind, CReport::EKind::SUMMARY);
		EXPECT_EQ(Report.m_Totals.m_Loops, 1u);
		EXPECT_EQ(Report.m_Totals.m_FirstLoopId, Fresh.m_LoopId);
		EXPECT_EQ(Report.m_Totals.m_FirstRenderId, 0u);
		EXPECT_EQ(Report.m_Totals.m_RenderCalls, 0u);
		EXPECT_EQ(Report.m_Totals.m_UpdateCalls, 0u);
		EXPECT_EQ(Report.m_Totals.m_TotalNs, 5000 * Ms);
		EXPECT_EQ(Report.m_Totals.m_BusyNs, 0);
		EXPECT_EQ(Report.m_Totals.m_InterLoopGapNs, 0);
		EXPECT_EQ(Report.m_Totals.m_MaxInterLoopGapNs, 0);
		EXPECT_EQ(Fresh.m_InterLoopGapNs, 0);
		EXPECT_FALSE(Fresh.m_Spike);
		EXPECT_EQ(Fresh.m_RenderId, 0u);
		EXPECT_TRUE(Report.m_LastLoop.m_Context == Context);
	}
}

TEST(ClientFrameTiming, ModeChangeBetweenLoopsStartsANewSummaryWindow)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	CContext Context;
	Context.m_Mode = 17;
	Timer.BeginLoop(0, Context, 4);
	Timer.BeginPhase(EPhase::RENDER, 0);
	Timer.BindRender(5);
	const CSample Old = Timer.EndLoop(Ms);
	Context.m_Mode = 20;
	Timer.BeginLoop(2 * Ms, Context, 5);
	Timer.BeginPhase(EPhase::WAIT, 2 * Ms);
	CReport Report;
	const CSample Fresh = Timer.EndLoop(5002 * Ms, &Report);
	EXPECT_GT(Fresh.m_SequenceId, Old.m_SequenceId);
	ASSERT_EQ(Report.m_Kind, CReport::EKind::SUMMARY);
	EXPECT_EQ(Report.m_Totals.m_Loops, 1u);
	EXPECT_EQ(Report.m_Totals.m_RenderCalls, 0u);
	EXPECT_EQ(Report.m_Totals.m_FirstRenderId, 0u);
	EXPECT_EQ(Fresh.m_InterLoopGapNs, 0);
	EXPECT_EQ(Report.m_Totals.m_InterLoopGapNs, 0);
	EXPECT_EQ(Report.m_Totals.m_MaxInterLoopGapNs, 0);
}

TEST(ClientFrameTiming, RollingTwoPerSecondLimitSurvivesModeAndEnableResets)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	auto Spike = [&](int64_t EndMs, int Mode) {
		Timer.Disable();
		CContext Context;
		Context.m_Mode = Mode;
		Timer.BeginLoop((EndMs - 60) * Ms, Context);
		Timer.BeginPhase(EPhase::UPDATE, (EndMs - 60) * Ms);
		CReport Report;
		Timer.EndLoop(EndMs * Ms, &Report);
		return Report.m_Kind;
	};
	EXPECT_EQ(Spike(100, 17), CReport::EKind::SPIKE);
	EXPECT_EQ(Spike(200, 20), CReport::EKind::SPIKE);
	EXPECT_EQ(Spike(300, 17), CReport::EKind::NONE);
	EXPECT_EQ(Spike(1000, 20), CReport::EKind::NONE); // A fixed-second bucket would wrongly allow this.
	EXPECT_EQ(Spike(1100, 17), CReport::EKind::SPIKE);
	EXPECT_EQ(Spike(1200, 20), CReport::EKind::SPIKE);
	EXPECT_EQ(Spike(1300, 17), CReport::EKind::NONE);
}

TEST(ClientFrameTiming, NormalLoopsOnlyEmitFiveSecondSummaryWithExplicitTotals)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	CReport Report;
	for(int Loop = 0; Loop < 50; ++Loop)
	{
		const int64_t Start = Loop * 100 * Ms;
		Timer.BeginLoop(Start);
		Timer.BeginPhase(EPhase::UPDATE, Start);
		Timer.BeginPhase(EPhase::WAIT, Start + Ms);
		const CSample Sample = Timer.EndLoop(Start + 100 * Ms, &Report);
		EXPECT_FALSE(Sample.m_Spike);
		if(Loop < 49)
			EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
	}
	ASSERT_EQ(Report.m_Kind, CReport::EKind::SUMMARY);
	EXPECT_EQ(Report.m_Totals.m_FirstLoopId, 1u);
	EXPECT_EQ(Report.m_Totals.m_LastLoopId, 50u);
	EXPECT_EQ(Report.m_Totals.m_Loops, 50u);
	EXPECT_EQ(Report.m_Totals.m_TotalNs, 5000 * Ms);
	EXPECT_EQ(Report.m_Totals.m_BusyNs, 50 * Ms);
	EXPECT_EQ(Report.m_Totals.m_aPhaseNs[static_cast<int>(EPhase::WAIT)], 4950 * Ms);
	EXPECT_EQ(Report.m_Totals.m_MaxBusyNs, Ms);
	Timer.BeginLoop(5000 * Ms);
	Timer.BeginPhase(EPhase::WAIT, 5000 * Ms);
	Timer.EndLoop(5100 * Ms, &Report);
	EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
}

TEST(ClientFrameTiming, DisabledDiagnosticsNeverProduceSamplesOrReports)
{
	using namespace ClientFrameTiming;
	CLoopTimer Timer;
	CContext Disabled;
	Disabled.m_Enabled = false;
	EXPECT_FALSE(Timer.BeginLoop(0, Disabled, 42));
	Timer.BeginPhase(EPhase::UPDATE, 100000000);
	Timer.BindRender(43);
	CReport Report;
	EXPECT_FALSE(Timer.EndLoop(6000000000, &Report).m_Valid);
	EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
	Timer.BeginLoop(6000000000);
	Timer.BeginPhase(EPhase::UPDATE, 6000000000);
	Timer.Disable();
	EXPECT_FALSE(Timer.EndLoop(7000000000, &Report).m_Valid);
	EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
}

TEST(ClientFrameTiming, ReversedClockDiscardsLoopInsteadOfInventingNegativeOrHugeWork)
{
	using namespace ClientFrameTiming;
	CLoopTimer Timer;
	Timer.BeginLoop(0);
	Timer.BeginPhase(EPhase::UPDATE, 10);
	CReport Report;
	EXPECT_FALSE(Timer.EndLoop(5, &Report).m_Valid);
	EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
	EXPECT_FALSE(Timer.BeginLoop(9));
	ASSERT_TRUE(Timer.BeginLoop(20));
	Timer.BeginPhase(EPhase::UPDATE, 20);
	Timer.BeginPhase(EPhase::RENDER, 19);
	Timer.BindRender(99);
	EXPECT_FALSE(Timer.EndLoop(25, &Report).m_Valid);
	EXPECT_EQ(Report.m_Kind, CReport::EKind::NONE);
	ASSERT_TRUE(Timer.BeginLoop(30));
	Timer.BeginPhase(EPhase::UPDATE, 30);
	const CSample Fresh = Timer.EndLoop(35, &Report);
	ASSERT_TRUE(Fresh.m_Valid);
	EXPECT_EQ(Fresh.m_TotalNs, 5);
	EXPECT_EQ(Fresh.m_InterLoopGapNs, 0);
	EXPECT_EQ(Fresh.m_RenderId, 0u);
	EXPECT_FALSE(Fresh.m_HasRender);
}

TEST(ClientFrameTiming, SlowUninstrumentedMarkerRemainsVisibleAsUnattributedWork)
{
	using namespace ClientFrameTiming;
	constexpr int64_t Ms = 1000000;
	CLoopTimer Timer;
	Timer.BeginLoop(0);
	Timer.BeginPhase(EPhase::RENDER, 0);
	Timer.BindRender(1);
	Timer.BeginPhase(EPhase::SWAP_CPU, Ms);
	Timer.BeginPhase(EPhase::UNATTRIBUTED, 2 * Ms);
	const CSample Sample = Timer.EndLoop(102 * Ms);
	EXPECT_EQ(Sample.m_TotalNs, 102 * Ms);
	EXPECT_EQ(Sample.m_BusyNs, 102 * Ms);
	EXPECT_EQ(Sample.m_aPhaseNs[static_cast<int>(EPhase::SWAP_CPU)], Ms);
	EXPECT_EQ(Sample.m_aPhaseNs[static_cast<int>(EPhase::UNATTRIBUTED)], 100 * Ms);
	EXPECT_TRUE(Sample.m_Spike);
}
