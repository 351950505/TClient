#include "test.h"

#include <engine/client.h>
#include <engine/shared/config.h>

#include <game/client/components/tclient/browser_filter_presets.h>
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

// 正式包与测试包统一默认开启，避免共用配置时因默认值省略而切回旧界面。
TEST(TClientLiquidGlass, DefaultFollowsBuildKind)
{
	EXPECT_EQ(DefaultConfig::TcUiLiquidGlass, 1);
	EXPECT_EQ(TCLIENT_LIQUID_GLASS_DEFAULT, 1);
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
	EXPECT_LT(SnowLum, 0.24f);
}

TEST(TClientLiquidGlass, DefaultCoralAccentPassesWcagAAAndAutoTextSwitches)
{
	const ColorRGBA White(1.0f, 1.0f, 1.0f, 1.0f);
	const ColorRGBA CoralBottom = TClientLiquidGlass::Accent(TClientLiquidGlass::EAccentMode::ORIGINAL_CORAL);
	const ColorRGBA CoralTop = TClientLiquidGlass::AccentSecondary(TClientLiquidGlass::EAccentMode::ORIGINAL_CORAL);
	EXPECT_GE(TClientLiquidGlass::ContrastRatio(White, CoralBottom), 4.5f);
	EXPECT_GE(TClientLiquidGlass::ContrastRatio(White, CoralTop), 4.5f);

	const ColorRGBA OnCoral = TClientLiquidGlass::TextColorOnAccent(1, 0.90f);
	EXPECT_GT(OnCoral.r, 0.95f);
	EXPECT_NEAR(OnCoral.a, 0.90f, 1e-4f);

	// 浅色强调色（如亮黄/亮青/纯白）自动切深炭字色；深色强调色保持白字。
	const ColorRGBA OnLightYellow = TClientLiquidGlass::TextColorOnAccent(ColorRGBA(0.98f, 0.92f, 0.35f, 1.0f), ColorRGBA(0.95f, 0.85f, 0.25f, 1.0f), 0.85f);
	EXPECT_LT(OnLightYellow.r, 0.15f);
	EXPECT_LT(OnLightYellow.g, 0.15f);
	EXPECT_NEAR(OnLightYellow.a, 0.85f, 1e-4f);

	const ColorRGBA OnDarkBlue = TClientLiquidGlass::TextColorOnAccent(ColorRGBA(0.10f, 0.24f, 0.62f, 1.0f), ColorRGBA(0.08f, 0.18f, 0.50f, 1.0f), 1.0f);
	EXPECT_GT(OnDarkBlue.r, 0.95f);

	// 跟随界面强调色模式（ConfigMode=2）在浅色自定义单色强调下切为深炭字。
	const int PrevMode = g_Config.m_TcUiAccentMode;
	const unsigned PrevAccent = g_Config.m_TcUiAccent;
	g_Config.m_TcUiAccentMode = 0;
	g_Config.m_TcUiAccent = ColorHSLA(0.16f, 0.90f, 0.82f, 1.0f).Pack();
	const ColorRGBA OnCustomLight = TClientLiquidGlass::TextColorOnAccent(2, 1.0f);
	g_Config.m_TcUiAccentMode = PrevMode;
	g_Config.m_TcUiAccent = PrevAccent;
	EXPECT_LT(OnCustomLight.r, 0.15f);
}

