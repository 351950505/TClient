#include <engine/client/graphics_threaded.h>
#include <engine/shared/config.h>

#include <game/client/components/tclient/hook_tile_highlight.h>

#include <gtest/gtest.h>

#include <limits>

namespace
{
	using tclient_hook_tile::SSelection;
	bool Contains(const SSelection &Selection, int X, int Y)
	{
		for(int Index = 0; Index < Selection.m_Count; ++Index)
			if(Selection.m_aTiles[Index].m_X == X && Selection.m_aTiles[Index].m_Y == Y)
				return true;
		return false;
	}
}

TEST(ClientHookTile, VisualHighlightsAreDisabledByDefault)
{
	EXPECT_EQ(DefaultConfig::TcFreezeEntryHighlight, 0);
	EXPECT_EQ(DefaultConfig::TcHookTileHighlight, 0);
	EXPECT_EQ(DefaultConfig::TcHookTileHighlightPredict, 0);
	EXPECT_EQ(DefaultConfig::TcHookTileHighlightFreeze, 0);
	EXPECT_EQ(DefaultConfig::TcHookTileHighlightGlow, 0);
	EXPECT_EQ(DefaultConfig::TcHookTileHighlightRgb, 0);
	EXPECT_EQ(DefaultConfig::TcHookTileHighlightGradient, 0);
	EXPECT_EQ(DefaultConfig::TcIslandEnable, 0);
	EXPECT_EQ(DefaultConfig::TcDrownBoard, 0);
}

TEST(ClientHookTile, QuadFallbackModulatesBakedColorsInBothLayouts)
{
	const CCommandBuffer::SColor aBaked[4] = {
		{255, 255, 255, 0}, {128, 127, 255, 51}, {63, 0, 127, 128}, {0, 255, 63, 255}};
	const CCommandBuffer::SColor Tint(128, 64, 192, 128);
	const CCommandBuffer::SColor aExpected[4] = {
		{128, 64, 192, 0}, {64, 32, 192, 26}, {32, 0, 96, 64}, {0, 64, 47, 128}};
	const int aTriangleIndices[6] = {0, 1, 2, 0, 2, 3};
	for(int Count : {4, 6})
	{
		CCommandBuffer::SVertex aVertices[6]{};
		for(int n = 0; n < Count; ++n)
			aVertices[n].m_Color = aBaked[Count == 4 ? n : aTriangleIndices[n]];
		CGraphics_Threaded::ScaleAndModulateQuadVertices(aVertices, Count, 1.0f, 1.0f, Tint);
		for(int n = 0; n < Count; ++n)
			EXPECT_EQ(aVertices[n].m_Color, aExpected[Count == 4 ? n : aTriangleIndices[n]]);
	}
}

TEST(ClientHookTile, OpaqueTintPreservesGradientAlpha)
{
	CCommandBuffer::SVertex aVertices[4]{};
	const unsigned char aAlpha[4] = {0, 50, 179, 255};
	for(int n = 0; n < 4; ++n)
		aVertices[n].m_Color = {255, 255, 255, aAlpha[n]};
	CGraphics_Threaded::ScaleAndModulateQuadVertices(aVertices, 4, 1.0f, 1.0f, {25, 120, 239, 255});
	for(int n = 0; n < 4; ++n)
		EXPECT_EQ(aVertices[n].m_Color, CCommandBuffer::SColor(25, 120, 239, aAlpha[n]));
}

TEST(ClientHookTile, GradientDirectionInvalidatesGrabbedAndPredictedHighlights)
{
	using tclient_hook_tile::HighlightCacheKey;
	for(bool Predict : {false, true})
	{
		const auto Radial = HighlightCacheKey(70, true, Predict, false);
		const auto Vertical = HighlightCacheKey(70, true, Predict, true);
		EXPECT_NE(Radial, Vertical);
		EXPECT_FALSE(tclient_hook_tile::CanThrottleRebuild(Radial, Vertical));
		EXPECT_FALSE(tclient_hook_tile::CanThrottleRebuild(Vertical, Radial));
		EXPECT_TRUE(tclient_hook_tile::CanThrottleRebuild(Radial, Radial));
		EXPECT_TRUE(tclient_hook_tile::CanThrottleRebuild(Vertical, Vertical));
		EXPECT_NE(Vertical, HighlightCacheKey(70, false, Predict, true));
		EXPECT_NE(Vertical, HighlightCacheKey(70, true, !Predict, true));
		EXPECT_NE(Vertical, HighlightCacheKey(71, true, Predict, true));
	}
}

