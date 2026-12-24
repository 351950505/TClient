/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus_start.h"

#include <base/str.h>

#include <engine/client/updater.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <generated/client_data.h>

#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>
#include <game/version.h>

#if defined(CONF_PLATFORM_ANDROID)
#include <android/android_main.h>
#endif

void CMenusStart::RenderStartMenu(CUIRect MainView)
{
	if(TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		RenderLiquidGlassStartMenu(MainView);
		return;
	}

	GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_START);

	// render logo
	Graphics()->TextureSet(g_pData->m_aImages[IMAGE_BANNER].m_Id);
	Graphics()->QuadsBegin();
	Graphics()->SetColor(1, 1, 1, 1);
	IGraphics::CQuadItem QuadItem(MainView.w / 2 - 170, 60, 360, 103);
	Graphics()->QuadsDrawTL(&QuadItem, 1);
	Graphics()->QuadsEnd();

	const float Rounding = 10.0f;
	const float VMargin = MainView.w / 2 - 190.0f;

	CUIRect Button;
	int NewPage = -1;

	CUIRect ExtMenu;
	MainView.VSplitLeft(30.0f, nullptr, &ExtMenu);
	ExtMenu.VSplitLeft(100.0f, &ExtMenu, nullptr);

	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_DiscordButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_DiscordButton, Localize("Discord"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Client()->ViewLink(Localize("https://ddnet.org/discord"));
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_LearnButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_LearnButton, Localize("Learn"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Client()->ViewLink(Localize("https://wiki.ddnet.org/"));
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_TutorialButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_TutorialButton, Localize("Tutorial"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		GameClient()->m_Menus.JoinTutorial();
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_WebsiteButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_WebsiteButton, Localize("Website"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Client()->ViewLink("https://ddnet.org/");
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_NewsButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_NewsButton, Localize("News"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, g_Config.m_UiUnreadNews ? ColorRGBA(0.0f, 1.0f, 0.0f, 0.25f) : ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || CheckHotKey(KEY_N))
		NewPage = CMenus::PAGE_NEWS;

	CUIRect Menu;
	MainView.VMargin(VMargin, &Menu);
	Menu.HSplitBottom(25.0f, &Menu, nullptr);

	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_QuitButton;
	bool UsedEscape = false;
	if(GameClient()->m_Menus.DoButton_Menu(&s_QuitButton, Localize("Quit"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || (UsedEscape = Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE)) || CheckHotKey(KEY_Q))
	{
		if(UsedEscape || GameClient()->Editor()->HasUnsavedData() || (GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmQuitTime && g_Config.m_ClConfirmQuitTime >= 0))
		{
			GameClient()->m_Menus.ShowQuitPopup();
		}
		else
		{
			Client()->Quit();
		}
	}

	Menu.HSplitBottom(100.0f, &Menu, nullptr);
	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_SettingsButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_SettingsButton, Localize("Settings"), 0, &Button, BUTTONFLAG_LEFT, g_Config.m_ClShowStartMenuImages ? "settings" : nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || CheckHotKey(KEY_S))
		NewPage = CMenus::PAGE_SETTINGS;

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_LocalServerButton;

	const bool LocalServerRunning = GameClient()->m_LocalServer.IsServerRunning();
	if(GameClient()->m_Menus.DoButton_Menu(&s_LocalServerButton, LocalServerRunning ? Localize("Stop server") : Localize("Run server"), 0, &Button, BUTTONFLAG_LEFT, g_Config.m_ClShowStartMenuImages ? "local_server" : nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, LocalServerRunning ? ColorRGBA(0.0f, 1.0f, 0.0f, 0.25f) : ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || (CheckHotKey(KEY_R) && Input()->KeyPress(KEY_R)))
	{
		if(LocalServerRunning)
		{
			GameClient()->m_LocalServer.KillServer();
		}
		else
		{
			GameClient()->m_LocalServer.RunServer({});
		}
	}

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_MapEditorButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_MapEditorButton, Localize("Editor"), 0, &Button, BUTTONFLAG_LEFT, g_Config.m_ClShowStartMenuImages ? "editor" : nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, GameClient()->Editor()->HasUnsavedData() ? ColorRGBA(0.0f, 1.0f, 0.0f, 0.25f) : ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || CheckHotKey(KEY_E))
	{
		g_Config.m_ClEditor = 1;
		Input()->MouseModeRelative();
	}

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_DemoButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_DemoButton, Localize("Demos"), 0, &Button, BUTTONFLAG_LEFT, g_Config.m_ClShowStartMenuImages ? "demos" : nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || CheckHotKey(KEY_D))
	{
		NewPage = CMenus::PAGE_DEMOS;
	}

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_PlayButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_PlayButton, Localize("Play", "Start menu"), 0, &Button, BUTTONFLAG_LEFT, g_Config.m_ClShowStartMenuImages ? "play_game" : nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || CheckHotKey(KEY_P))
	{
		NewPage = g_Config.m_UiPage >= CMenus::PAGE_INTERNET && g_Config.m_UiPage <= CMenus::PAGE_FAVORITE_COMMUNITY_5 ? g_Config.m_UiPage : CMenus::PAGE_INTERNET;
	}

	// 新界面总开关（经典开始页正中间，方便一键切入液态玻璃新界面）
	{
		Menu.HSplitBottom(8.0f, &Menu, nullptr);
		CUIRect SwitchRow;
		Menu.HSplitBottom(34.0f, &Menu, &SwitchRow);
		static CButtonContainer s_ClassicStartGlassSwitch;
		const bool Hot = Ui()->HotItem() == &s_ClassicStartGlassSwitch;
		SwitchRow.Draw(ColorRGBA(0.08f, 0.10f, 0.14f, Hot ? 0.58f : 0.44f), IGraphics::CORNER_ALL, 10.0f);
		CUIRect Inner = SwitchRow;
		Inner.VMargin(12.0f, &Inner);
		CUIRect TextPart, PillTrack;
		Inner.VSplitRight(36.0f, &TextPart, &PillTrack);
		TextPart.VSplitRight(8.0f, &TextPart, nullptr);
		Ui()->DoLabel(&TextPart, TCLocalize("Liquid Glass UI"), 13.5f, TEXTALIGN_ML);
		PillTrack.HMargin((PillTrack.h - 19.0f) * 0.5f, &PillTrack);
		PillTrack.Draw(ColorRGBA(0.55f, 0.58f, 0.65f, Hot ? 0.55f : 0.40f), IGraphics::CORNER_ALL, PillTrack.h * 0.5f);
		CUIRect Knob{PillTrack.x + 2.0f, PillTrack.y + 2.0f, 15.0f, 15.0f};
		Knob.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f), IGraphics::CORNER_ALL, Knob.h * 0.5f);
		if(Ui()->DoButtonLogic(&s_ClassicStartGlassSwitch, 0, &SwitchRow, BUTTONFLAG_LEFT))
			g_Config.m_TcUiLiquidGlass = 1;
	}

	// render version
	CUIRect CurVersion, ConsoleButton;
	MainView.HSplitBottom(45.0f, nullptr, &CurVersion);
	CurVersion.VSplitRight(40.0f, &CurVersion, nullptr);
	CurVersion.HSplitTop(20.0f, &ConsoleButton, &CurVersion);
	CurVersion.HSplitTop(5.0f, nullptr, &CurVersion);
	ConsoleButton.VSplitRight(40.0f, nullptr, &ConsoleButton);
	Ui()->DoLabel(&CurVersion, GAME_RELEASE_VERSION, 14.0f, TEXTALIGN_MR);

	CUIRect TClientVersion;
	MainView.HSplitTop(15.0f, &TClientVersion, &MainView);
	TClientVersion.VSplitRight(40.0f, &TClientVersion, nullptr);
	char aTBuf[64];
	str_format(aTBuf, sizeof(aTBuf), CLIENT_NAME " %s", CLIENT_RELEASE_VERSION);
	Ui()->DoLabel(&TClientVersion, aTBuf, 14.0f, TEXTALIGN_MR);