TEST(TClientLiquidGlass, SurfaceColorsPreserveContrastOverWhiteAndUniformTopLift)
{
	auto &State = TClientLiquidGlass::FrameRenderState();
	const ColorRGBA SavedTop = State.m_CurrentTop;
	const ColorRGBA SavedBottom = State.m_CurrentBottom;

	// 1. 纯白雪地背景：高不透明托底 + 明度封顶保证合成后主文仍 >= 7:1（AAA）。
	State.m_CurrentTop = ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f);
	State.m_CurrentBottom = ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f);
	const auto SnowPanel = TClientLiquidGlass::SurfaceColors(TClientLiquidGlass::ESurface::PANEL, 80);
	EXPECT_GE(SnowPanel.m_Top.a, 0.90f);
	EXPECT_GE(SnowPanel.m_Bottom.a, 0.90f);
	const ColorRGBA OverWhite(
		SnowPanel.m_Top.r * SnowPanel.m_Top.a + (1.0f - SnowPanel.m_Top.a),
		SnowPanel.m_Top.g * SnowPanel.m_Top.a + (1.0f - SnowPanel.m_Top.a),
		SnowPanel.m_Top.b * SnowPanel.m_Top.a + (1.0f - SnowPanel.m_Top.a),
		1.0f);
	EXPECT_GE(TClientLiquidGlass::ContrastRatio(ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), OverWhite), 7.0f);

	// 2. 异构暗红顶 / 亮绿底：相对亮度必须满足顶亮底暗，且等幅 RGB 抬升不会把顶色推成偏蓝。
	State.m_CurrentTop = ColorRGBA(0.20f, 0.03f, 0.02f, 1.0f);
	State.m_CurrentBottom = ColorRGBA(0.25f, 0.95f, 0.15f, 1.0f);
	const auto AsymPanel = TClientLiquidGlass::SurfaceColors(TClientLiquidGlass::ESurface::PANEL, 80);
	EXPECT_GT(TClientLiquidGlass::RelativeLuminance(AsymPanel.m_Top), TClientLiquidGlass::RelativeLuminance(AsymPanel.m_Bottom));
	EXPECT_GE(AsymPanel.m_Top.r, AsymPanel.m_Top.b);

	State.m_CurrentTop = SavedTop;
	State.m_CurrentBottom = SavedBottom;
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

TEST(TClientLiquidGlass, BrowserFilterPresetJsonRoundTripAndClamping)
{
	TClientBrowserFilters::SFilterPreset Preset;
	str_copy(Preset.m_aId, "preset_gores_cn");
	str_copy(Preset.m_aName, "低延迟国服 Gores");
	str_copy(Preset.m_aInclude, "CHN; Gores");
	str_copy(Preset.m_aExclude, "Test; Full");
	str_copy(Preset.m_aGametype, "Gores");
	Preset.m_GametypeStrict = true;
	Preset.m_MaxPing = 80;
	Preset.m_MinPlayers = 4;
	Preset.m_Region = TClientBrowserFilters::REGION_CHINA;
	Preset.m_HideEmpty = true;
	Preset.m_NotFull = true;
	Preset.m_NoPassword = true;
	Preset.m_NoLogin = true;
	Preset.m_FriendsOnly = false;
	Preset.m_UnfinishedOnly = true;
	Preset.m_SortMode = TClientBrowserFilters::SORT_PLAYERS_DESC;

	const std::string Serialized = TClientBrowserFilters::SerializePresetsJson({Preset});
	std::vector<TClientBrowserFilters::SFilterPreset> vParsed;
	ASSERT_TRUE(TClientBrowserFilters::ParsePresetsJson(Serialized.c_str(), Serialized.size(), vParsed));
	ASSERT_EQ(vParsed.size(), 1u);
	EXPECT_STREQ(vParsed[0].m_aId, "preset_gores_cn");
	EXPECT_STREQ(vParsed[0].m_aName, "低延迟国服 Gores");
	EXPECT_STREQ(vParsed[0].m_aInclude, "CHN; Gores");
	EXPECT_STREQ(vParsed[0].m_aExclude, "Test; Full");
	EXPECT_STREQ(vParsed[0].m_aGametype, "Gores");
	EXPECT_TRUE(vParsed[0].m_GametypeStrict);
	EXPECT_EQ(vParsed[0].m_MaxPing, 80);
	EXPECT_EQ(vParsed[0].m_MinPlayers, 4);
	EXPECT_EQ(vParsed[0].m_Region, TClientBrowserFilters::REGION_CHINA);
	EXPECT_TRUE(vParsed[0].m_HideEmpty);
	EXPECT_TRUE(vParsed[0].m_NotFull);
	EXPECT_TRUE(vParsed[0].m_NoPassword);
	EXPECT_TRUE(vParsed[0].m_NoLogin);
	EXPECT_FALSE(vParsed[0].m_FriendsOnly);
	EXPECT_TRUE(vParsed[0].m_UnfinishedOnly);
	EXPECT_EQ(vParsed[0].m_SortMode, TClientBrowserFilters::SORT_PLAYERS_DESC);

	// Out-of-range fields clamp safely and duplicate/blank IDs get unique IDs.
	const char *pDirtyJson = R"({"version":1,"presets":[{"id":"dup","name":"A","max_ping":99999,"min_players":-5,"region":99,"sort_mode":-2},{"id":"dup","name":"B"},{"id":"","name":"   "}]})";
	ASSERT_TRUE(TClientBrowserFilters::ParsePresetsJson(pDirtyJson, str_length(pDirtyJson), vParsed));
	ASSERT_EQ(vParsed.size(), 2u);
	EXPECT_EQ(vParsed[0].m_MaxPing, 9999);
	EXPECT_EQ(vParsed[0].m_MinPlayers, 0);
	EXPECT_EQ(vParsed[0].m_Region, TClientBrowserFilters::NUM_REGIONS - 1);
	EXPECT_EQ(vParsed[0].m_SortMode, 0);
	EXPECT_STRNE(vParsed[0].m_aId, vParsed[1].m_aId);
}