TEST(ClientHookTile, PredictionCacheKeyChangesForNextFrameAndTarget)
{
	using tclient_hook_tile::PredictionCacheKeyChanged;
	EXPECT_FALSE(PredictionCacheKeyChanged(12, 4, 12, 4));
	EXPECT_TRUE(PredictionCacheKeyChanged(12, 4, 13, 4));
	EXPECT_TRUE(PredictionCacheKeyChanged(12, 4, 12, 5));
	EXPECT_TRUE(PredictionCacheKeyChanged(UINT64_MAX - 1, 4, UINT64_MAX, 4));
}

TEST(ClientHookTile, FreezeHighlightRequiresEnabledPredictedUnhookedFrozenTarget)
{
	using tclient_hook_tile::FreezeHighlightMarked;
	EXPECT_FALSE(FreezeHighlightMarked(false, true, false, true, false));
	EXPECT_FALSE(FreezeHighlightMarked(false, false, true, true, false));
	EXPECT_FALSE(FreezeHighlightMarked(true, false, false, true, false));
	EXPECT_FALSE(FreezeHighlightMarked(true, false, true, false, false));
	EXPECT_TRUE(FreezeHighlightMarked(true, true, false, true, false));
	EXPECT_FALSE(FreezeHighlightMarked(true, false, true, true, false));
}

TEST(ClientHookTile, FrozenViewerNeverHighlightsTargets)
{
	for(bool Enabled : {false, true})
		for(bool PredictedTarget : {false, true})
			for(bool HookedTarget : {false, true})
				for(bool Frozen : {false, true})
					EXPECT_FALSE(tclient_hook_tile::FreezeHighlightMarked(Enabled, PredictedTarget, HookedTarget, Frozen, true));
}

TEST(ClientHookTile, ViewerFreezeAndThawUpdateHighlightImmediately)
{
	using tclient_hook_tile::FreezeHighlightAlpha;
	using tclient_hook_tile::FreezeHighlightMarked;
	EXPECT_FLOAT_EQ(FreezeHighlightAlpha(FreezeHighlightMarked(true, true, false, true, false)), 1.0f);
	EXPECT_FLOAT_EQ(FreezeHighlightAlpha(FreezeHighlightMarked(true, true, false, true, true)), 0.0f);
	EXPECT_FLOAT_EQ(FreezeHighlightAlpha(FreezeHighlightMarked(true, true, false, true, false)), 1.0f);
}

TEST(ClientHookTile, SegmentBoundsRejectDistantPlayersAndKeepConservativeCandidates)
{
	EXPECT_TRUE(tclient_hook_tile::SegmentBoundsMayIntersect(vec2(0.0f, 0.0f), vec2(50.0f, 0.0f), vec2(25.0f, 29.0f), 30.0f));
	EXPECT_TRUE(tclient_hook_tile::SegmentBoundsMayIntersect(vec2(0.0f, 0.0f), vec2(50.0f, 0.0f), vec2(79.0f, 0.0f), 30.0f));
	EXPECT_FALSE(tclient_hook_tile::SegmentBoundsMayIntersect(vec2(0.0f, 0.0f), vec2(50.0f, 0.0f), vec2(80.01f, 0.0f), 30.0f));
	EXPECT_TRUE(tclient_hook_tile::SegmentBoundsMayIntersect(vec2(50.0f, 0.0f), vec2(0.0f, 0.0f), vec2(25.0f, -30.0f), 30.0f));
}

TEST(ClientHookTile, SegmentBoundsNeverRejectAnExactSegmentHit)
{
	constexpr float Radius = 30.0f;
	const auto CheckSegment = [](vec2 Start, vec2 End) {
		for(float X = -40.0f; X <= 120.0f; X += 4.0f)
			for(float Y = -40.0f; Y <= 120.0f; Y += 4.0f)
			{
				const vec2 Point(X, Y);
				vec2 Closest;
				if(closest_point_on_line(Start, End, Point, Closest) && distance(Point, Closest) < Radius)
					EXPECT_TRUE(tclient_hook_tile::SegmentBoundsMayIntersect(Start, End, Point, Radius));
			}
	};
	CheckSegment(vec2(0.0f, 0.0f), vec2(64.0f, 0.0f));
	CheckSegment(vec2(64.0f, 0.0f), vec2(0.0f, 0.0f));
	CheckSegment(vec2(0.0f, 0.0f), vec2(64.0f, 64.0f));
	CheckSegment(vec2(64.0f, -16.0f), vec2(-8.0f, 72.0f));
}