#if defined(CONF_AUTOUPDATE)
	CUIRect UpdateToDateText;
	MainView.HSplitTop(15.0f, &UpdateToDateText, nullptr);
	UpdateToDateText.VSplitRight(40.0f, &UpdateToDateText, nullptr);
	if(!GameClient()->m_TClient.NeedUpdate() && GameClient()->m_TClient.m_FetchedTClientInfo)
	{
		Ui()->DoLabel(&UpdateToDateText, TCLocalize("(On Latest)"), 14.0f, TEXTALIGN_MR);
	}
	else
	{
		Ui()->DoLabel(&UpdateToDateText, TCLocalize("(Fetching Update Info)"), 14.0f, TEXTALIGN_MR);
	}
#endif
	static CButtonContainer s_ConsoleButton;
	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
	if(GameClient()->m_Menus.DoButton_Menu(&s_ConsoleButton, FontIcon::TERMINAL, 0, &ConsoleButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.1f)))
	{
		GameClient()->m_GameConsole.Toggle(CGameConsole::CONSOLETYPE_LOCAL);
	}
	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

	CUIRect VersionUpdate;
	MainView.HSplitBottom(20.0f, nullptr, &VersionUpdate);
	VersionUpdate.VMargin(VMargin, &VersionUpdate);