TEST(TClientLiquidGlass, BrowserFilterPresetLimitRequiresExplicitTarget)
{
	using namespace TClientBrowserFilters;
	CTestInfo Info;
	Info.m_DeleteTestStorageFilesOnSuccess = true;
	auto pStorage = Info.CreateTestStorage();
	ASSERT_NE(pStorage, nullptr);
	std::vector<SFilterPreset> vPresets(MAX_PRESETS - 1);
	for(int i = 0; i < MAX_PRESETS - 1; ++i)
	{
		str_format(vPresets[i].m_aId, sizeof(vPresets[i].m_aId), "preset_%d", i + 1);
		str_format(vPresets[i].m_aName, sizeof(vPresets[i].m_aName), "Old %d", i + 1);
	}
	SFilterPreset Draft;
	str_copy(Draft.m_aName, "Last");
	ASSERT_EQ(SavePreset(*pStorage, vPresets, Draft, "", "Preset"), ESaveResult::SAVED);
	ASSERT_EQ(vPresets.size(), static_cast<size_t>(MAX_PRESETS));
	EXPECT_STREQ(Draft.m_aId, "preset_24");
	const auto vOriginal = vPresets;
	str_copy(Draft.m_aName, "  New  ");
	Draft.m_MinPlayers = 4;
	EXPECT_EQ(SavePreset(*pStorage, vPresets, Draft, "", "Preset"), ESaveResult::FULL);
	EXPECT_STREQ(Draft.m_aName, "  New  ");
	EXPECT_STREQ(Draft.m_aId, "preset_24");
	EXPECT_EQ(SerializePresetsJson(vPresets), SerializePresetsJson(vOriginal));
	EXPECT_EQ(SavePreset(*pStorage, vPresets, Draft, "missing", "Preset"), ESaveResult::FAILED);
	ASSERT_EQ(SavePreset(*pStorage, vPresets, Draft, vPresets[5].m_aId, "Preset"), ESaveResult::SAVED);
	EXPECT_STREQ(Draft.m_aId, "preset_6");
	EXPECT_STREQ(Draft.m_aName, "New");
	auto vExpected = vOriginal;
	vExpected[5] = Draft;
	EXPECT_EQ(SerializePresetsJson(vPresets), SerializePresetsJson(vExpected));
	Draft.m_MinPlayers = 8;
	ASSERT_EQ(SavePreset(*pStorage, vPresets, Draft, Draft.m_aId, "Preset"), ESaveResult::SAVED);
	EXPECT_EQ(vPresets[5].m_MinPlayers, 8);
	char *pJson = pStorage->ReadFileStr(PRESETS_FILENAME, IStorage::TYPE_SAVE);
	ASSERT_NE(pJson, nullptr);
	std::vector<SFilterPreset> vReloaded;
	EXPECT_TRUE(ParsePresetsJson(pJson, str_length(pJson), vReloaded));
	free(pJson);
	EXPECT_EQ(SerializePresetsJson(vReloaded), SerializePresetsJson(vPresets));
}