TEST(ClientHookTile, HookedFrozenPredictionTargetIsNotHighlighted)
{
	using tclient_hook_tile::FreezeHighlightMarked;
	EXPECT_TRUE(FreezeHighlightMarked(true, true, false, true, false));
	EXPECT_FALSE(FreezeHighlightMarked(true, true, true, true, false));
}

TEST(ClientHookTile, HookedAndAliveTargetsLoseHighlightImmediately)
{
	using tclient_hook_tile::FreezeHighlightAlpha;
	using tclient_hook_tile::FreezeHighlightMarked;
	const bool FrozenTarget = FreezeHighlightMarked(true, true, false, true, false);
	const bool HookedTarget = FreezeHighlightMarked(true, true, true, true, false);
	const bool AliveTarget = FreezeHighlightMarked(true, true, false, false, false);
	EXPECT_FLOAT_EQ(FreezeHighlightAlpha(FrozenTarget), 1.0f);
	EXPECT_FLOAT_EQ(FreezeHighlightAlpha(HookedTarget), 0.0f);
	EXPECT_FLOAT_EQ(FreezeHighlightAlpha(AliveTarget), 0.0f);
}

TEST(ClientHookTile, InteriorSelectsOnlyOne)
{
	const auto Result = tclient_hook_tile::Select(vec2(48, 48), 4, 4, [](int, int) { return true; });
	ASSERT_EQ(Result.m_Count, 1);
	EXPECT_TRUE(Contains(Result, 1, 1));
}

TEST(ClientHookTile, VerticalSeamIncludesBothSides)
{
	for(float X : {31.0f, 32.0f})
	{
		const auto Result = tclient_hook_tile::Select(vec2(X, 48), 4, 4, [](int, int) { return true; });
		ASSERT_EQ(Result.m_Count, 2);
		EXPECT_TRUE(Contains(Result, 0, 1));
		EXPECT_TRUE(Contains(Result, 1, 1));
	}
}

TEST(ClientHookTile, HorizontalSeamIncludesBothSides)
{
	for(float Y : {31.0f, 32.0f})
	{
		const auto Result = tclient_hook_tile::Select(vec2(48, Y), 4, 4, [](int, int) { return true; });
		ASSERT_EQ(Result.m_Count, 2);
		EXPECT_TRUE(Contains(Result, 1, 0));
		EXPECT_TRUE(Contains(Result, 1, 1));
	}
}

TEST(ClientHookTile, NoHookAndAirCannotBecomeSeamNeighbors)
{
	const auto Result = tclient_hook_tile::Select(vec2(32, 48), 4, 4, [](int X, int Y) { return X == 1 && Y == 1; });
	ASSERT_EQ(Result.m_Count, 1);
	EXPECT_TRUE(Contains(Result, 1, 1));
}

TEST(ClientHookTile, IntegerEndpointJustOutsideWallFindsNearbySolid)
{
	const auto Result = tclient_hook_tile::Select(vec2(31, 48), 4, 4, [](int X, int Y) { return X == 1 && Y == 1; });
	ASSERT_EQ(Result.m_Count, 1);
	EXPECT_TRUE(Contains(Result, 1, 1));
}

TEST(ClientHookTile, AwayFromSeamDoesNotExpand)
{
	const auto Result = tclient_hook_tile::Select(vec2(34, 48), 4, 4, [](int, int) { return true; });
	EXPECT_EQ(Result.m_Count, 1);
}

TEST(ClientHookTile, FourTileCornerKeepsAtMostTwoSharingAnEdge)
{
	const auto Result = tclient_hook_tile::Select(vec2(32, 32), 4, 4, [](int, int) { return true; });
	ASSERT_EQ(Result.m_Count, 2);
	EXPECT_EQ(std::abs(Result.m_aTiles[0].m_X - Result.m_aTiles[1].m_X) +
			  std::abs(Result.m_aTiles[0].m_Y - Result.m_aTiles[1].m_Y),
		1);
}

