#include <engine/client.h>
#include <engine/shared/config.h>

#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tclient/settings_search.h>

#include <gtest/gtest.h>

namespace
{
	const char *IdentityTranslate(const char *pKey, const char *pContext)
	{
		(void)pContext;
		return pKey;
	}

	const char *FakeChineseTranslate(const char *pKey, const char *pContext)
	{
		(void)pContext;
		if(str_comp(pKey, "Dynamic Camera") == 0)
			return "动态视野";
		if(str_comp(pKey, "Bind Wheel") == 0)
			return "绑定轮盘";
		if(str_comp(pKey, "Chat") == 0)
			return "聊天";
		if(str_comp(pKey, "Show client IDs (scoreboard, chat, spectator)") == 0)
			return "显示客户端 ID（计分板、聊天、旁观）";
		return pKey;
	}
}

TEST(TClientLiquidGlass, ActivatesOnlyForOutOfGameStates)
{
	EXPECT_FALSE(TClientLiquidGlass::IsActive(0, IClient::STATE_OFFLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsActive(1, IClient::STATE_OFFLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsActive(2, IClient::STATE_OFFLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsActive(1, IClient::STATE_CONNECTING));
	EXPECT_TRUE(TClientLiquidGlass::IsActive(2, IClient::STATE_LOADING));
	EXPECT_FALSE(TClientLiquidGlass::IsActive(1, IClient::STATE_ONLINE));
	EXPECT_FALSE(TClientLiquidGlass::IsActive(2, IClient::STATE_DEMOPLAYBACK));
	EXPECT_FALSE(TClientLiquidGlass::IsActive(1, IClient::STATE_OFFLINE, true));
}

TEST(TClientLiquidGlass, IngameAndAnyActivationRespectModeAndEditor)
{
	EXPECT_FALSE(TClientLiquidGlass::IsIngameActive(0, IClient::STATE_ONLINE));
	EXPECT_FALSE(TClientLiquidGlass::IsIngameActive(1, IClient::STATE_OFFLINE));
	EXPECT_FALSE(TClientLiquidGlass::IsIngameActive(1, IClient::STATE_CONNECTING));
	EXPECT_TRUE(TClientLiquidGlass::IsIngameActive(1, IClient::STATE_ONLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsIngameActive(2, IClient::STATE_DEMOPLAYBACK));
	EXPECT_FALSE(TClientLiquidGlass::IsIngameActive(1, IClient::STATE_ONLINE, true));

	EXPECT_FALSE(TClientLiquidGlass::IsAnyActive(0, IClient::STATE_ONLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsAnyActive(1, IClient::STATE_OFFLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsAnyActive(1, IClient::STATE_CONNECTING));
	EXPECT_TRUE(TClientLiquidGlass::IsAnyActive(2, IClient::STATE_LOADING));
	EXPECT_TRUE(TClientLiquidGlass::IsAnyActive(1, IClient::STATE_ONLINE));
	EXPECT_TRUE(TClientLiquidGlass::IsAnyActive(2, IClient::STATE_DEMOPLAYBACK));
	EXPECT_FALSE(TClientLiquidGlass::IsAnyActive(1, IClient::STATE_ONLINE, true));
}

// UI 测试包构建默认打开新版界面，正式构建默认关闭。
// 两侧都由这里守住，避免误把测试包默认值带进正式发布，或测试包又变回默认关闭。
TEST(TClientLiquidGlass, DefaultFollowsBuildKind)
{
#if defined(CONF_TCLIENT_TEST_GLASS_DEFAULT)
	EXPECT_EQ(DefaultConfig::TcUiLiquidGlass, 1);
	EXPECT_EQ(TCLIENT_LIQUID_GLASS_DEFAULT, 1);
#else
	EXPECT_EQ(DefaultConfig::TcUiLiquidGlass, 0);
	EXPECT_EQ(TCLIENT_LIQUID_GLASS_DEFAULT, 0);
#endif
	// 两种构建都必须让默认值落在合法区间内，否则 CConfig 注册时会断言失败。
	EXPECT_GE(DefaultConfig::TcUiLiquidGlass, 0);
	EXPECT_LE(DefaultConfig::TcUiLiquidGlass, 2);
}

TEST(TClientLiquidGlass, NarrowAspectScalesOutOfGamePxAndResetsCleanly)
{
	EXPECT_FLOAT_EQ(TClientLiquidGlass::AspectScale(16.0f / 9.0f), 1.0f);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::AspectScale(21.0f / 9.0f), 1.0f);
	EXPECT_NEAR(TClientLiquidGlass::AspectScale(4.0f / 3.0f), 0.75f, 1e-5f);
	EXPECT_NEAR(TClientLiquidGlass::AspectScale(5.0f / 4.0f), 0.703125f, 1e-5f);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::AspectScale(0.5f), TClientLiquidGlass::MIN_ASPECT_SCALE);

	const float Base100 = TClientLiquidGlass::DesignPx(100.0f);
	TClientLiquidGlass::SetFrameActive(true);
	TClientLiquidGlass::SetFrameAspect(16.0f / 9.0f, true);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::Px(100.0f), Base100);

	// 切换到 4:3（如 1024x768）当帧即收缩到 0.75 倍，再切回 16:9 / 超宽屏立即恢复 1.0。
	TClientLiquidGlass::SetFrameAspect(4.0f / 3.0f, true);
	EXPECT_NEAR(TClientLiquidGlass::Px(100.0f), Base100 * 0.75f, 1e-4f);
	EXPECT_LE(TClientLiquidGlass::PanelWidth(1220.0f, 800.0f), 800.0f * 0.68f + 1e-4f);

	TClientLiquidGlass::SetFrameAspect(21.0f / 9.0f, true);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::Px(100.0f), Base100);

	// 游戏内帧（OutOfGameActive=false）和帧结束（SetFrameActive(false)）均不得残留窄屏缩放。
	TClientLiquidGlass::SetFrameAspect(4.0f / 3.0f, false);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::Px(100.0f), Base100);

	TClientLiquidGlass::SetFrameAspect(4.0f / 3.0f, true);
	EXPECT_NEAR(TClientLiquidGlass::Px(100.0f), Base100 * 0.75f, 1e-4f);
	TClientLiquidGlass::SetFrameActive(false);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::Px(100.0f), Base100);
}