#if defined(CONF_AUTOUPDATE)
	CUIRect UpdateButton;
	VersionUpdate.VSplitRight(100.0f, &VersionUpdate, &UpdateButton);
	VersionUpdate.VSplitRight(10.0f, &VersionUpdate, nullptr);

	char aBuf[128];
	const IUpdater::EUpdaterState State = Updater()->GetCurrentState();
	const bool NeedUpdate = GameClient()->m_TClient.NeedUpdate();

	if(State == IUpdater::CLEAN && NeedUpdate)
	{
		static CButtonContainer s_VersionUpdate;
		if(GameClient()->m_Menus.DoButton_Menu(&s_VersionUpdate, Localize("Update now"), 0, &UpdateButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Updater()->InitiateUpdate();
		}
	}
	else if(State == IUpdater::NEED_RESTART)
	{
		static CButtonContainer s_VersionUpdate;
		if(GameClient()->m_Menus.DoButton_Menu(&s_VersionUpdate, Localize("Restart"), 0, &UpdateButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Client()->Restart();
		}
	}
	else if(State >= IUpdater::GETTING_MANIFEST && State < IUpdater::NEED_RESTART)
	{
		Ui()->RenderProgressBar(UpdateButton, Updater()->GetCurrentPercent() / 100.0f);
	}

	if(State == IUpdater::CLEAN && NeedUpdate)
	{
		str_format(aBuf, sizeof(aBuf), Localize("TClient %s is out!"), GameClient()->m_TClient.m_aVersionStr);
		TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
	}
	else if(State == IUpdater::CLEAN)
	{
		aBuf[0] = '\0';
	}
	else if(State >= IUpdater::GETTING_MANIFEST && State < IUpdater::NEED_RESTART)
	{
		char aCurrentFile[64];
		Updater()->GetCurrentFile(aCurrentFile, sizeof(aCurrentFile));
		str_format(aBuf, sizeof(aBuf), Localize("Downloading %s:"), aCurrentFile);
	}
	else if(State == IUpdater::FAIL)
	{
		str_copy(aBuf, Localize("Update failed! Check log…"));
		TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
	}
		else if(State == IUpdater::NEED_RESTART)
		{
			str_copy(aBuf, TCLocalize("TClient updated!"));
			TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
		}
	Ui()->DoLabel(&VersionUpdate, aBuf, 14.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
#elif defined(CONF_INFORM_UPDATE)
	if(str_comp(Client()->LatestVersion(), "0") != 0 && false)
	{
		CUIRect DownloadButton;
		VersionUpdate.VSplitRight(100.0f, &VersionUpdate, &DownloadButton);
		VersionUpdate.VSplitRight(10.0f, &VersionUpdate, nullptr);

		static CButtonContainer s_DownloadButton;
		if(GameClient()->m_Menus.DoButton_Menu(&s_DownloadButton, Localize("Download"), 0, &DownloadButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Client()->ViewLink("https://ddnet.org/downloads/");
		}

		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), Localize("DDNet %s is out!"), Client()->LatestVersion());
		SLabelProperties UpdateLabelProps;
		UpdateLabelProps.SetColor(ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
		Ui()->DoLabel(&VersionUpdate, aBuf, 14.0f, TEXTALIGN_ML, UpdateLabelProps);
	}
#endif

	if(NewPage != -1)
	{
		GameClient()->m_Menus.SetShowStart(false);
		GameClient()->m_Menus.SetMenuPage(NewPage);
	}
}

void CMenusStart::RenderLiquidGlassStartMenu(CUIRect MainView)
{
	GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_START);

	const bool ShowRail = MainView.w > TClientLiquidGlass::Px(520.0f);
	if(ShowRail)
	{
		// 左侧导航按原稿：贴近左缘、紧凑窄胶囊，每行左对齐纯文字，内距 9x12，宽 86，圆角 22
		const float RailRowHeight = TClientLiquidGlass::Px(32.0f);
		const float RailRowGap = TClientLiquidGlass::Px(4.0f);
		const float RailPadding = TClientLiquidGlass::Px(7.0f);
		CUIRect Rail;
		Rail.w = TClientLiquidGlass::Px(86.0f);
		Rail.h = 4.0f * RailRowHeight + 3.0f * RailRowGap + 2.0f * RailPadding;
		Rail.x = MainView.x + TClientLiquidGlass::Px(2.0f);
		Rail.y = MainView.y + (MainView.h - Rail.h) / 2.0f;
		TClientLiquidGlass::DrawSurface(Graphics(), Rail, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(22.0f));
		Rail.Margin(RailPadding, &Rail);

		CUIRect Button;
		static CButtonContainer s_News, s_Tutorial, s_Learn, s_Website, s_Discord;

		const auto DoRailRow = [&](const CButtonContainer *pId, const char *pLabel, const CUIRect *pRect) {
			const bool Active = Ui()->CheckActiveItem(pId);
			const bool Hot = Ui()->HotItem() == pId || Active;
			const CUIRect DrawR = TClientLiquidGlass::ScaleRectCenter(*pRect, TClientLiquidGlass::SamplePressScale(pId, Active, Hot));
			if(Hot)
				DrawR.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f), IGraphics::CORNER_ALL, TClientLiquidGlass::Px(14.0f));
			CUIRect TextR = DrawR;
			TextR.VMargin(TClientLiquidGlass::Px(11.0f), &TextR);
			TextRender()->TextColor(Hot ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.82f));
			Ui()->DoLabel(&TextR, pLabel, TClientLiquidGlass::Px(12.0f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		};

		Rail.HSplitTop(RailRowHeight, &Button, &Rail);
		const bool ClickedTutorial = Ui()->DoButtonLogic(&s_Tutorial, 0, &Button, BUTTONFLAG_LEFT) != 0;
		DoRailRow(&s_Tutorial, Localize("Tutorial"), &Button);
		if(ClickedTutorial)
			GameClient()->m_Menus.JoinTutorial();
		Rail.HSplitTop(RailRowGap, nullptr, &Rail);

		Rail.HSplitTop(RailRowHeight, &Button, &Rail);
		const bool ClickedDiscord = Ui()->DoButtonLogic(&s_Discord, 0, &Button, BUTTONFLAG_LEFT) != 0;
		DoRailRow(&s_Discord, Localize("Discord"), &Button);
		if(ClickedDiscord)
			Client()->ViewLink(Localize("https://ddnet.org/discord"));
		Rail.HSplitTop(RailRowGap, nullptr, &Rail);

		Rail.HSplitTop(RailRowHeight, &Button, &Rail);
		const bool ClickedWebsite = Ui()->DoButtonLogic(&s_Website, 0, &Button, BUTTONFLAG_LEFT) != 0;
		DoRailRow(&s_Website, Localize("Website"), &Button);
		if(ClickedWebsite)
			Client()->ViewLink("https://ddnet.org/");
		Rail.HSplitTop(RailRowGap, nullptr, &Rail);

		// 第四项是 TClient 链接（原稿对应项），保留新闻入口的未读提示。
		Rail.HSplitTop(RailRowHeight, &Button, &Rail);
		const bool ClickedNews = Ui()->DoButtonLogic(&s_News, 0, &Button, BUTTONFLAG_LEFT) != 0;
		DoRailRow(&s_News, CLIENT_NAME, &Button);
		if(g_Config.m_UiUnreadNews)
		{
			CUIRect Dot;
			Dot.x = Button.x + Button.w - 6.0f;
			Dot.y = Button.y + Button.h / 2.0f - 2.0f;
			Dot.w = 4.0f;
			Dot.h = 4.0f;
			Dot.Draw(ColorRGBA(0.2039f, 0.7804f, 0.3490f, 1.0f), IGraphics::CORNER_ALL, 2.0f);
		}
		if(ClickedNews || CheckHotKey(KEY_N))
		{
			GameClient()->m_Menus.SetShowStart(false);
			GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_NEWS);
		}
		(void)s_Learn;
	}

	CUIRect Card;
	Card.w = TClientLiquidGlass::PanelWidth(448.0f, MainView.w - (ShowRail ? TClientLiquidGlass::Px(150.0f) : 0.0f));
	// 高度按内容量算，别留一大块空玻璃（截图里卡片下半截全是空的）。
	const bool HasResumeCard = g_Config.m_UiServerAddress[0] != '\0' && str_comp(g_Config.m_UiServerAddress, "localhost:8303") != 0;