TEST(TClientLiquidGlass, BrowserFilterPresetFailedWriteKeepsFileListAndDraft)
{
	using namespace TClientBrowserFilters;
	CTestInfo Info;
	Info.m_DeleteTestStorageFilesOnSuccess = true;
	auto pStorage = Info.CreateTestStorage();
	ASSERT_NE(pStorage, nullptr);
	std::vector<SFilterPreset> vPresets;
	SFilterPreset Draft;
	str_copy(Draft.m_aName, "Original");
	ASSERT_EQ(SavePreset(*pStorage, vPresets, Draft, "", "Preset"), ESaveResult::SAVED);
	const std::string Original = SerializePresetsJson(vPresets);
	char aTempFilename[128];
	IStorage::FormatTmpPath(aTempFilename, sizeof(aTempFilename), PRESETS_FILENAME);
	ASSERT_TRUE(pStorage->CreateFolder(aTempFilename, IStorage::TYPE_SAVE));
	str_copy(Draft.m_aName, "  Edited  ");
	Draft.m_SortMode = SORT_PLAYERS_DESC;
	EXPECT_EQ(SavePreset(*pStorage, vPresets, Draft, Draft.m_aId, "Preset"), ESaveResult::FAILED);
	EXPECT_EQ(SavePreset(*pStorage, vPresets, Draft, "", "Preset"), ESaveResult::FAILED);
	EXPECT_FALSE(DeletePreset(*pStorage, vPresets, 0));
	EXPECT_EQ(SerializePresetsJson(vPresets), Original);
	EXPECT_STREQ(Draft.m_aName, "  Edited  ");
	EXPECT_STREQ(Draft.m_aId, "preset_1");
	EXPECT_EQ(Draft.m_SortMode, SORT_PLAYERS_DESC);
	char *pJson = pStorage->ReadFileStr(PRESETS_FILENAME, IStorage::TYPE_SAVE);
	ASSERT_NE(pJson, nullptr);
	EXPECT_STREQ(pJson, Original.c_str());
	free(pJson);
	ASSERT_TRUE(pStorage->RemoveFolder(aTempFilename, IStorage::TYPE_SAVE));
	EXPECT_TRUE(DeletePreset(*pStorage, vPresets, 0));
	EXPECT_TRUE(vPresets.empty());
	ASSERT_TRUE(pStorage->RemoveFile(PRESETS_FILENAME, IStorage::TYPE_SAVE));
	ASSERT_TRUE(pStorage->CreateFolder(PRESETS_FILENAME, IStorage::TYPE_SAVE));
	EXPECT_EQ(SavePreset(*pStorage, vPresets, Draft, "", "Preset"), ESaveResult::FAILED);
	EXPECT_FALSE(pStorage->FileExists(aTempFilename, IStorage::TYPE_SAVE));
	EXPECT_TRUE(pStorage->FolderExists(PRESETS_FILENAME, IStorage::TYPE_SAVE));
	EXPECT_TRUE(vPresets.empty());
}

