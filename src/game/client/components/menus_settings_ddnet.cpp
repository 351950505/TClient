/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/dbg.h>
#include <base/fs.h>
#include <base/str.h>

#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>
#include <engine/updater.h>

#include <game/client/components/background.h>
#include <game/client/components/mapimages.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tooltips.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <vector>

void CMenus::RenderSettingsDDNet(CUIRect MainView)
{
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float RowH = LiquidGlass ? TClientLiquidGlass::Px(26.0f) : 20.0f;
	const float RowGap = LiquidGlass ? TClientLiquidGlass::Px(3.0f) : 2.0f;
	const float SectionFont = LiquidGlass ? TClientLiquidGlass::Px(15.0f) : 20.0f;
	const float SectionH = LiquidGlass ? TClientLiquidGlass::Px(24.0f) : 30.0f;
	const float BodyFont = LiquidGlass ? TClientLiquidGlass::Px(12.5f) : 14.0f;
	const float CardGap = LiquidGlass ? TClientLiquidGlass::Px(14.0f) : 16.0f;
	const float ColGap = LiquidGlass ? TClientLiquidGlass::Px(18.0f) : 20.0f;

	CUIRect Button, Left, Right, Label;

#if defined(CONF_AUTOUPDATE)
	CUIRect UpdaterRect;
	MainView.HSplitBottom(LiquidGlass ? TClientLiquidGlass::Px(28.0f) : 20.0f, &MainView, &UpdaterRect);
	MainView.HSplitBottom(LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 5.0f, &MainView, nullptr);
#endif

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 3.0f * RowH;
	ScrollParams.m_ScrollbarThickness = LiquidGlass ? TClientLiquidGlass::Px(12.0f) : 14.0f;
	ScrollParams.m_ScrollbarMargin = LiquidGlass ? TClientLiquidGlass::Px(3.0f) : 4.0f;
	ScrollParams.m_SliderMinSize = LiquidGlass ? TClientLiquidGlass::Px(25.0f) : 25.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	const float ScrollTop = MainView.y;
	static float s_PrevScrollTop = 0.0f;
	static std::vector<CUIRect> s_SectionCards;

	if(LiquidGlass)
	{
		MainView.VMargin(TClientLiquidGlass::Px(4.0f), &MainView);
		const float PadX = TClientLiquidGlass::Px(12.0f);
		const float PadY = TClientLiquidGlass::Px(9.0f);
		for(CUIRect Card : s_SectionCards)
		{
			Card.y -= s_PrevScrollTop - ScrollTop;
			Card.x -= PadX;
			Card.w += PadX * 2.0f;
			Card.y -= PadY;
			Card.h += PadY * 2.0f;
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), Card);
		}
	}
	s_PrevScrollTop = ScrollTop;
	s_SectionCards.clear();

	MainView.VSplitMid(&Left, &Right, ColGap);
	if(LiquidGlass)
	{
		Left.VMargin(TClientLiquidGlass::Px(10.0f), &Left);
		Right.VMargin(TClientLiquidGlass::Px(10.0f), &Right);
		Left.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &Left);
		Right.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &Right);
	}

	auto BeginSection = [&](CUIRect &Col, const char *pTitle) {
		if(LiquidGlass)
			s_SectionCards.push_back(Col);
		Col.HSplitTop(SectionH, &Label, &Col);
		if(LiquidGlass)
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		Ui()->DoLabel(&Label, pTitle, SectionFont, TEXTALIGN_ML);
		if(LiquidGlass)
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		Col.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(4.0f) : 5.0f, nullptr, &Col);
	};

	auto EndSection = [&](CUIRect &Col) {
		if(LiquidGlass && !s_SectionCards.empty())
			s_SectionCards.back().h = Col.y - s_SectionCards.back().y;
		Col.HSplitTop(CardGap, nullptr, &Col);
	};

	auto NextRow = [&](CUIRect &Col, CUIRect &Out) {
		Col.HSplitTop(RowH, &Out, &Col);
		Col.HSplitTop(RowGap, nullptr, &Col);
	};

	// ===== LEFT COLUMN: Demo -> Gameplay -> Background =====
	BeginSection(Left, Localize("Demo"));
	NextRow(Left, Button);
	if(DoButton_CheckBox(&g_Config.m_ClAutoRaceRecord, Localize("Save the best demo of each race"), g_Config.m_ClAutoRaceRecord, &Button))
		g_Config.m_ClAutoRaceRecord ^= 1;

	NextRow(Left, Button);
	if(DoButton_CheckBox(&g_Config.m_ClReplays, Localize("Enable replays"), g_Config.m_ClReplays, &Button))
	{
		g_Config.m_ClReplays ^= 1;
		if(Client()->State() == IClient::STATE_ONLINE)
			Client()->DemoRecorder_UpdateReplayRecorder();
	}
	if(g_Config.m_ClReplays)
	{
		NextRow(Left, Button);
		Ui()->DoScrollbarOption(&g_Config.m_ClReplayLength, &g_Config.m_ClReplayLength, &Button, Localize("Default length"), 10, 600, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE);
	}
	EndSection(Left);

	BeginSection(Left, Localize("Gameplay"));
	NextRow(Left, Button);
	Ui()->DoScrollbarOption(&g_Config.m_ClOverlayEntities, &g_Config.m_ClOverlayEntities, &Button, Localize("Overlay entities"), 0, 100);

	NextRow(Left, Button);
	if(DoButton_CheckBox(&g_Config.m_ClTextEntities, Localize("Show text entities"), g_Config.m_ClTextEntities, &Button))
		g_Config.m_ClTextEntities ^= 1;
	if(g_Config.m_ClTextEntities)
	{
		NextRow(Left, Button);
		if(Ui()->DoScrollbarOption(&g_Config.m_ClTextEntitiesSize, &g_Config.m_ClTextEntitiesSize, &Button, Localize("Size"), 20, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE))
			GameClient()->m_MapImages.SetTextureScale(g_Config.m_ClTextEntitiesSize);
	}

	NextRow(Left, Button);
	if(DoButton_CheckBox(&g_Config.m_ClShowOthers, Localize("Show others"), g_Config.m_ClShowOthers == SHOW_OTHERS_ON, &Button))
		g_Config.m_ClShowOthers = g_Config.m_ClShowOthers != SHOW_OTHERS_ON ? SHOW_OTHERS_ON : SHOW_OTHERS_OFF;

	NextRow(Left, Button);
	Ui()->DoScrollbarOption(&g_Config.m_ClShowOthersAlpha, &g_Config.m_ClShowOthersAlpha, &Button, Localize("Opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
	GameClient()->m_Tooltips.DoToolTip(&g_Config.m_ClShowOthersAlpha, &Button, Localize("Adjust the opacity of entities belonging to other teams, such as tees and name plates"));

	NextRow(Left, Button);
	static int s_ShowOwnTeamId = 0;
	if(DoButton_CheckBox(&s_ShowOwnTeamId, Localize("Show others (own team only)"), g_Config.m_ClShowOthers == SHOW_OTHERS_ONLY_TEAM, &Button))
		g_Config.m_ClShowOthers = g_Config.m_ClShowOthers != SHOW_OTHERS_ONLY_TEAM ? SHOW_OTHERS_ONLY_TEAM : SHOW_OTHERS_OFF;

	NextRow(Left, Button);
	if(DoButton_CheckBox(&g_Config.m_ClShowQuads, Localize("Show background quads"), g_Config.m_ClShowQuads, &Button))
		g_Config.m_ClShowQuads ^= 1;
	GameClient()->m_Tooltips.DoToolTip(&g_Config.m_ClShowQuads, &Button, Localize("Quads are used for background decoration"));

	NextRow(Left, Button);
	if(DoSliderFloat(&g_Config.m_ClDefaultZoom, &g_Config.m_ClDefaultZoom, &Button, Localize("Default zoom"), 0.0f, 20.0f, 0.1f, ""))
		GameClient()->m_Camera.SetZoom(CCamera::ZoomStepsToValue(CCamera::DefaultZoomSteps()), g_Config.m_ClSmoothZoomTime, true);
	EndSection(Left);

	BeginSection(Left, Localize("Background"));
	ColorRGBA GreyDefault(0.5f, 0.5f, 0.5f, 1);
	static CButtonContainer s_ResetId1;
	DoLine_ColorPicker(&s_ResetId1, RowH, BodyFont, RowGap, &Left, Localize("Regular background color"), &g_Config.m_ClBackgroundColor, GreyDefault, false);

	static CButtonContainer s_ResetId2;
	DoLine_ColorPicker(&s_ResetId2, RowH, BodyFont, RowGap, &Left, Localize("Entities background color"), &g_Config.m_ClBackgroundEntitiesColor, GreyDefault, false);

	CUIRect MapRow, EditBox, ReloadButton, PickerButton;
	NextRow(Left, MapRow);
	MapRow.VSplitLeft(LiquidGlass ? TClientLiquidGlass::Px(80.0f) : 100.0f, &Label, &EditBox);
	const float IconBtnW = LiquidGlass ? TClientLiquidGlass::Px(28.0f) : 27.5f;
	EditBox.VSplitRight(IconBtnW * 2.0f + (LiquidGlass ? TClientLiquidGlass::Px(5.0f) : 5.0f), &EditBox, &PickerButton);
	EditBox.VSplitRight(LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 5.0f, &EditBox, nullptr);
	PickerButton.VSplitMid(&ReloadButton, &PickerButton, LiquidGlass ? TClientLiquidGlass::Px(5.0f) : 5.0f);

	Ui()->DoLabel(&Label, Localize("Map"), BodyFont, TEXTALIGN_ML);
	static CLineInput s_BackgroundEntitiesInput(g_Config.m_ClBackgroundEntities, sizeof(g_Config.m_ClBackgroundEntities));
	Ui()->DoEditBox(&s_BackgroundEntitiesInput, &EditBox, BodyFont);

	static CButtonContainer s_BackgroundEntitiesMapPicker, s_BackgroundEntitiesReload;
	if(LiquidGlass)
	{
		TClientLiquidGlass::DrawPillButton(Graphics(), ReloadButton, Ui()->HotItem() == &s_BackgroundEntitiesReload, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(7.0f));
		TClientLiquidGlass::DrawPillButton(Graphics(), PickerButton, Ui()->HotItem() == &s_BackgroundEntitiesMapPicker, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(7.0f));
	}
	if(Ui()->DoButton_FontIcon(&s_BackgroundEntitiesReload, FontIcon::ARROW_ROTATE_RIGHT, 0, &ReloadButton, BUTTONFLAG_LEFT))
		GameClient()->m_Background.LoadBackground();
	if(Ui()->DoButton_FontIcon(&s_BackgroundEntitiesMapPicker, FontIcon::FOLDER, 0, &PickerButton, BUTTONFLAG_LEFT))
	{
		static SPopupMenuId s_PopupMapPickerId;
		static CPopupMapPickerContext s_PopupMapPickerContext;
		s_PopupMapPickerContext.m_pMenus = this;
		s_PopupMapPickerContext.MapListPopulate();
		Ui()->DoPopupMenu(&s_PopupMapPickerId, Ui()->MouseX(), Ui()->MouseY(), 300.0f, 250.0f, &s_PopupMapPickerContext, PopupMapPicker);
	}

	NextRow(Left, Button);
	const bool UseCurrentMap = str_comp(g_Config.m_ClBackgroundEntities, CURRENT_MAP) == 0;
	static int s_UseCurrentMapId = 0;
	if(DoButton_CheckBox(&s_UseCurrentMapId, Localize("Use current map as background"), UseCurrentMap, &Button))
	{
		if(UseCurrentMap)
			g_Config.m_ClBackgroundEntities[0] = '\0';
		else
			str_copy(g_Config.m_ClBackgroundEntities, CURRENT_MAP);
		GameClient()->m_Background.LoadBackground();
	}

	NextRow(Left, Button);
	if(DoButton_CheckBox(&g_Config.m_ClBackgroundShowTilesLayers, Localize("Show tiles layers from BG map"), g_Config.m_ClBackgroundShowTilesLayers, &Button))
		g_Config.m_ClBackgroundShowTilesLayers ^= 1;
	EndSection(Left);

	// ===== RIGHT COLUMN: Ghost -> AntiPing -> Miscellaneous =====
	BeginSection(Right, Localize("Ghost"));
	NextRow(Right, Button);
	if(DoButton_CheckBox(&g_Config.m_ClRaceGhost, Localize("Enable ghost"), g_Config.m_ClRaceGhost, &Button))
		g_Config.m_ClRaceGhost ^= 1;
	GameClient()->m_Tooltips.DoToolTip(&g_Config.m_ClRaceGhost, &Button, Localize("When you cross the start line, show a ghost tee replicating the movements of your best time"));

	if(g_Config.m_ClRaceGhost)
	{
		NextRow(Right, Button);
		if(DoButton_CheckBox(&g_Config.m_ClRaceShowGhost, Localize("Show ghost"), g_Config.m_ClRaceShowGhost, &Button))
			g_Config.m_ClRaceShowGhost ^= 1;

		NextRow(Right, Button);
		Ui()->DoScrollbarOption(&g_Config.m_ClRaceGhostAlpha, &g_Config.m_ClRaceGhostAlpha, &Button, Localize("Opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");

		NextRow(Right, Button);
		if(DoButton_CheckBox(&g_Config.m_ClRaceSaveGhost, Localize("Save ghost"), g_Config.m_ClRaceSaveGhost, &Button))
			g_Config.m_ClRaceSaveGhost ^= 1;

		if(g_Config.m_ClRaceSaveGhost)
		{
			NextRow(Right, Button);
			if(DoButton_CheckBox(&g_Config.m_ClRaceGhostSaveBest, Localize("Only save improvements"), g_Config.m_ClRaceGhostSaveBest, &Button))
				g_Config.m_ClRaceGhostSaveBest ^= 1;
		}
	}
	EndSection(Right);

	BeginSection(Right, Localize("AntiPing"));
	NextRow(Right, Button);
	Ui()->DoScrollbarOption(&g_Config.m_ClPredictionMargin, &g_Config.m_ClPredictionMargin, &Button, Localize("Prediction margin"), 1, 300);

	NextRow(Right, Button);
	if(DoButton_CheckBox(&g_Config.m_ClPredictEvents, Localize("Predict events (experimental)"), g_Config.m_ClPredictEvents, &Button))
		g_Config.m_ClPredictEvents ^= 1;

	NextRow(Right, Button);
	if(DoButton_CheckBox(&g_Config.m_ClAntiPing, Localize("AntiPing"), g_Config.m_ClAntiPing, &Button))
		g_Config.m_ClAntiPing ^= 1;
	GameClient()->m_Tooltips.DoToolTip(&g_Config.m_ClAntiPing, &Button, Localize("Tries to predict other entities to give a feel of low latency"));

	if(g_Config.m_ClAntiPing)
	{
		{
			int Pressed = std::min(g_Config.m_ClAntiPingPlayers, 2);
			const int Prev = Pressed;
			DoLine_RadioMenu(Right, Localize("AntiPing: predict other players"),
				m_vButtonContainersAntiPingPlayers,
				{Localize("Off", "AntiPing: predict other players"), Localize("All", "AntiPing: predict other players"), Localize("Interact", "AntiPing: predict other players")},
				{0, 1, 2},
				Pressed);
			if(Pressed != Prev)
				g_Config.m_ClAntiPingPlayers = Pressed;
			Right.HSplitTop(RowGap, nullptr, &Right);
		}

		if(g_Config.m_ClAntiPingPlayers >= 2)
		{
			bool PrevChecked = g_Config.m_ClAntiPingPlayers == 3;
			NextRow(Right, Button);
			if(DoButton_CheckBox(&g_Config.m_ClAntiPingPlayers, Localize("Always predict frozen players"), PrevChecked, &Button))
				g_Config.m_ClAntiPingPlayers = PrevChecked ? 2 : 3;
		}

		NextRow(Right, Button);
		if(DoButton_CheckBox(&g_Config.m_ClAntiPingWeapons, Localize("AntiPing: predict weapons"), g_Config.m_ClAntiPingWeapons, &Button))
			g_Config.m_ClAntiPingWeapons ^= 1;

		NextRow(Right, Button);
		if(DoButton_CheckBox(&g_Config.m_ClAntiPingGrenade, Localize("AntiPing: predict grenade paths"), g_Config.m_ClAntiPingGrenade, &Button))
			g_Config.m_ClAntiPingGrenade ^= 1;
	}
	EndSection(Right);

	BeginSection(Right, Localize("Miscellaneous"));
	static CButtonContainer s_ButtonTimeout;
	NextRow(Right, Button);
	if(DoButton_Menu(&s_ButtonTimeout, Localize("New random timeout code"), 0, &Button))
		Client()->GenerateTimeoutSeed();

	Right.HSplitTop(RowGap, nullptr, &Right);
	Right.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(18.0f) : 20.0f, &Label, &Right);
	Right.HSplitTop(2.0f, nullptr, &Right);
	Ui()->DoLabel(&Label, Localize("Run on join"), BodyFont, TEXTALIGN_ML);
	NextRow(Right, Button);
	static CLineInput s_RunOnJoinInput(g_Config.m_ClRunOnJoin, sizeof(g_Config.m_ClRunOnJoin));
	s_RunOnJoinInput.SetEmptyText(Localize("Chat command (e.g. showall 1)"));
	Ui()->DoEditBox(&s_RunOnJoinInput, &Button, BodyFont);

#if defined(CONF_FAMILY_WINDOWS)
	static CButtonContainer s_ButtonUnregisterShell;
	Right.HSplitTop(RowGap * 2.0f, nullptr, &Right);
	NextRow(Right, Button);
	if(DoButton_Menu(&s_ButtonUnregisterShell, Localize("Unregister protocol and file extensions"), 0, &Button))
		Client()->ShellUnregister();
#endif
	EndSection(Right);

	const float MaxBottom = std::max(Left.y, Right.y);
	CUIRect ContentEnd{MainView.x, MaxBottom, MainView.w, LiquidGlass ? TClientLiquidGlass::Px(8.0f) : 4.0f};
	s_ScrollRegion.AddRect(ContentEnd);
	s_ScrollRegion.End();

	// Updater
#if defined(CONF_AUTOUPDATE)
	{
		const bool NeedUpdate = GameClient()->m_TClient.NeedUpdate();
		IUpdater::EUpdaterState State = Updater()->GetCurrentState();

		char aBuf[256];
		if(NeedUpdate && State <= IUpdater::CLEAN)
		{
			str_format(aBuf, sizeof(aBuf), Localize("TClient %s is available:"), GameClient()->m_TClient.m_aVersionStr);
			UpdaterRect.VSplitLeft(TextRender()->TextWidth(BodyFont, aBuf, -1, -1.0f) + 10.0f, &UpdaterRect, &Button);
			Button.VSplitLeft(LiquidGlass ? TClientLiquidGlass::Px(104.0f) : 100.0f, &Button, nullptr);
			static CButtonContainer s_ButtonUpdate;
			if(DoButton_Menu(&s_ButtonUpdate, Localize("Update now"), 0, &Button))
				Updater()->InitiateUpdate();
		}
		else if(State >= IUpdater::GETTING_MANIFEST && State < IUpdater::NEED_RESTART)
			str_copy(aBuf, Localize("Updating…"));
		else if(State == IUpdater::NEED_RESTART)
		{
			str_copy(aBuf, Localize("TClient Client updated!"));
			m_NeedRestartUpdate = true;
		}
		else
		{
			str_copy(aBuf, Localize("No updates available"));
			UpdaterRect.VSplitLeft(TextRender()->TextWidth(BodyFont, aBuf, -1, -1.0f) + 10.0f, &UpdaterRect, &Button);
			Button.VSplitLeft(LiquidGlass ? TClientLiquidGlass::Px(104.0f) : 100.0f, &Button, nullptr);
			static CButtonContainer s_ButtonUpdate;
			if(DoButton_Menu(&s_ButtonUpdate, Localize("Check now"), 0, &Button))
				GameClient()->m_TClient.FetchTClientInfo();
		}
		Ui()->DoLabel(&UpdaterRect, aBuf, BodyFont, TEXTALIGN_ML);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	}
#endif
}

CUi::EPopupMenuFunctionResult CMenus::PopupMapPicker(void *pContext, CUIRect View, bool Active)
{
	CPopupMapPickerContext *pPopupContext = static_cast<CPopupMapPickerContext *>(pContext);
	CMenus *pMenus = pPopupContext->m_pMenus;

	static CListBox s_ListBox;
	s_ListBox.SetActive(Active);
	s_ListBox.DoStart(20.0f, pPopupContext->m_vMaps.size(), 1, 3, -1, &View, false);

	int MapIndex = 0;
	for(auto &Map : pPopupContext->m_vMaps)
	{
		MapIndex++;
		const CListboxItem Item = s_ListBox.DoNextItem(&Map, MapIndex == pPopupContext->m_Selection);
		if(!Item.m_Visible)
			continue;

		CUIRect Label, Icon;
		Item.m_Rect.VSplitLeft(20.0f, &Icon, &Label);

		char aLabelText[IO_MAX_PATH_LENGTH];
		str_copy(aLabelText, Map.m_aFilename);
		if(Map.m_IsDirectory)
			str_append(aLabelText, "/");

		const char *pIconType;
		if(!Map.m_IsDirectory)
		{
			pIconType = FontIcon::MAP;
		}
		else
		{
			if(!str_comp(Map.m_aFilename, ".."))
				pIconType = FontIcon::FOLDER_TREE;
			else
				pIconType = FontIcon::FOLDER;
		}

		pMenus->TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		pMenus->TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING);
		pMenus->Ui()->DoLabel(&Icon, pIconType, 12.0f, TEXTALIGN_ML);
		pMenus->TextRender()->SetRenderFlags(0);
		pMenus->TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

		pMenus->Ui()->DoLabel(&Label, aLabelText, 10.0f, TEXTALIGN_ML);
	}

	const int NewSelected = s_ListBox.DoEnd();
	pPopupContext->m_Selection = NewSelected >= 0 ? NewSelected : -1;
	if(s_ListBox.WasItemSelected() || s_ListBox.WasItemActivated())
	{
		const CMapListItem &SelectedItem = pPopupContext->m_vMaps[pPopupContext->m_Selection];

		if(SelectedItem.m_IsDirectory)
		{
			if(!str_comp(SelectedItem.m_aFilename, ".."))
			{
				dbg_assert(fs_parent_dir(pPopupContext->m_aCurrentMapFolder) == 0, "Parent folder item selected but there is no parent folder");
			}
			else
			{
				str_append(pPopupContext->m_aCurrentMapFolder, "/");
				str_append(pPopupContext->m_aCurrentMapFolder, SelectedItem.m_aFilename);
			}
			pPopupContext->MapListPopulate();
		}
		else
		{
			str_format(g_Config.m_ClBackgroundEntities, sizeof(g_Config.m_ClBackgroundEntities), "%s/%s", pPopupContext->m_aCurrentMapFolder, SelectedItem.m_aFilename);
			pMenus->GameClient()->m_Background.LoadBackground();
			return CUi::POPUP_CLOSE_CURRENT;
		}
	}

	return CUi::POPUP_KEEP_OPEN;
}