#if defined(CONF_AUTOUPDATE)
	const IUpdater::EUpdaterState CardUpdateState = Updater()->GetCurrentState();
	const bool CardHasUpdateRow = (CardUpdateState == IUpdater::CLEAN && GameClient()->m_TClient.NeedUpdate()) || CardUpdateState == IUpdater::NEED_RESTART || CardUpdateState == IUpdater::FAIL || (CardUpdateState >= IUpdater::GETTING_MANIFEST && CardUpdateState < IUpdater::NEED_RESTART);
#else
	const bool CardHasUpdateRow = false;
#endif
	// 原稿 start-center：448px 宽、24/22/20 内边距、28px 圆角、内容间距 12px。
	// 1 CSS px = 5/6 UI 单位。
			const float CardPadTop = TClientLiquidGlass::Px(24.0f);
			const float CardPadSide = TClientLiquidGlass::Px(22.0f);
			const float CardPadBottom = TClientLiquidGlass::Px(20.0f);
		const float Gap = TClientLiquidGlass::Px(12.0f);
		const float BrandHeight = TClientLiquidGlass::Px(40.0f);
		const float VersionGap = TClientLiquidGlass::Px(3.0f);
		const float VersionHeight = TClientLiquidGlass::Px(16.0f);
			const float ResumeHeight = TClientLiquidGlass::Px(72.0f);
		const float CTAHeight = TClientLiquidGlass::Px(46.0f);
		const float TileHeight = TClientLiquidGlass::Px(42.0f);
		const float TileGap = TClientLiquidGlass::Px(8.0f);
		const float MasterSwitchGap = TClientLiquidGlass::Px(10.0f);
		const float MasterSwitchHeight = TClientLiquidGlass::Px(38.0f);
		const float UpdateRowGap = TClientLiquidGlass::Px(8.0f);
		const float UpdateRowHeight = TClientLiquidGlass::Px(26.0f);
		const float CardContentHeight = BrandHeight + VersionGap + VersionHeight + Gap + (HasResumeCard ? ResumeHeight + Gap : 0.0f) + CTAHeight + Gap + TileHeight + TileGap + TileHeight + MasterSwitchGap + MasterSwitchHeight + (CardHasUpdateRow ? UpdateRowGap + UpdateRowHeight : 0.0f);
		Card.h = std::min(MainView.h - TClientLiquidGlass::Px(8.0f), CardContentHeight + CardPadTop + CardPadBottom);
		Card.x = MainView.x + (MainView.w - Card.w) / 2.0f;
		Card.y = MainView.y + (MainView.h - Card.h) / 2.0f;
		TClientLiquidGlass::DrawSurface(Graphics(), Card, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(28.0f));
		Card.VMargin(CardPadSide, &Card);
		Card.HSplitTop(CardPadTop, nullptr, &Card);
		Card.HSplitBottom(CardPadBottom, &Card, nullptr);

		CUIRect Header, Version, Row, Button;
		// 品牌 32px 居中：用更粗的视觉字号 + 干净白色，不再叠丑黑描边
		Card.HSplitTop(BrandHeight, &Header, &Card);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
			Ui()->DoLabel(&Header, CLIENT_NAME, TClientLiquidGlass::Px(32.0f), TEXTALIGN_MC);
			Card.HSplitTop(VersionGap, nullptr, &Card);
			Card.HSplitTop(VersionHeight, &Version, &Card);
			char aVersion[128];