TEST(TClientLiquidGlass, OpaqueFallbackKeepsMapEdgesOut)
{
	for(const auto Surface : {TClientLiquidGlass::ESurface::PANEL, TClientLiquidGlass::ESurface::PANEL_DEEP, TClientLiquidGlass::ESurface::DOCK, TClientLiquidGlass::ESurface::CARD, TClientLiquidGlass::ESurface::POPOVER})
	{
		for(const int Opacity : {0, 50, 80, 100})
		{
			const auto Colors = TClientLiquidGlass::SurfaceColors(Surface, Opacity);
			EXPECT_GE(Colors.m_Top.a, 0.55f);
			EXPECT_LE(Colors.m_Top.a, 1.0f);
			EXPECT_GE(Colors.m_Bottom.a, 0.55f);
			EXPECT_LE(Colors.m_Bottom.a, 1.0f);
			EXPECT_LT(Colors.m_Top.r, 0.60f);
			EXPECT_GT(Colors.m_Top.b, Colors.m_Bottom.b);
		}
	}
}

TEST(TClientLiquidGlass, AdaptiveBackdropShiftsHueAndCapsGlare)
{
	const auto SkyGlass = TClientLiquidGlass::SynthesizeChameleonGlass(ColorRGBA(0.35f, 0.72f, 0.98f, 1.0f), 0.16f, 0.17f, 0.84f);
	const auto SunsetGlass = TClientLiquidGlass::SynthesizeChameleonGlass(ColorRGBA(0.95f, 0.48f, 0.24f, 1.0f), 0.16f, 0.17f, 0.84f);
	const auto SnowGlass = TClientLiquidGlass::SynthesizeChameleonGlass(ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), 0.16f, 0.17f, 0.84f);
	EXPECT_GT(SkyGlass.b, SkyGlass.r);
	EXPECT_GT(SunsetGlass.r, SunsetGlass.b);
	const float SnowLum = 0.2126f * SnowGlass.r + 0.7152f * SnowGlass.g + 0.0722f * SnowGlass.b;
	EXPECT_LT(SnowLum, 0.42f);
}