TEST(TClientLiquidGlass, BrowserFilterPreviewUsesCategoryAndDraft)
{
	using namespace TClientBrowserFilters;
	CServerInfo aServers[4] = {};
	str_copy(aServers[0].m_aName, "GoRes server");
	str_copy(aServers[1].m_aMap, "Gores map");
	str_copy(aServers[2].m_aGameType, "GORES");
	str_copy(aServers[3].m_aCommunityCountry, "Gores");
	aServers[0].m_NumFilteredPlayers = 4;
	aServers[1].m_NumFilteredPlayers = 2;
	aServers[2].m_NumFilteredPlayers = 6;
	aServers[3].m_NumFilteredPlayers = 8;
	SFilterPreset Active;
	Active.m_MinPlayers = 7;
	SFilterPreset Draft;
	Draft.m_MinPlayers = 4;
	int CategoryCount = 0;
	int Preview = 0;
	for(const auto &Server : aServers)
	{
		const bool Matches = MatchesBrowserFilter(Server, 64, "gores", &Draft, &CategoryCount);
		EXPECT_EQ(Matches, MatchesBrowserFilter(Server, 64, "gores", &Draft));
		EXPECT_FALSE(MatchesBrowserFilter(Server, 64, "gores", &Active));
		if(Matches)
			++Preview;
	}
	EXPECT_EQ(CategoryCount, 3);
	EXPECT_EQ(Preview, 2);
	EXPECT_TRUE(MatchesBrowserFilter(aServers[1], 64, "gores", nullptr));
	EXPECT_TRUE(MatchesBrowserFilter(aServers[3], 64, "", &Draft));
	EXPECT_FALSE(MatchesBrowserFilter(aServers[3], 64, "gores", nullptr));
}

TEST(TClientLiquidGlass, BrowserFilterPresetMatchesRulesAndSortOrder)
{
	CServerInfo Server = {};
	str_copy(Server.m_aName, "DDNet CHN - Novice Gores #1");
	str_copy(Server.m_aMap, "Kobra 2");
	str_copy(Server.m_aGameType, "Gores");
	str_copy(Server.m_aCommunityCountry, "CHN");
	Server.m_Location = CServerInfo::LOC_CHINA;
	Server.m_Latency = 42;
	Server.m_NumFilteredPlayers = 12;
	Server.m_MaxPlayers = 64;
	Server.m_Flags = 0;
	Server.m_RequiresLogin = false;
	Server.m_FriendState = IFriends::FRIEND_PLAYER;
	Server.m_HasRank = CServerInfo::RANK_UNRANKED;
	CServerInfo::CClient Player = {};
	str_copy(Player.m_aName, "nameless tee");
	Server.m_vClients.push_back(Player);

	TClientBrowserFilters::SFilterPreset Preset;
	str_copy(Preset.m_aInclude, "kobra; nonexist");
	str_copy(Preset.m_aExclude, "block; full");
	str_copy(Preset.m_aGametype, "gores");
	Preset.m_GametypeStrict = true;
	Preset.m_MaxPing = 80;
	Preset.m_MinPlayers = 8;
	Preset.m_Region = TClientBrowserFilters::REGION_CHINA;
	Preset.m_HideEmpty = true;
	Preset.m_NotFull = true;
	Preset.m_NoPassword = true;
	Preset.m_NoLogin = true;
	Preset.m_FriendsOnly = true;
	Preset.m_UnfinishedOnly = true;

	EXPECT_TRUE(TClientBrowserFilters::MatchesServer(Server, 64, Preset));

	// Exclude match rejects
	str_copy(Preset.m_aExclude, "Novice");
	EXPECT_FALSE(TClientBrowserFilters::MatchesServer(Server, 64, Preset));
	Preset.m_aExclude[0] = '\0';

	// Ping cap rejects high latency
	Preset.m_MaxPing = 30;
	EXPECT_FALSE(TClientBrowserFilters::MatchesServer(Server, 64, Preset));
	Preset.m_MaxPing = 80;

	// Include matches player name too
	str_copy(Preset.m_aInclude, "nameless");
	EXPECT_TRUE(TClientBrowserFilters::MatchesServer(Server, 64, Preset));

	// Full server rejected by NotFull
	Server.m_NumFilteredPlayers = 64;
	EXPECT_FALSE(TClientBrowserFilters::MatchesServer(Server, 64, Preset));
	Server.m_NumFilteredPlayers = 12;

	// Ranked map rejected by UnfinishedOnly
	Server.m_HasRank = CServerInfo::RANK_RANKED;
	EXPECT_FALSE(TClientBrowserFilters::MatchesServer(Server, 64, Preset));

	// Sort mapping matches DDNet's built-in comparator directions
	int Sort = IServerBrowser::SORT_NAME;
	int Order = 1;
	Preset.m_SortMode = TClientBrowserFilters::SORT_PLAYERS_DESC;
	TClientBrowserFilters::ApplyPresetSort(Preset, Sort, Order);
	EXPECT_EQ(Sort, IServerBrowser::SORT_NUMPLAYERS);
	EXPECT_EQ(Order, 0);

	Preset.m_SortMode = TClientBrowserFilters::SORT_PING_ASC;
	TClientBrowserFilters::ApplyPresetSort(Preset, Sort, Order);
	EXPECT_EQ(Sort, IServerBrowser::SORT_PING);
	EXPECT_EQ(Order, 0);

		// Layout spec §5.16 / §7.2 constants & safe defaults
		EXPECT_FLOAT_EQ(TClientBrowserFilters::SERVER_LIST_ROW_HEIGHT_CSS, 24.0f);
		EXPECT_FLOAT_EQ(TClientBrowserFilters::SERVER_LIST_ROW_GAP_CSS, 2.0f);
		EXPECT_FLOAT_EQ(TClientBrowserFilters::SERVER_LIST_BADGE_FONT_CSS, 10.5f);
		EXPECT_FLOAT_EQ(TClientBrowserFilters::SERVER_LIST_BADGE_HEIGHT_CSS, 17.0f);
		EXPECT_GE(TClientBrowserFilters::SERVER_LIST_NAME_FONT_CSS, 11.0f);
		EXPECT_LE(TClientBrowserFilters::INSPECTOR_PANEL_WIDTH_CSS, 264.0f);
		EXPECT_EQ(DefaultConfig::TcBrInspectorCollapsed, 0);
		EXPECT_STREQ(DefaultConfig::TcBrActiveFilterPreset, "");
}