TEST(ClientHookTile, DiagonalSolidsDoNotCountAsSharedSeam)
{
	const auto Result = tclient_hook_tile::Select(vec2(32, 32), 4, 4, [](int X, int Y) { return X == Y; });
	EXPECT_EQ(Result.m_Count, 1);
}

TEST(ClientHookTile, BoundariesNeverQueryOutsideMap)
{
	for(vec2 Pos : {vec2(0, 0), vec2(127, 127), vec2(0, 32), vec2(127, 32)})
	{
		const auto Result = tclient_hook_tile::Select(Pos, 4, 4, [](int X, int Y) {
			EXPECT_GE(X, 0);
			EXPECT_LT(X, 4);
			EXPECT_GE(Y, 0);
			EXPECT_LT(Y, 4);
			return true;
		});
		EXPECT_GE(Result.m_Count, 1);
		EXPECT_LE(Result.m_Count, 2);
	}
}

TEST(ClientHookTile, InvalidPointsAndEmptyMapReturnNothing)
{
	for(vec2 Pos : {vec2(-1, 32), vec2(128, 32), vec2(std::numeric_limits<float>::infinity(), 32), vec2(32, std::numeric_limits<float>::quiet_NaN())})
		EXPECT_EQ(tclient_hook_tile::Select(Pos, 4, 4, [](int, int) { ADD_FAILURE(); return true; }).m_Count, 0);
	EXPECT_EQ(tclient_hook_tile::Select(vec2(32, 32), 0, 0, [](int, int) { ADD_FAILURE(); return true; }).m_Count, 0);
	EXPECT_EQ(tclient_hook_tile::Select(vec2(32, 32), 4, 4, [](int, int) { return false; }).m_Count, 0);
}

TEST(ClientHookTile, SelectionBoundsProducesTranslationInvariantPredictShapes)
{
	const auto Solid = [](int, int) { return true; };
	const auto SingleA = tclient_hook_tile::SelectionBounds(tclient_hook_tile::Select(vec2(48, 48), 20, 20, Solid));
	const auto SingleB = tclient_hook_tile::SelectionBounds(tclient_hook_tile::Select(vec2(12 * 32 + 16, 17 * 32 + 16), 20, 20, Solid));
	EXPECT_EQ(SingleA.m_ShapeIndex, 0);
	EXPECT_EQ(SingleB.m_ShapeIndex, 0);
	EXPECT_EQ(SingleA.m_SpanX, 1);
	EXPECT_EQ(SingleA.m_SpanY, 1);
	EXPECT_EQ(SingleB.m_MinX, 12);
	EXPECT_EQ(SingleB.m_MinY, 17);

	const auto WideA = tclient_hook_tile::SelectionBounds(tclient_hook_tile::Select(vec2(32, 48), 20, 20, Solid));
	const auto WideB = tclient_hook_tile::SelectionBounds(tclient_hook_tile::Select(vec2(15 * 32, 9 * 32 + 16), 20, 20, Solid));
	EXPECT_EQ(WideA.m_ShapeIndex, 1);
	EXPECT_EQ(WideB.m_ShapeIndex, 1);
	EXPECT_EQ(WideA.m_SpanX, 2);
	EXPECT_EQ(WideA.m_SpanY, 1);
	EXPECT_EQ(WideB.m_MinX, 14);
	EXPECT_EQ(WideB.m_MinY, 9);

	const auto TallA = tclient_hook_tile::SelectionBounds(tclient_hook_tile::Select(vec2(48, 32), 20, 20, Solid));
	const auto TallB = tclient_hook_tile::SelectionBounds(tclient_hook_tile::Select(vec2(7 * 32 + 16, 11 * 32), 20, 20, Solid));
	EXPECT_EQ(TallA.m_ShapeIndex, 2);
	EXPECT_EQ(TallB.m_ShapeIndex, 2);
	EXPECT_EQ(TallA.m_SpanX, 1);
	EXPECT_EQ(TallA.m_SpanY, 2);
	EXPECT_EQ(TallB.m_MinX, 7);
		EXPECT_EQ(TallB.m_MinY, 10);
	}