void CMenus::CPopupMapPickerContext::MapListPopulate()
{
	m_vMaps.clear();
	char aTemp[IO_MAX_PATH_LENGTH];
	str_format(aTemp, sizeof(aTemp), "maps/%s", m_aCurrentMapFolder);
	m_pMenus->Storage()->ListDirectoryInfo(IStorage::TYPE_ALL, aTemp, MapListFetchCallback, this);
	std::stable_sort(m_vMaps.begin(), m_vMaps.end(), CompareFilenameAscending);
	m_Selection = -1;
}

int CMenus::CPopupMapPickerContext::MapListFetchCallback(const CFsFileInfo *pInfo, int IsDir, int StorageType, void *pUser)
{
	CPopupMapPickerContext *pRealUser = (CPopupMapPickerContext *)pUser;
	if((!IsDir && !str_endswith(pInfo->m_pName, ".map")) || !str_comp(pInfo->m_pName, ".") || (!str_comp(pInfo->m_pName, "..") && (!str_comp(pRealUser->m_aCurrentMapFolder, ""))))
		return 0;

	CMapListItem Item;
	str_copy(Item.m_aFilename, pInfo->m_pName);
	Item.m_IsDirectory = IsDir;

	pRealUser->m_vMaps.emplace_back(Item);

	return 0;
}