TEST(TClientLiquidGlass, BrightBackdropHudGuardAndMouseState)
{
	const ColorRGBA White(1.0f, 1.0f, 1.0f, 1.0f);
	const ColorRGBA Dark(0.08f, 0.10f, 0.14f, 1.0f);

	const auto DarkHud = TClientLiquidGlass::HudGlassColors(Dark, Dark);
	const auto BrightHud = TClientLiquidGlass::HudGlassColors(White, White);

	// 极亮背景下 HUD 自动提高不透明度并压低合成明度，确保叠加在纯白底上白字对比度仍 ≥ 4.5:1
	EXPECT_GT(BrightHud.m_Top.a, DarkHud.m_Top.a);
	EXPECT_GT(BrightHud.m_Bottom.a, DarkHud.m_Bottom.a);

	auto CompositeOverWhite = [](const ColorRGBA &C) {
		return ColorRGBA(
			C.r * C.a + (1.0f - C.a),
			C.g * C.a + (1.0f - C.a),
			C.b * C.a + (1.0f - C.a),
			1.0f);
	};
	EXPECT_GE(TClientLiquidGlass::ContrastRatio(CompositeOverWhite(BrightHud.m_Top), White), 4.5f);
	EXPECT_GE(TClientLiquidGlass::ContrastRatio(CompositeOverWhite(BrightHud.m_Bottom), White), 4.5f);

	// 鼠标状态随帧激活写入并在帧结束自动清空
	TClientLiquidGlass::SetFrameActive(true);
	TClientLiquidGlass::SetFrameMousePos(vec2(120.0f, 45.0f));
	EXPECT_TRUE(TClientLiquidGlass::FrameRenderState().m_HasMousePos);
	EXPECT_FLOAT_EQ(TClientLiquidGlass::FrameRenderState().m_MousePos.x, 120.0f);
	TClientLiquidGlass::SetFrameActive(false);
		EXPECT_FALSE(TClientLiquidGlass::FrameRenderState().m_HasMousePos);
	}