#if defined(CONF_AUTOUPDATE)
				if(GameClient()->m_TClient.NeedUpdate())
					str_format(aVersion, sizeof(aVersion), "v%s · %s", TCLIENT_APP_VERSION, TCLocalize("Update available"));
				else
				str_format(aVersion, sizeof(aVersion), "v%s", TCLIENT_APP_VERSION);
#else
			str_format(aVersion, sizeof(aVersion), "v%s", TCLIENT_APP_VERSION);
#endif
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
		Ui()->DoLabel(&Version, aVersion, TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		Card.HSplitTop(Gap, nullptr, &Card);

		if(HasResumeCard)
		{
			const CServerInfo *pLastServer = nullptr;
			for(int ServerIndex = 0; ServerIndex < ServerBrowser()->NumSortedServers(); ++ServerIndex)
			{
				const CServerInfo *pCandidate = ServerBrowser()->SortedGet(ServerIndex);
				if(str_comp(pCandidate->m_aAddress, g_Config.m_UiServerAddress) == 0)
				{
					pLastServer = pCandidate;
					break;
				}
			}

			// 原稿 resume-activity：卡片底 + 左三行文字 + 右侧强调色实心「重连」胶囊。
			CUIRect Resume;
			Card.HSplitTop(ResumeHeight, &Resume, &Card);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), Resume,
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.085f),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f),
				IGraphics::CORNER_ALL, TClientLiquidGlass::Px(18.0f), 1.0f);
			CUIRect ResumeInner = Resume;
			ResumeInner.HMargin(TClientLiquidGlass::Px(11.0f), &ResumeInner);
			ResumeInner.VMargin(TClientLiquidGlass::Px(14.0f), &ResumeInner);
			CUIRect ResumeText, ReconnectButton;
				ResumeInner.VSplitRight(TClientLiquidGlass::Px(58.0f), &ResumeText, &ReconnectButton);
				ResumeText.VSplitRight(TClientLiquidGlass::Px(10.0f), &ResumeText, nullptr);
				CUIRect Label, Address, Stats;
				ResumeText.HSplitTop(TClientLiquidGlass::Px(15.0f), &Label, &ResumeText);
				ResumeText.HSplitTop(TClientLiquidGlass::Px(20.0f), &Address, &ResumeText);
				ResumeText.HSplitTop(TClientLiquidGlass::Px(15.0f), &Stats, &ResumeText);
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
				Ui()->DoLabel(&Label, TCLocalize("Continue last server"), TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				{
					SLabelProperties AddrProps;
					AddrProps.m_MaxWidth = Address.w;
					AddrProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&Address, pLastServer ? pLastServer->m_aName : g_Config.m_UiServerAddress, TClientLiquidGlass::Px(13.0f), TEXTALIGN_ML, AddrProps);
				}
				if(pLastServer)
				{
					char aStats[128];
					char aPing[24];
					if(pLastServer->m_LatencyIsEstimated)
						str_copy(aPing, "—");
					else
						str_format(aPing, sizeof(aPing), "%d ms", pLastServer->m_Latency);
					str_format(aStats, sizeof(aStats), "%s · %d/%d · %s", pLastServer->m_aMap, pLastServer->m_NumPlayers, pLastServer->m_MaxPlayers, aPing);
					TextRender()->TextColor(ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
					SLabelProperties StatsProps;
					StatsProps.m_MaxWidth = Stats.w;
					StatsProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&Stats, aStats, TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML, StatsProps);
				}
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				// 重连胶囊：28h 强调色实心圆角 + 按下 0.962 缩放。
				CUIRect ReconnectPill;
				ReconnectPill.h = std::min(TClientLiquidGlass::Px(28.0f), ReconnectButton.h);
				ReconnectPill.w = ReconnectButton.w;
				ReconnectPill.x = ReconnectButton.x;
				ReconnectPill.y = ReconnectButton.y + (ReconnectButton.h - ReconnectPill.h) / 2.0f;
				static CButtonContainer s_Reconnect;
				const bool ReconnectHot = Ui()->HotItem() == &s_Reconnect;
				const CUIRect ReconnectDraw = TClientLiquidGlass::ScaleRectCenter(ReconnectPill, TClientLiquidGlass::SamplePressScale(&s_Reconnect, Ui()->CheckActiveItem(&s_Reconnect), ReconnectHot));
						TClientLiquidGlass::DrawAccent(Graphics(), ReconnectDraw, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, ReconnectDraw.h / 2.0f);
						if(ReconnectHot)
							TClientLiquidGlass::DrawHoverSpecular(Graphics(), ReconnectDraw, ReconnectDraw.h / 2.0f, 0.9f);
						TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 1.0f));
						SLabelProperties ReconnectProps;
						ReconnectProps.m_MaxWidth = std::max(0.0f, ReconnectDraw.w - TClientLiquidGlass::Px(10.0f));
						ReconnectProps.m_EllipsisAtEnd = true;
						Ui()->DoLabel(&ReconnectDraw, TCLocalize("Reconnect"), TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC, ReconnectProps);
						TextRender()->TextColor(TextRender()->DefaultTextColor());
					if(Ui()->DoButtonLogic(&s_Reconnect, 0, &ReconnectPill, BUTTONFLAG_LEFT))
						Client()->Connect(g_Config.m_UiServerAddress);
					Card.HSplitTop(Gap, nullptr, &Card);
				}

				// 主按钮：cta-primary 46px 高、16px 圆角、135° 渐变
				Card.HSplitTop(CTAHeight, &Button, &Card);
				static CButtonContainer s_Play;
				const bool PlayHot = Ui()->HotItem() == &s_Play;
				const CUIRect PlayDraw = TClientLiquidGlass::ScaleRectCenter(Button, TClientLiquidGlass::SamplePressScale(&s_Play, Ui()->CheckActiveItem(&s_Play), PlayHot));
				TClientLiquidGlass::DrawAccent(Graphics(), PlayDraw, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(16.0f));
				if(PlayHot)
					TClientLiquidGlass::DrawHoverSpecular(Graphics(), PlayDraw, TClientLiquidGlass::Px(16.0f), 0.9f);
				{
					CUIRect Label = PlayDraw;
					Label.VMargin(TClientLiquidGlass::Px(18.0f), &Label);
					const int NumServers = ServerBrowser()->NumSortedServers();
					char aRight[64];
					if(NumServers > 0)
						str_format(aRight, sizeof(aRight), "%s %d →", TCLocalize("Loaded"), NumServers);
					else
						str_copy(aRight, "→");
					const float RightFont = TClientLiquidGlass::Px(11.5f);
					const float RightW = std::min(Label.w * 0.48f, TextRender()->TextWidth(RightFont, aRight) + TClientLiquidGlass::Px(10.0f));
					CUIRect Right;
					Label.VSplitRight(RightW, &Label, &Right);
					TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 1.0f));
					SLabelProperties BrowseProps;
					BrowseProps.m_MaxWidth = std::max(0.0f, Label.w - TClientLiquidGlass::Px(4.0f));
					BrowseProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&Label, TCLocalize("Browse servers"), TClientLiquidGlass::Px(14.0f), TEXTALIGN_ML, BrowseProps);
					TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.90f));
					SLabelProperties RightProps;
					RightProps.m_MaxWidth = std::max(0.0f, Right.w);
					RightProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&Right, aRight, RightFont, TEXTALIGN_MR, RightProps);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
		if(Ui()->DoButtonLogic(&s_Play, 0, &Button, BUTTONFLAG_LEFT) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || CheckHotKey(KEY_P))
		{
			const int Page = g_Config.m_UiPage >= CMenus::PAGE_INTERNET && g_Config.m_UiPage <= CMenus::PAGE_FAVORITE_COMMUNITY_5 ? g_Config.m_UiPage : CMenus::PAGE_INTERNET;
			GameClient()->m_Menus.SetShowStart(false);
			GameClient()->m_Menus.SetMenuPage(Page);
		}
		Card.HSplitTop(Gap, nullptr, &Card);

		// 功能卡：tile-btn 42px 高、14px 圆角、平面玻璃卡片底 + 细白边、无文字黑描边
		const auto DoGlassTile = [&](CButtonContainer *pId, const char *pLabel, const char *pHotkey, const CUIRect *pRect, bool Highlighted) -> bool {
			const bool Clicked = Ui()->DoButtonLogic(pId, 0, pRect, BUTTONFLAG_LEFT) != 0;
			const bool Active = Ui()->CheckActiveItem(pId);
			const bool Hot = Ui()->HotItem() == pId || Active;
			const CUIRect TileRect = TClientLiquidGlass::ScaleRectCenter(*pRect, TClientLiquidGlass::SamplePressScale(pId, Active, Hot));
			const ColorRGBA Bg = Highlighted ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.20f) : ColorRGBA(1.0f, 1.0f, 1.0f, Hot ? 0.14f : 0.085f);
			const ColorRGBA Bd = Hot ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.36f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), TileRect, Bg, Bd, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(14.0f), 1.0f);

				CUIRect Text = TileRect;
				Text.VMargin(TClientLiquidGlass::Px(14.0f), &Text);
				CUIRect Key;
				Text.VSplitRight(TClientLiquidGlass::Px(52.0f), &Text, &Key);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				Ui()->DoLabel(&Text, pLabel, TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
				Ui()->DoLabel(&Key, pHotkey, TClientLiquidGlass::Px(11.5f), TEXTALIGN_MR);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				return Clicked;
		};

	CUIRect Left, Right, RowBottom;
	Card.HSplitTop(TileHeight, &Row, &Card);
	Row.VSplitMid(&Left, &Right, TileGap);
	static CButtonContainer s_LocalServer, s_Settings;
	const bool LocalServerRunning = GameClient()->m_LocalServer.IsServerRunning();
		if(DoGlassTile(&s_LocalServer, LocalServerRunning ? Localize("Stop server") : TCLocalize("Local test server"), "R", &Left, LocalServerRunning) || CheckHotKey(KEY_R))
	{
		if(LocalServerRunning)
			GameClient()->m_LocalServer.KillServer();
		else
			GameClient()->m_LocalServer.RunServer({});
	}
		if(DoGlassTile(&s_Settings, TCLocalize("Client settings"), "S", &Right, false) || CheckHotKey(KEY_S))
	{
		GameClient()->m_Menus.SetShowStart(false);
		GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
	}
	Card.HSplitTop(TileGap, nullptr, &Card);

	Card.HSplitTop(TileHeight, &RowBottom, &Card);
	RowBottom.VSplitMid(&Left, &Right, TileGap);
	static CButtonContainer s_Demos, s_Editor;
		if(DoGlassTile(&s_Demos, TCLocalize("Demo recordings"), "D", &Left, false) || CheckHotKey(KEY_D))
	{
		GameClient()->m_Menus.SetShowStart(false);
		GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_DEMOS);
	}
		if(DoGlassTile(&s_Editor, TCLocalize("Map editor"), "E", &Right, GameClient()->Editor()->HasUnsavedData()) || CheckHotKey(KEY_E))
		{
			g_Config.m_ClEditor = 1;
			Input()->MouseModeRelative();
		}

		// 开始页中间：新界面总开关（一键切换液态玻璃新界面 / 经典界面）
		{
			Card.HSplitTop(MasterSwitchGap, nullptr, &Card);
			CUIRect SwitchCard;
			Card.HSplitTop(MasterSwitchHeight, &SwitchCard, &Card);
			static CButtonContainer s_StartMasterGlassToggle;
			const bool RowHot = Ui()->HotItem() == &s_StartMasterGlassToggle || Ui()->CheckActiveItem(&s_StartMasterGlassToggle);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), SwitchCard,
				ColorRGBA(1.0f, 1.0f, 1.0f, RowHot ? 0.13f : 0.085f),
				ColorRGBA(1.0f, 1.0f, 1.0f, RowHot ? 0.28f : 0.16f),
				IGraphics::CORNER_ALL, TClientLiquidGlass::Px(14.0f), 1.0f);

			CUIRect Inner = SwitchCard;
			Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
			const float SwitchH = TClientLiquidGlass::Px(19.0f);
			const float SwitchW = SwitchH * 1.78f;
			CUIRect TextCol, SwitchSlot;
			Inner.VSplitRight(SwitchW, &TextCol, &SwitchSlot);
			TextCol.VSplitRight(TClientLiquidGlass::Px(10.0f), &TextCol, nullptr);

			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&TextCol, TCLocalize("Liquid Glass UI"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			SwitchSlot.HMargin((SwitchSlot.h - SwitchH) * 0.5f, &SwitchSlot);
			const ColorRGBA OnCol(0.204f, 0.780f, 0.349f, 1.0f);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), SwitchSlot, OnCol, OnCol, OnCol, OnCol, IGraphics::CORNER_ALL, SwitchSlot.h * 0.5f);
			const float KnobPad = SwitchH * 0.11f;
			const float KnobSize = SwitchH - 2.0f * KnobPad;
			CUIRect Knob{SwitchSlot.x + SwitchSlot.w - KnobPad - KnobSize, SwitchSlot.y + KnobPad, KnobSize, KnobSize};
			const ColorRGBA KnobCol(1.0f, 1.0f, 1.0f, 1.0f);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), Knob, KnobCol, KnobCol, KnobCol, KnobCol, IGraphics::CORNER_ALL, Knob.h * 0.5f);

			if(Ui()->DoButtonLogic(&s_StartMasterGlassToggle, 1, &SwitchCard, BUTTONFLAG_LEFT))
				g_Config.m_TcUiLiquidGlass = 0;
		}

		#if defined(CONF_AUTOUPDATE)
		const IUpdater::EUpdaterState UpdateState = Updater()->GetCurrentState();
		const bool NeedUpdate = GameClient()->m_TClient.NeedUpdate();
		if((UpdateState == IUpdater::CLEAN && NeedUpdate) || UpdateState == IUpdater::NEED_RESTART || UpdateState == IUpdater::FAIL || (UpdateState >= IUpdater::GETTING_MANIFEST && UpdateState < IUpdater::NEED_RESTART))
		{
			Card.HSplitTop(UpdateRowGap, nullptr, &Card);
			Card.HSplitTop(UpdateRowHeight, &Row, &Card);
				CUIRect UpdateText, UpdateButton;
					Row.VSplitRight(TClientLiquidGlass::Px(92.0f), &UpdateText, &UpdateButton);
					UpdateText.VSplitRight(TClientLiquidGlass::Px(8.0f), &UpdateText, nullptr);
					if(UpdateState == IUpdater::CLEAN && NeedUpdate)
					{
						char aUpdate[96];
						str_format(aUpdate, sizeof(aUpdate), Localize("TClient %s is out!"), GameClient()->m_TClient.m_aVersionStr);
						Ui()->DoLabel(&UpdateText, aUpdate, TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
						static CButtonContainer s_Update;
						if(GameClient()->m_Menus.DoButton_Menu(&s_Update, Localize("Update now"), 0, &UpdateButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(13.0f)))
							Updater()->InitiateUpdate();
					}
					else if(UpdateState == IUpdater::NEED_RESTART)
					{
						Ui()->DoLabel(&UpdateText, TCLocalize("TClient updated!"), TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
					static CButtonContainer s_Restart;
					if(GameClient()->m_Menus.DoButton_Menu(&s_Restart, Localize("Restart"), 0, &UpdateButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(13.0f)))
						Client()->Restart();
				}
				else if(UpdateState >= IUpdater::GETTING_MANIFEST && UpdateState < IUpdater::NEED_RESTART)
				{
					char aFile[64];
					Updater()->GetCurrentFile(aFile, sizeof(aFile));
					str_format(aVersion, sizeof(aVersion), Localize("Downloading %s:"), aFile);
					Ui()->DoLabel(&UpdateText, aVersion, TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
					Ui()->RenderProgressBar(UpdateButton, Updater()->GetCurrentPercent() / 100.0f);
				}
				else
					Ui()->DoLabel(&UpdateText, Localize("Update failed! Check log…"), TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
		}
		#endif

	const bool UsedEscape = Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE);
	if(UsedEscape || CheckHotKey(KEY_Q))
	{
		if(UsedEscape || GameClient()->Editor()->HasUnsavedData() || (GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmQuitTime && g_Config.m_ClConfirmQuitTime >= 0))
			GameClient()->m_Menus.ShowQuitPopup();
		else
			Client()->Quit();
	}
}

bool CMenusStart::CheckHotKey(int Key) const
{
	return !Input()->ShiftIsPressed() && !Input()->ModifierIsPressed() && !Input()->AltIsPressed() && // no modifier
	       Input()->KeyPress(Key) &&
	       !GameClient()->m_GameConsole.IsActive();
}