TEST(TClientLiquidGlass, RoundedOutlineStaysInsidePill)
{
	const CUIRect Rect{TClientLiquidGlass::Px(10.0f), TClientLiquidGlass::Px(20.0f), TClientLiquidGlass::Px(120.0f), TClientLiquidGlass::Px(30.0f)};
	const auto Points = TClientLiquidGlass::RoundedOutline(Rect, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(999.0f));
	for(const vec2 Point : Points)
	{
		EXPECT_GE(Point.x, Rect.x - 0.0001f);
		EXPECT_LE(Point.x, Rect.x + Rect.w + 0.0001f);
		EXPECT_GE(Point.y, Rect.y - 0.0001f);
		EXPECT_LE(Point.y, Rect.y + Rect.h + 0.0001f);
	}
	EXPECT_NEAR(Points[0].x, Rect.x, 0.0001f);
	EXPECT_NEAR(Points[TClientLiquidGlass::CORNER_SEGMENTS].y, Rect.y, 0.0001f);
}

TEST(TClientLiquidGlass, GradientUsesWholeRectNotEachCorner)
{
	const CUIRect Rect{0.0f, 0.0f, TClientLiquidGlass::Px(100.0f), TClientLiquidGlass::Px(40.0f)};
	const ColorRGBA Top(1.0f, 1.0f, 1.0f, 0.30f);
	const ColorRGBA Bottom(0.0f, 0.0f, 0.0f, 0.10f);
	for(const float X : {Rect.x, Rect.w * 0.5f, Rect.w})
	{
		const auto Color = TClientLiquidGlass::GradientColor(Rect, vec2(X, Rect.h * 0.5f), Top, Top, Bottom, Bottom);
		EXPECT_FLOAT_EQ(Color.r, 0.5f);
		EXPECT_FLOAT_EQ(Color.a, 0.20f);
	}
}

TEST(TClientLiquidGlass, SettingsSearchMatchesOriginalAndLocalizedLabels)
{
	EXPECT_GT(TClientSettingsSearch::NUM_ENTRIES, 100u);
	EXPECT_EQ(TClientSettingsSearch::CountPageMatches(1, "", IdentityTranslate), 0);

	int BestSubTab = -1;
	EXPECT_GT(TClientSettingsSearch::CountPageMatches(1, "dynamic camera", IdentityTranslate, &BestSubTab), 0);
	EXPECT_EQ(BestSubTab, -1);

	EXPECT_GT(TClientSettingsSearch::CountPageMatches(1, "动态视野", FakeChineseTranslate, &BestSubTab), 0);

	BestSubTab = -1;
	EXPECT_GT(TClientSettingsSearch::CountPageMatches(10, "绑定轮盘", FakeChineseTranslate, &BestSubTab), 0);
	EXPECT_EQ(BestSubTab, 1);

	BestSubTab = -1;
	EXPECT_GT(TClientSettingsSearch::CountPageMatches(13, "Modern Guns", IdentityTranslate, &BestSubTab), 0);
	EXPECT_EQ(BestSubTab, 1);
}

TEST(TClientLiquidGlass, SettingsSearchRoutesToVisibleSubTab)
{
	int Tab = -1;
	EXPECT_GT(TClientSettingsSearch::CountPageMatches(4, "聊天", FakeChineseTranslate, &Tab), 1);
	EXPECT_EQ(Tab, 1); // Exact Chat tab, not the earlier mention in HUD.
	EXPECT_EQ(TClientSettingsSearch::CountPageMatches(9, "Extras", IdentityTranslate, &Tab), 1);
	EXPECT_EQ(Tab, 5);
	EXPECT_EQ(TClientSettingsSearch::CountPageMatches(3, "Basic", IdentityTranslate, &Tab, false), 0);
	EXPECT_EQ(Tab, -1);
	EXPECT_EQ(TClientSettingsSearch::CountPageMatches(3, "Custom", IdentityTranslate, &Tab, false), 1);
	EXPECT_EQ(Tab, -1); // Legacy has Custom colors, but no Custom tab.
	EXPECT_EQ(TClientSettingsSearch::CountPageMatches(3, "Basic", IdentityTranslate, &Tab, true), 1);
	EXPECT_EQ(Tab, 2);
	EXPECT_GT(TClientSettingsSearch::CountPageMatches(3, "Custom", IdentityTranslate, &Tab, true), 0);
	EXPECT_EQ(Tab, 3);
}
