/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "ghost.h"
#include "menus.h"
#include "motd.h"
#include "voting.h"

#include <base/color.h>
#include <base/dbg.h>
#include <base/math.h>
#include <base/net.h>
#include <base/str.h>
#include <base/time.h>

#include <unordered_map>

#include <engine/console.h>
#include <engine/demo.h>
#include <engine/favorites.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/ghost.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/shared/localization.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/countryflags.h>
#include <game/client/components/tclient/ingame_actions.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/touch_controls.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <chrono>

using namespace std::chrono_literals;

void CMenus::RenderGame(CUIRect MainView)
{
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const auto TriggerDisconnectAction = [&]() {
		if((GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmDisconnectTime && g_Config.m_ClConfirmDisconnectTime >= 0) ||
			GameClient()->m_TouchControls.HasEditingChanges() ||
			GameClient()->m_Menus.m_MenusIngameTouchControls.UnsavedChanges())
		{
			char aBuf[256] = {'\0'};
			if(GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmDisconnectTime && g_Config.m_ClConfirmDisconnectTime >= 0)
			{
				str_copy(aBuf, Localize("Are you sure that you want to disconnect?"));
			}
			if(GameClient()->m_TouchControls.HasEditingChanges() ||
				GameClient()->m_Menus.m_MenusIngameTouchControls.UnsavedChanges())
			{
				if(aBuf[0] != '\0')
				{
					str_append(aBuf, "\n\n");
				}
				str_append(aBuf, Localize("There's an unsaved change in the touch controls editor, you might want to save it."));
			}
			PopupConfirm(Localize("Disconnect"), aBuf, Localize("Yes"), Localize("No"), &CMenus::PopupConfirmDisconnect);
		}
		else
		{
			Client()->Disconnect();
			RefreshBrowserTab(true);
		}
	};

	const auto ToggleTouchControlsEditor = [&]() {
		if(GameClient()->m_TouchControls.IsEditingActive() && m_MenusIngameTouchControls.UnsavedChanges())
		{
			m_MenusIngameTouchControls.m_pOldSelectedButton = GameClient()->m_TouchControls.SelectedButton();
			m_MenusIngameTouchControls.m_pNewSelectedButton = nullptr;
			PopupConfirm(Localize("Unsaved changes"), Localize("Save all changes before turning off the editor?"), Localize("Save"), Localize("Cancel"), &CMenus::PopupConfirmTurnOffEditor);
		}
		else
		{
			GameClient()->m_TouchControls.SetEditingActive(!GameClient()->m_TouchControls.IsEditingActive());
			if(GameClient()->m_TouchControls.IsEditingActive())
			{
				GameClient()->m_TouchControls.ResetVirtualVisibilities();
				m_MenusIngameTouchControls.m_EditElement = CMenusIngameTouchControls::EElementType::LAYOUT;
			}
			else
			{
				m_MenusIngameTouchControls.ResetButtonPointers();
			}
		}
	};

	const bool PracticeEnabled = GameClient()->m_FastPractice.Enabled();
	const bool CanTogglePractice = PracticeEnabled || GameClient()->m_FastPractice.CanEnable();
	const char *pPracticeAction = PracticeEnabled ? TCLocalize("End simulation") : TCLocalize("Simulation practice");
	const char *pPracticeState = PracticeEnabled ?
		(GameClient()->m_FastPractice.Active() ? TCLocalize("On") : TCLocalize("Starting")) : TCLocalize("Off");
	// 工具提示在菜单返回后绘制，动态计时文本需要保持有效。
	str_copy(m_aPracticeTooltip, CanTogglePractice ?
		TCLocalize("Local simulation with /tp and /tc ready. Your real character is not paused; simulation times are not server results.") :
		TCLocalize("Simulation practice needs an active local character, outside spectator or paused mode."));
	CFastPractice::SLocalRaceState RaceState;
	if(PracticeEnabled && GameClient()->m_FastPractice.GetLocalRaceState(RaceState) && !RaceState.m_Finished && RaceState.m_StartTick >= 0 && RaceState.m_CurrentTick >= RaceState.m_StartTick)
	{
		char aTime[32], aTimeInfo[192];
		str_time((int64_t)(RaceState.m_CurrentTick - RaceState.m_StartTick) * 100 / Client()->GameTickSpeed(), ETimeFormat::HOURS_CENTISECS, aTime, sizeof(aTime));
		str_format(aTimeInfo, sizeof(aTimeInfo), "\n%s: %s (%s)", TCLocalize("Simulation time"), aTime, TCLocalize("not a server result"));
		str_append(m_aPracticeTooltip, aTimeInfo);
	}
	const char *pPracticeTip = m_aPracticeTooltip;

	if(IngameGlass && !(g_Config.m_ClTouchControls && GameClient()->m_TouchControls.IsEditingActive()))
	{
		using TClientLiquidGlass::Px;
		if(g_Config.m_ClTouchControls)
		{
			m_MenusIngameTouchControls.m_NeedUpdatePreview = true;
			GameClient()->m_TouchControls.SetPreviewAllButtons(false);
		}

		bool Paused = false;
		bool Spec = false;
		const int LocalId = GameClient()->m_Snap.m_LocalClientId;
		if(LocalId >= 0 && LocalId < MAX_CLIENTS)
		{
			Paused = GameClient()->m_aClients[LocalId].m_Paused;
			Spec = GameClient()->m_aClients[LocalId].m_Spec;
		}
		if(GameClient()->m_FastPractice.IsLocalSpectating())
		{
			Spec = true;
		}
		const bool HasLocalInfo = GameClient()->m_Snap.m_pLocalInfo != nullptr;
		const int LocalTeam = HasLocalInfo ? GameClient()->m_Snap.m_pLocalInfo->m_Team : TEAM_SPECTATORS;
		const bool InSpectators = LocalTeam == TEAM_SPECTATORS;
		const bool Recording = DemoRecorder(RECORDER_MANUAL)->IsRecording();
		const bool TouchRowVisible = g_Config.m_ClTouchControls != 0;

		const float OuterPad = Px(16.0f);
		const float GridGap = Px(12.0f);
		const float CardHeadH = Px(31.0f);
		const float ActionPad = Px(12.0f);
		const float TileH = Px(44.0f);
		const float TileGap = Px(8.0f);
		const float TouchRowH = TouchRowVisible ? Px(40.0f) : 0.0f;
		const float LeftCardH = CardHeadH + ActionPad * 2.0f + TileH * 4.0f + TileGap * 3.0f + TouchRowH;

		const float StatSectionH = Px(66.0f);
		const float RosterSectionH = Px(56.0f);
		const float RoomQuickH = Px(102.0f);
		const float RightCardH = CardHeadH + StatSectionH + RosterSectionH + RoomQuickH;
		const float ContentH = std::max(LeftCardH, RightCardH);
		const float ShellH = std::min(MainView.h, ContentH + OuterPad * 2.0f);

		CUIRect Shell = MainView;
		Shell.HSplitTop(ShellH, &Shell, nullptr);
		TClientLiquidGlass::DrawIngameSurface(Graphics(), Shell, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, Px(22.0f));

		CUIRect Inner = Shell;
		Inner.Margin(OuterPad, &Inner);

		CUIRect LeftCol, RightCol;
		const float LeftW = (Inner.w - GridGap) * (1.15f / 2.15f);
		Inner.VSplitLeft(LeftW, &LeftCol, &RightCol);
		RightCol.VSplitLeft(GridGap, nullptr, &RightCol);
		LeftCol.HSplitTop(ContentH, &LeftCol, nullptr);
		RightCol.HSplitTop(ContentH, &RightCol, nullptr);

		TClientLiquidGlass::DrawIosGroupCard(Graphics(), LeftCol);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), RightCol);

		const auto DrawCardHeader = [&](CUIRect &Card, const char *pTitle, const char *pMeta) {
			CUIRect Head;
			Card.HSplitTop(CardHeadH, &Head, &Card);
			Graphics()->DrawRect(Head.x, Head.y + Head.h - TClientLiquidGlass::OnePhysicalPixel(Graphics()),
				Head.w, TClientLiquidGlass::OnePhysicalPixel(Graphics()),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_NONE, 0.0f);
			Head.VMargin(Px(14.0f), &Head);
			CUIRect LeftText, RightText;
			Head.VSplitMid(&LeftText, &RightText, Px(8.0f));
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
			Ui()->DoLabel(&LeftText, pTitle, Px(11.0f), TEXTALIGN_ML);
			if(pMeta && pMeta[0] != '\0')
			{
				SLabelProperties Props;
				Props.m_MaxWidth = RightText.w;
				Props.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&RightText, pMeta, Px(11.0f), TEXTALIGN_MR, Props);
			}
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		};

		DrawCardHeader(LeftCol, TCLocalize("Quick match actions"), TCLocalize("Single-key shortcuts"));

		const bool ShortcutsAllowed = !Ui()->IsPopupOpen() &&
			Ui()->ActiveItem() == nullptr &&
			!GameClient()->m_Chat.IsActive() &&
			!GameClient()->m_GameConsole.IsActive() &&
			!Input()->ModifierIsPressed() &&
			!Input()->AltIsPressed() &&
			!Input()->ShiftIsPressed();

		const auto DrawActionTile = [&](const CButtonContainer *pId, const CUIRect &Rect, const char *pIcon, const char *pLabel, const char *pKbd, bool Enabled, bool ActiveState, bool Danger, int KeyCode, const char *pTooltip = nullptr) -> bool {
			const bool Hot = Enabled && (Ui()->HotItem() == pId || Ui()->CheckActiveItem(pId));
			const float Scale = Enabled ? TClientLiquidGlass::SamplePressScale(pId, Ui()->CheckActiveItem(pId), Hot) : 1.0f;
			const CUIRect DrawR = TClientLiquidGlass::ScaleRectCenter(Rect, Scale);
			ColorRGBA Fill, Border, TextCol, IconCol;
			if(Danger)
			{
				Fill = Hot ? ColorRGBA(1.0f, 0.27f, 0.23f, 0.24f) : ColorRGBA(1.0f, 0.27f, 0.23f, 0.13f);
				Border = ColorRGBA(1.0f, 0.27f, 0.23f, Hot ? 0.44f : 0.28f);
				TextCol = ColorRGBA(1.0f, 0.557f, 0.525f, 0.96f);
				IconCol = TextCol;
			}
			else if(!Enabled)
			{
				Fill = ColorRGBA(0.502f, 0.525f, 0.588f, 0.06f);
				Border = ColorRGBA(1.0f, 1.0f, 1.0f, 0.06f);
				TextCol = ColorRGBA(0.886f, 0.910f, 0.949f, 0.36f);
				IconCol = TextCol;
			}
			else if(ActiveState)
			{
				const ColorRGBA Acc = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, DrawR.x, DrawR.y);
				Fill = Acc.WithAlpha(Hot ? 0.30f : 0.22f);
				Border = Acc.WithAlpha(0.55f);
				TextCol = ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f);
				IconCol = ColorRGBA(1.0f, 1.0f, 1.0f, 0.95f);
			}
			else
			{
				Fill = Hot ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f) : ColorRGBA(0.502f, 0.525f, 0.588f, 0.14f);
				Border = ColorRGBA(1.0f, 1.0f, 1.0f, Hot ? 0.22f : 0.10f);
				TextCol = ColorRGBA(1.0f, 1.0f, 1.0f, 0.95f);
				IconCol = ColorRGBA(0.886f, 0.910f, 0.949f, 0.78f);
			}
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), DrawR, Fill, Border, IGraphics::CORNER_ALL, Px(13.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));

			CUIRect Content = DrawR;
			Content.VMargin(Px(11.0f), &Content);
			if(pKbd && pKbd[0] != '\0')
			{
				const float KbdFont = Px(10.0f);
				const float KbdW = std::max(Px(19.0f), TextRender()->TextWidth(KbdFont, pKbd) + Px(10.0f));
				CUIRect KbdSlot, KbdBadge;
				Content.VSplitRight(KbdW, &Content, &KbdSlot);
				Content.VSplitRight(Px(6.0f), &Content, nullptr);
				KbdBadge = KbdSlot;
				KbdBadge.HMargin( std::max(0.0f, (KbdSlot.h - Px(18.0f)) * 0.5f), &KbdBadge);
				KbdBadge.Draw(ColorRGBA(0.502f, 0.525f, 0.588f, Enabled ? 0.22f : 0.10f), IGraphics::CORNER_ALL, Px(6.0f));
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, Enabled ? 0.70f : 0.32f));
				Ui()->DoLabel(&KbdBadge, pKbd, KbdFont, TEXTALIGN_MC);
			}

			CUIRect IconRect;
			Content.VSplitLeft(Px(16.0f), &IconRect, &Content);
			Content.VSplitLeft(Px(7.0f), nullptr, &Content);
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(IconCol);
			Ui()->DoLabel(&IconRect, pIcon, Px(12.0f), TEXTALIGN_MC);
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

			TextRender()->TextColor(TextCol);
			SLabelProperties LabelProps;
			LabelProps.m_MaxWidth = Content.w;
			LabelProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&Content, pLabel, Px(12.5f), TEXTALIGN_ML, LabelProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			if(pTooltip && pTooltip[0] != '\0')
				GameClient()->m_Tooltips.DoToolTip(pId, &Rect, pTooltip);

			bool Triggered = false;
			if(Enabled)
			{
				if(Ui()->DoButtonLogic(pId, 0, &Rect, BUTTONFLAG_LEFT))
					Triggered = true;
				else if(ShortcutsAllowed && KeyCode > 0 && Input()->KeyPress(KeyCode))
					Triggered = true;
			}
			return Triggered;
		};

		CUIRect ActionArea = LeftCol;
		if(TouchRowVisible)
		{
			CUIRect TouchBar;
			ActionArea.HSplitBottom(TouchRowH, &ActionArea, &TouchBar);
			Graphics()->DrawRect(TouchBar.x, TouchBar.y, TouchBar.w, TClientLiquidGlass::OnePhysicalPixel(Graphics()),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_NONE, 0.0f);
			TouchBar.VMargin(Px(12.0f), &TouchBar);
			TouchBar.HMargin(Px(6.0f), &TouchBar);

			CUIRect ConsoleBtn, RconBtn, EditTouchBtn;
			TouchBar.VSplitRight(Px(86.0f), &TouchBar, &ConsoleBtn);
			TouchBar.VSplitRight(Px(6.0f), &TouchBar, nullptr);
			TouchBar.VSplitRight(Px(106.0f), &TouchBar, &RconBtn);
			TouchBar.VSplitRight(Px(8.0f), &EditTouchBtn, nullptr);

			static char s_GlassTouchCheckbox;
			if(DoButton_CheckBox(&s_GlassTouchCheckbox, Localize("Edit touch controls"), GameClient()->m_TouchControls.IsEditingActive(), &EditTouchBtn))
				ToggleTouchControlsEditor();

			static CButtonContainer s_GlassRconBtn, s_GlassConBtn;
			if(DoButton_Menu(&s_GlassRconBtn, Localize("Remote console"), 0, &RconBtn))
				Console()->ExecuteLine("toggle_remote_console", IConsole::CLIENT_ID_UNSPECIFIED);
			if(DoButton_Menu(&s_GlassConBtn, Localize("Console"), 0, &ConsoleBtn))
				Console()->ExecuteLine("toggle_local_console", IConsole::CLIENT_ID_UNSPECIFIED);
		}

		ActionArea.Margin(ActionPad, &ActionArea);
		CUIRect aTileRects[8];
		for(int Row = 0; Row < 4; ++Row)
		{
			CUIRect RowRect;
			ActionArea.HSplitTop(TileH, &RowRect, &ActionArea);
			if(Row < 3)
				ActionArea.HSplitTop(TileGap, nullptr, &ActionArea);
			RowRect.VSplitMid(&aTileRects[Row * 2], &aTileRects[Row * 2 + 1], TileGap);
		}

		static CButtonContainer s_aActionTiles[8];

		// 1. 进入观战 / 加入对局 (S)
		const bool CanSwitchTeam = HasLocalInfo && GameClient()->m_Snap.m_pGameInfoObj != nullptr && !Paused && !Spec && !Client()->DummyConnecting() &&
			(InSpectators || g_Config.m_ClDummy == 0 || Client()->DummyConnected());
		if(DrawActionTile(&s_aActionTiles[0], aTileRects[0],
			   InSpectators ? FontIcon::PLAY : FontIcon::EYE,
			   InSpectators ? Localize("Join game") : TCLocalize("Enter spectate"),
			   "S", CanSwitchTeam, InSpectators, false, KEY_S))
		{
			if(InSpectators)
				GameClient()->SendSwitchTeam(GameClient()->IsTeamPlay() ? TEAM_RED : TEAM_GAME);
			else
				GameClient()->SendSwitchTeam(TEAM_SPECTATORS);
			SetActive(false);
		}

		// 2. 暂停角色 / 继续游戏 (P)
		const bool CanPause = (GameClient()->m_FastPractice.Enabled() || GameClient()->m_ReceivedDDNetPlayer) && HasLocalInfo && (!InSpectators || Paused || Spec);
		if(DrawActionTile(&s_aActionTiles[1], aTileRects[1],
			   (Paused || Spec) ? FontIcon::PLAY : FontIcon::PAUSE,
			   (Paused || Spec) ? TCLocalize("Resume game") : TCLocalize("Pause tee"),
			   "P", CanPause, Paused || Spec, false, KEY_P))
		{
			Console()->ExecuteLine("say /pause", IConsole::CLIENT_ID_UNSPECIFIED);
			SetActive(false);
		}

		// 3. 自杀重生 (K)
		const bool CanKill = HasLocalInfo && !InSpectators && !Paused && !Spec;
		if(DrawActionTile(&s_aActionTiles[2], aTileRects[2],
			   FontIcon::ARROW_ROTATE_LEFT,
			   TCLocalize("Kill & respawn"),
			   "K", CanKill, false, false, KEY_K))
		{
			GameClient()->SendKill();
			SetActive(false);
		}

		// 4. 连接分身 / 断开分身 (D)
		const char *pDummyLabel = Localize("Connect Dummy");
		const char *pDummyTip = nullptr;
		bool DummyEnabled = true;
		if(!Client()->DummyAllowed())
		{
			DummyEnabled = false;
			pDummyTip = Localize("Dummy is not allowed on this server");
		}
		else if(Client()->DummyConnectingDelayed())
		{
			DummyEnabled = false;
			pDummyTip = Localize("Please wait…");
		}
		else if(Client()->DummyConnecting())
		{
			DummyEnabled = false;
			pDummyLabel = Localize("Connecting dummy");
		}
		else if(Client()->DummyConnected())
		{
			pDummyLabel = Localize("Disconnect Dummy");
		}
		if(DrawActionTile(&s_aActionTiles[3], aTileRects[3],
			   FontIcon::ICON_USERS, pDummyLabel, "D",
			   DummyEnabled, Client()->DummyConnected(), false, KEY_D, pDummyTip))
		{
			if(!Client()->DummyConnected())
			{
				Client()->DummyConnect();
			}
			else if(GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmDisconnectTime && g_Config.m_ClConfirmDisconnectTime >= 0)
			{
				PopupConfirm(Localize("Disconnect Dummy"), Localize("Are you sure that you want to disconnect your dummy?"), Localize("Yes"), Localize("No"), &CMenus::PopupConfirmDisconnectDummy);
			}
			else
			{
				Client()->DummyDisconnect(nullptr);
				SetActive(false);
			}
		}

		// 5. 保存进度 (V)
		const bool CanSave = GameClient()->m_GameInfo.m_Race && HasLocalInfo && !InSpectators;
		if(DrawActionTile(&s_aActionTiles[4], aTileRects[4],
			   FontIcon::BOOKMARK,
			   TCLocalize("Save progress"),
			   "V", CanSave, false, false, KEY_V,
			   CanSave ? "/save" : TCLocalize("Available in Race mode while in game")))
		{
			Console()->ExecuteLine("say /save", IConsole::CLIENT_ID_UNSPECIFIED);
			SetActive(false);
		}

		// 6. 录制回放 (R)
		if(DrawActionTile(&s_aActionTiles[5], aTileRects[5],
			   Recording ? FontIcon::STOP : FontIcon::CIRCLE,
			   Recording ? Localize("Stop record") : Localize("Record demo"),
			   "R", true, Recording, false, KEY_R))
		{
			if(!Recording)
				Client()->DemoRecorder_Start(GameClient()->Map()->BaseName(), true, RECORDER_MANUAL);
			else
				Client()->DemoRecorder(RECORDER_MANUAL)->Stop(IDemoRecorder::EStopMode::KEEP_FILE);
		}

		// 7. 打开局内设置 (5)
		if(DrawActionTile(&s_aActionTiles[6], aTileRects[6],
			   FontIcon::GEAR,
			   TCLocalize("In-game settings"),
			   "5", true, false, false, KEY_5))
		{
			m_GamePage = PAGE_SETTINGS;
		}

		// 8. 断开连接 (Q)
		if(DrawActionTile(&s_aActionTiles[7], aTileRects[7],
			   FontIcon::RIGHT_FROM_BRACKET,
			   Localize("Disconnect"),
			   "Q", true, false, true, KEY_Q))
		{
			TriggerDisconnectAction();
		}

		// 右卡：当前对局与队伍
		const CServerInfo &ServerInfo = Client()->ServerInfo();
		char aRoomMeta[128];
		if(ServerInfo.m_aMap[0] != '\0' && ServerInfo.m_aGameType[0] != '\0')
			str_format(aRoomMeta, sizeof(aRoomMeta), "%s · %s", ServerInfo.m_aMap, ServerInfo.m_aGameType);
		else
			str_copy(aRoomMeta, ServerInfo.m_aMap[0] != '\0' ? ServerInfo.m_aMap : ServerInfo.m_aName);
		DrawCardHeader(RightCol, TCLocalize("Current match & team"), aRoomMeta);

		const int LocalDDTeam = (LocalId >= 0 && LocalId < MAX_CLIENTS) ? GameClient()->m_Teams.Team(LocalId) : 0;
		int TeamMemberIds[MAX_CLIENTS];
		int TeamCount = 0;
		if(LocalId >= 0 && LocalId < MAX_CLIENTS && !InSpectators)
			TeamMemberIds[TeamCount++] = LocalId;
		for(int ClientId = 0; ClientId < MAX_CLIENTS; ++ClientId)
		{
			if(ClientId == LocalId)
				continue;
			const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apPlayerInfos[ClientId];
			if(!pInfo || pInfo->m_Team == TEAM_SPECTATORS)
				continue;
			const bool SameGroup = GameClient()->IsTeamPlay() ?
				(pInfo->m_Team == LocalTeam) :
				(GameClient()->m_Teams.Team(ClientId) == LocalDDTeam);
			if(SameGroup && !InSpectators)
				TeamMemberIds[TeamCount++] = ClientId;
		}

		// 3 个统计格：本局用时 / 当前进度 / 本队人数
		CUIRect StatBand;
		RightCol.HSplitTop(StatSectionH, &StatBand, &RightCol);
		Graphics()->DrawRect(StatBand.x, StatBand.y + StatBand.h - TClientLiquidGlass::OnePhysicalPixel(Graphics()),
			StatBand.w, TClientLiquidGlass::OnePhysicalPixel(Graphics()),
			ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_NONE, 0.0f);
		StatBand.VMargin(Px(12.0f), &StatBand);
		StatBand.HMargin(Px(10.0f), &StatBand);

		char aTimeStr[32] = "--";
		const int RaceTimeSec = GameClient()->CurrentRaceTime();
		if(RaceTimeSec > 0)
			str_time((int64_t)RaceTimeSec * 100, ETimeFormat::HOURS_CENTISECS, aTimeStr, sizeof(aTimeStr));

		char aProgressStr[32] = "--";
		const TClientMapProgress::SEstimate ProgressEst = GameClient()->m_TClient.MapProgressEstimate(g_Config.m_ClDummy);
		if(ProgressEst.m_Valid)
			str_format(aProgressStr, sizeof(aProgressStr), "%.1f%%", std::clamp(ProgressEst.m_Progress * 100.0f, 0.0f, 100.0f));

		char aTeamSizeStr[32];
		if(InSpectators && !Paused && !Spec)
			str_copy(aTeamSizeStr, "--");
		else
			str_format(aTeamSizeStr, sizeof(aTeamSizeStr), "%d", std::max(1, TeamCount));

		const char *apStatKeys[3] = {TCLocalize("Match time"), TCLocalize("Map progress"), TCLocalize("Team size")};
		const char *apStatVals[3] = {aTimeStr, aProgressStr, aTeamSizeStr};
		const float StatGap = Px(8.0f);
		const float StatBoxW = (StatBand.w - StatGap * 2.0f) / 3.0f;
		for(int i = 0; i < 3; ++i)
		{
			CUIRect Box;
			if(i < 2)
			{
				StatBand.VSplitLeft(StatBoxW, &Box, &StatBand);
				StatBand.VSplitLeft(StatGap, nullptr, &StatBand);
			}
			else
			{
				Box = StatBand;
			}
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), Box,
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.05f),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f),
				IGraphics::CORNER_ALL, Px(10.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			Box.VMargin(Px(9.0f), &Box);
			Box.HMargin(Px(6.0f), &Box);
			CUIRect TopK, BotV;
			Box.HSplitTop(Px(14.0f), &TopK, &BotV);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.62f));
			Ui()->DoLabel(&TopK, apStatKeys[i], Px(10.0f), TEXTALIGN_ML);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&BotV, apStatVals[i], Px(13.0f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		// 队伍行：队伍 N · M 人 + 同队玩家 chips
		CUIRect RosterRow;
		RightCol.HSplitTop(RosterSectionH, &RosterRow, &RightCol);
		Graphics()->DrawRect(RosterRow.x, RosterRow.y + RosterRow.h - TClientLiquidGlass::OnePhysicalPixel(Graphics()),
			RosterRow.w, TClientLiquidGlass::OnePhysicalPixel(Graphics()),
			ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_NONE, 0.0f);
		RosterRow.VMargin(Px(14.0f), &RosterRow);
		RosterRow.HMargin(Px(8.0f), &RosterRow);

		CUIRect RosterMeta, ChipsArea;
		RosterRow.VSplitLeft(RosterRow.w * 0.44f, &RosterMeta, &ChipsArea);
		ChipsArea.VSplitLeft(Px(8.0f), nullptr, &ChipsArea);

		char aTeamTitle[64];
		const char *pTeamDesc = nullptr;
		if(InSpectators && !Paused && !Spec)
		{
			str_copy(aTeamTitle, Localize("Spectators"));
			pTeamDesc = TCLocalize("Spectating match");
		}
		else if(GameClient()->IsTeamPlay())
		{
			str_format(aTeamTitle, sizeof(aTeamTitle), "%s · %d %s",
				LocalTeam == TEAM_RED ? Localize("Red team") : Localize("Blue team"),
				std::max(1, TeamCount), TCLocalize("players"));
			pTeamDesc = TCLocalize("Team match");
		}
		else
		{
			str_format(aTeamTitle, sizeof(aTeamTitle), "%s %d · %d %s",
				TCLocalize("Team"), LocalDDTeam, std::max(1, TeamCount), TCLocalize("players"));
			pTeamDesc = LocalDDTeam == 0 ? TCLocalize("Open lobby · Team 0") : TCLocalize("Active sub-team");
		}

		CUIRect TitleLine, DescLine;
		RosterMeta.HSplitTop(Px(20.0f), &TitleLine, &DescLine);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		Ui()->DoLabel(&TitleLine, aTeamTitle, Px(12.0f), TEXTALIGN_ML);
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.58f));
		SLabelProperties DescProps;
		DescProps.m_MaxWidth = DescLine.w;
		DescProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&DescLine, pTeamDesc, Px(10.5f), TEXTALIGN_ML, DescProps);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		if(TeamCount > 0)
		{
			const float ChipH = Px(22.0f);
			float CurX = ChipsArea.x + ChipsArea.w;
			const float CenterY = ChipsArea.y + ChipsArea.h * 0.5f;
			const int MaxShown = std::min(TeamCount, 3);
			if(TeamCount > MaxShown)
			{
				char aMore[16];
				str_format(aMore, sizeof(aMore), "+%d", TeamCount - MaxShown);
				const float MoreW = TextRender()->TextWidth(Px(10.0f), aMore) + Px(12.0f);
				if(CurX - MoreW >= ChipsArea.x)
				{
					CurX -= MoreW;
					CUIRect MoreChip = {CurX, CenterY - ChipH * 0.5f, MoreW, ChipH};
					TClientLiquidGlass::DrawOutlinedPill(Graphics(), MoreChip,
						ColorRGBA(0.502f, 0.525f, 0.588f, 0.18f),
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f),
						IGraphics::CORNER_ALL, ChipH * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
					TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.78f));
					Ui()->DoLabel(&MoreChip, aMore, Px(10.0f), TEXTALIGN_MC);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
					CurX -= Px(5.0f);
				}
			}
			for(int idx = MaxShown - 1; idx >= 0; --idx)
			{
				const int MemberId = TeamMemberIds[idx];
				const bool IsSelf = MemberId == LocalId;
				const char *pMemberName = GameClient()->StreamerName(MemberId);
				const float MaxNameW = Px(68.0f);
				const float NameW = std::min(MaxNameW, TextRender()->TextWidth(Px(10.5f), pMemberName));
				const float ChipW = Px(22.0f) + NameW + Px(9.0f);
				if(CurX - ChipW < ChipsArea.x && idx < MaxShown - 1)
					continue;
				const float ActualW = std::min(ChipW, CurX - ChipsArea.x);
				if(ActualW < Px(32.0f))
					break;
				CurX -= ActualW;
				CUIRect Chip = {CurX, CenterY - ChipH * 0.5f, ActualW, ChipH};
				CurX -= Px(5.0f);

				const ColorRGBA Acc = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, Chip.x, Chip.y);
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), Chip,
					IsSelf ? Acc.WithAlpha(0.22f) : ColorRGBA(0.502f, 0.525f, 0.588f, 0.16f),
					IsSelf ? Acc.WithAlpha(0.50f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f),
					IGraphics::CORNER_ALL, ChipH * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));

				CTeeRenderInfo TeeInfo = GameClient()->m_aClients[MemberId].m_RenderInfo;
				TeeInfo.m_Size = Px(14.5f);
				vec2 OffsetToMid;
				CRenderTools::GetRenderTeeOffsetToRenderedTee(CAnimState::GetIdle(), &TeeInfo, OffsetToMid);
				RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f),
					vec2(Chip.x + Px(11.0f), Chip.y + Chip.h * 0.5f + OffsetToMid.y));

				CUIRect NameRect = Chip;
				NameRect.VSplitLeft(Px(20.0f), nullptr, &NameRect);
				NameRect.VSplitRight(Px(6.0f), &NameRect, nullptr);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.95f));
				SLabelProperties NameProps;
				NameProps.m_MaxWidth = NameRect.w;
				NameProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&NameRect, pMemberName, Px(10.5f), TEXTALIGN_ML, NameProps);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}

		// 底部 2x2 房间快捷操作
		CUIRect QuickArea = RightCol;
		QuickArea.VMargin(Px(12.0f), &QuickArea);
		QuickArea.HSplitTop(Px(10.0f), nullptr, &QuickArea);
		CUIRect MiniRow0, MiniRow1, aMiniRects[4];
		QuickArea.HSplitTop(Px(36.0f), &MiniRow0, &QuickArea);
		QuickArea.HSplitTop(Px(8.0f), nullptr, &QuickArea);
		QuickArea.HSplitTop(Px(36.0f), &MiniRow1, nullptr);
		MiniRow0.VSplitMid(&aMiniRects[0], &aMiniRects[1], Px(8.0f));
		MiniRow1.VSplitMid(&aMiniRects[2], &aMiniRects[3], Px(8.0f));

		static CButtonContainer s_aMiniBtns[4];

		const auto DrawMiniBtn = [&](const CButtonContainer *pId, const CUIRect &Rect, const char *pLabel, const char *pState, bool Enabled, unsigned Flags = BUTTONFLAG_LEFT, const char *pTip = nullptr, float TipWidth = -1.0f) -> int {
			const bool Hot = Enabled && (Ui()->HotItem() == pId || Ui()->CheckActiveItem(pId));
			const CUIRect DrawR = Enabled ? TClientLiquidGlass::ScaleRectCenter(Rect, TClientLiquidGlass::SamplePressScale(pId, Ui()->CheckActiveItem(pId), Hot)) : Rect;
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), DrawR,
				!Enabled ? ColorRGBA(0.502f, 0.525f, 0.588f, 0.06f) : (Hot ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f) : ColorRGBA(0.502f, 0.525f, 0.588f, 0.14f)),
				ColorRGBA(1.0f, 1.0f, 1.0f, !Enabled ? 0.06f : (Hot ? 0.24f : 0.10f)),
				IGraphics::CORNER_ALL, Px(10.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			CUIRect InnerR = DrawR;
			InnerR.VMargin(Px(11.0f), &InnerR);
			const float StateW = pState ? (TextRender()->TextWidth(Px(10.0f), pState) + Px(4.0f)) : 0.0f;
			CUIRect LeftL = InnerR, RightS = InnerR;
			if(StateW > 0.0f)
			{
				InnerR.VSplitRight(StateW, &LeftL, &RightS);
				LeftL.VSplitRight(Px(6.0f), &LeftL, nullptr);
			}
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, Enabled ? 0.94f : 0.36f));
			SLabelProperties LProps;
			LProps.m_MaxWidth = LeftL.w;
			LProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&LeftL, pLabel, Px(11.5f), TEXTALIGN_ML, LProps);
			if(StateW > 0.0f)
			{
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, Enabled ? 0.62f : 0.30f));
				Ui()->DoLabel(&RightS, pState, Px(10.0f), TEXTALIGN_MR);
			}
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(pTip && pTip[0] != '\0')
				GameClient()->m_Tooltips.DoToolTip(pId, &Rect, pTip, TipWidth);
			return Enabled ? Ui()->DoButtonLogic(pId, 0, &Rect, Flags) : 0;
		};

		// Use only the currently controlled character's real server snapshot, not
		// the practice/prediction core or a locally toggled UI value.
		using namespace TClientIngameActions;
		const int ControlledId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		const bool ValidControlledId = ControlledId >= 0 && ControlledId < MAX_CLIENTS;
		const CNetObj_PlayerInfo *pControlledInfo = ValidControlledId ? GameClient()->m_Snap.m_apPlayerInfos[ControlledId] : nullptr;
		const bool HasLocalCharacter = Client()->State() == IClient::STATE_ONLINE && pControlledInfo &&
			GameClient()->m_Snap.m_aCharacters[ControlledId].m_Active;
		const bool Spectating = GameClient()->m_Snap.m_SpecInfo.m_Active || !pControlledInfo ||
			pControlledInfo->m_Team == TEAM_SPECTATORS || (ValidControlledId && (GameClient()->m_aClients[ControlledId].m_Paused || GameClient()->m_aClients[ControlledId].m_Spec));
		const bool HasExtendedInfo = HasLocalCharacter && GameClient()->m_Snap.m_aCharacters[ControlledId].m_HasExtendedDisplayInfo;
		const int CharacterFlags = HasExtendedInfo ? GameClient()->m_Snap.m_aCharacters[ControlledId].m_ExtendedData.m_Flags : 0;
		const int ControlledTeam = ValidControlledId ? GameClient()->m_Teams.Team(ControlledId) : 0;
		const auto Team0 = GetTeamActionState(ETeamAction::TEAM0_MODE, GameClient()->m_GameInfo.m_DDRaceTeam, Spectating, HasLocalCharacter, HasExtendedInfo, ControlledTeam, CharacterFlags);
		const auto Lock = GetTeamActionState(ETeamAction::LOCK, GameClient()->m_GameInfo.m_DDRaceTeam, Spectating, HasLocalCharacter, HasExtendedInfo, ControlledTeam, CharacterFlags);
		const char *pDisabledTeamTip = TCLocalize("Join a nonzero DDRace team with an active local character to change team options; unavailable while spectating.");
		const char *pTeam0Tip = !Team0.m_Enabled ? pDisabledTeamTip : (Team0.m_State == ETeamActionState::UNKNOWN ?
			TCLocalize("Team0 state is unknown. Click to request enabling it; wait for server confirmation.") :
			TCLocalize("Change Team0 mode for your current team. State updates after server confirmation."));
		const char *pLockTip = !Lock.m_Enabled ? pDisabledTeamTip : (Lock.m_State == ETeamActionState::UNKNOWN ?
			TCLocalize("Team lock state is unknown. Click to request locking it; wait for server confirmation.") :
			TCLocalize("Lock or unlock your current team. State updates after server confirmation."));
		if(DrawMiniBtn(&s_aMiniBtns[0], aMiniRects[0], Team0.m_State == ETeamActionState::ON ? TCLocalize("Disable Team0") : TCLocalize("Enable Team0"),
			Team0.m_State == ETeamActionState::UNKNOWN ? TCLocalize("Unknown") : (Team0.m_State == ETeamActionState::ON ? TCLocalize("On") : TCLocalize("Off")),
			Team0.m_Enabled, BUTTONFLAG_LEFT, pTeam0Tip))
		{
			Console()->ExecuteLine(Team0.m_pCommand, IConsole::CLIENT_ID_UNSPECIFIED);
		}
		if(DrawMiniBtn(&s_aMiniBtns[1], aMiniRects[1], Lock.m_State == ETeamActionState::ON ? TCLocalize("Unlock team") : TCLocalize("Lock team"),
			Lock.m_State == ETeamActionState::UNKNOWN ? TCLocalize("Unknown") : (Lock.m_State == ETeamActionState::ON ? TCLocalize("Locked") : TCLocalize("Unlocked")),
			Lock.m_Enabled, BUTTONFLAG_LEFT, pLockTip))
		{
			Console()->ExecuteLine(Lock.m_pCommand, IConsole::CLIENT_ID_UNSPECIFIED);
		}

			static bool s_EditingPreferredTeam = false;
			static CLineInputBuffered<8> s_PreferredTeamInput;
			const bool CanSwitchDdTeam = HasLocalInfo && (GameClient()->IsTeamPlay() || GameClient()->m_GameInfo.m_Race);
			if(s_EditingPreferredTeam && !GameClient()->IsTeamPlay() && CanSwitchDdTeam)
			{
				const CUIRect &EditRect = aMiniRects[2];
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), EditRect,
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f),
					TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.85f),
					IGraphics::CORNER_ALL, Px(10.0f), 1.2f);

				CUIRect InnerEdit = EditRect;
				InnerEdit.VMargin(Px(8.0f), &InnerEdit);
				InnerEdit.HMargin(Px(4.5f), &InnerEdit);
				CUIRect HashLbl, OkBtn, BoxRect;
				InnerEdit.VSplitLeft(Px(16.0f), &HashLbl, &BoxRect);
				BoxRect.VSplitRight(Px(38.0f), &BoxRect, &OkBtn);
				BoxRect.VSplitRight(Px(5.0f), &BoxRect, nullptr);

				TextRender()->TextColor(TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass));
				Ui()->DoLabel(&HashLbl, "#", Px(12.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				s_PreferredTeamInput.SetEmptyText("1-63");
				Ui()->DoEditBox(&s_PreferredTeamInput, &BoxRect, Px(12.0f));

					static CButtonContainer s_ConfirmPreferredTeamBtn;
					TClientLiquidGlass::DrawAccent(Graphics(), OkBtn, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, OkBtn.h * 0.5f);
					TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.98f));
					Ui()->DoLabel(&OkBtn, TCLocalize("Save"), Px(10.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				const bool ClickedOk = Ui()->DoButtonLogic(&s_ConfirmPreferredTeamBtn, 0, &OkBtn, BUTTONFLAG_LEFT) != 0;
				const bool ClickedOutside = Input()->KeyPress(KEY_MOUSE_1) && !Ui()->MouseInside(&EditRect);
				if(ClickedOk || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || ClickedOutside)
				{
					const char *pTxt = s_PreferredTeamInput.GetString();
					if(pTxt[0] != '\0')
					{
						const int NewTeam = std::clamp(str_toint(pTxt), 0, TEAM_SUPER - 1);
						g_Config.m_TcPreferredTeam = NewTeam;
						if(ClickedOk || !ClickedOutside)
						{
							char aCmd[64];
							str_format(aCmd, sizeof(aCmd), "say \"/team %d\"", NewTeam);
							Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
						}
					}
					s_PreferredTeamInput.Deactivate();
					s_EditingPreferredTeam = false;
				}
				else if(Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
				{
					s_PreferredTeamInput.Deactivate();
					s_EditingPreferredTeam = false;
				}
			}
			else
			{
				s_EditingPreferredTeam = false;
				const int SavedTeam = std::clamp(g_Config.m_TcPreferredTeam, 0, TEAM_SUPER - 1);
				if(CanSwitchDdTeam && !GameClient()->IsTeamPlay() && Ui()->MouseInside(&aMiniRects[2]))
				{
					if(Input()->KeyPress(KEY_MOUSE_WHEEL_UP))
						g_Config.m_TcPreferredTeam = std::clamp(SavedTeam + 1, 0, TEAM_SUPER - 1);
					else if(Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN))
						g_Config.m_TcPreferredTeam = std::clamp(SavedTeam - 1, 0, TEAM_SUPER - 1);
				}

				char aTeamBadge[32];
				if(GameClient()->IsTeamPlay())
					str_copy(aTeamBadge, LocalTeam == TEAM_RED ? Localize("Blue team") : Localize("Red team"));
				else if(SavedTeam > 0)
				{
					if(LocalDDTeam == SavedTeam)
						str_format(aTeamBadge, sizeof(aTeamBadge), "#%d → #0", SavedTeam);
					else
						str_format(aTeamBadge, sizeof(aTeamBadge), "→ #%d", SavedTeam);
				}
				else
					str_format(aTeamBadge, sizeof(aTeamBadge), "#%d", LocalDDTeam);

				const int SwitchClick = DrawMiniBtn(&s_aMiniBtns[2], aMiniRects[2], TCLocalize("Switch team"), aTeamBadge,
					CanSwitchDdTeam,
					BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT,
					GameClient()->IsTeamPlay() ? nullptr : TCLocalize("Left click: switch to saved team / Team 0 · Right click or wheel: set & remember team number"));
				if(SwitchClick == 1)
				{
					if(GameClient()->IsTeamPlay())
					{
						GameClient()->SendSwitchTeam(LocalTeam == TEAM_RED ? TEAM_BLUE : TEAM_RED);
						SetActive(false);
					}
					else if(SavedTeam > 0)
					{
						const int DestTeam = (LocalDDTeam == SavedTeam) ? 0 : SavedTeam;
						char aCmd[64];
						str_format(aCmd, sizeof(aCmd), "say \"/team %d\"", DestTeam);
						Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
					}
					else if(LocalDDTeam > 0)
					{
						Console()->ExecuteLine("say \"/team 0\"", IConsole::CLIENT_ID_UNSPECIFIED);
					}
					else
					{
						int TargetTeam = 1;
						for(int t = 1; t < TEAM_SUPER; ++t)
						{
							bool Occupied = false;
							for(int cid = 0; cid < MAX_CLIENTS; ++cid)
							{
								if(GameClient()->m_Snap.m_apPlayerInfos[cid] &&
									GameClient()->m_Snap.m_apPlayerInfos[cid]->m_Team != TEAM_SPECTATORS &&
									GameClient()->m_Teams.Team(cid) == t)
								{
									Occupied = true;
									break;
								}
							}
							if(!Occupied)
							{
								TargetTeam = t;
								break;
							}
						}
						char aCmd[64];
						str_format(aCmd, sizeof(aCmd), "say \"/team %d\"", TargetTeam);
						Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
					}
				}
				else if(SwitchClick == 2 && !GameClient()->IsTeamPlay())
				{
					char aInitTeam[16];
					str_format(aInitTeam, sizeof(aInitTeam), "%d", SavedTeam > 0 ? SavedTeam : (LocalDDTeam > 0 ? LocalDDTeam : 1));
					s_PreferredTeamInput.Set(aInitTeam);
					s_EditingPreferredTeam = true;
					Ui()->SetActiveItem(&s_PreferredTeamInput);
					s_PreferredTeamInput.SelectAll();
				}
			}

		if(DrawMiniBtn(&s_aMiniBtns[3], aMiniRects[3], pPracticeAction, pPracticeState, CanTogglePractice, BUTTONFLAG_LEFT, pPracticeTip, Px(300.0f)))
		{
			GameClient()->m_FastPractice.Toggle();
		}
		return;
	}

	CUIRect Button, ButtonBars, ButtonBar, ButtonBar2;
	bool ShowDDRaceButtons = MainView.w > 855.0f;
	MainView.HSplitTop(45.0f + (g_Config.m_ClTouchControls ? 35.0f : 0.0f), &ButtonBars, &MainView);
	if(IngameGlass)
		TClientLiquidGlass::DrawIngameSurface(Graphics(), ButtonBars, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(18.0f));
	else
		ButtonBars.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
	ButtonBars.Margin(10.0f, &ButtonBars);
	ButtonBars.HSplitTop(25.0f, &ButtonBar, &ButtonBars);
	if(g_Config.m_ClTouchControls)
	{
		ButtonBars.HSplitTop(10.0f, nullptr, &ButtonBars);
		ButtonBars.HSplitTop(25.0f, &ButtonBar2, &ButtonBars);
	}

	// A separate row avoids squeezing the legacy spectate, pause and demo actions.
	CUIRect PracticeRow, PracticeButton;
	MainView.HSplitTop(TClientLiquidGlass::Px(5.0f), nullptr, &MainView);
	MainView.HSplitTop(TClientLiquidGlass::Px(25.0f), &PracticeRow, &MainView);
	PracticeRow.VSplitLeft(TClientLiquidGlass::Px(180.0f), &PracticeButton, nullptr);
	static CButtonContainer s_FastPracticeButton;
	char aPracticeLabel[128];
	str_format(aPracticeLabel, sizeof(aPracticeLabel), "%s · %s", pPracticeAction, pPracticeState);
	if(DoButton_Menu(&s_FastPracticeButton, aPracticeLabel, CanTogglePractice ? 0 : 1, &PracticeButton) && CanTogglePractice)
		GameClient()->m_FastPractice.Toggle();
	GameClient()->m_Tooltips.DoToolTip(&s_FastPracticeButton, &PracticeButton, pPracticeTip, TClientLiquidGlass::Px(300.0f));

	ButtonBar.VSplitRight(120.0f, &ButtonBar, &Button);
	static CButtonContainer s_DisconnectButton;
	if(DoButton_Menu(&s_DisconnectButton, Localize("Disconnect"), 0, &Button))
	{
		TriggerDisconnectAction();
	}

	ButtonBar.VSplitRight(5.0f, &ButtonBar, nullptr);
	ButtonBar.VSplitRight(170.0f, &ButtonBar, &Button);

	static CButtonContainer s_DummyButton;
	if(!Client()->DummyAllowed())
	{
		DoButton_Menu(&s_DummyButton, Localize("Connect Dummy"), 1, &Button);
		GameClient()->m_Tooltips.DoToolTip(&s_DummyButton, &Button, Localize("Dummy is not allowed on this server"));
	}
	else if(Client()->DummyConnectingDelayed())
	{
		DoButton_Menu(&s_DummyButton, Localize("Connect Dummy"), 1, &Button);
		GameClient()->m_Tooltips.DoToolTip(&s_DummyButton, &Button, Localize("Please wait…"));
	}
	else if(Client()->DummyConnecting())
	{
		DoButton_Menu(&s_DummyButton, Localize("Connecting dummy"), 1, &Button);
	}
	else if(DoButton_Menu(&s_DummyButton, Client()->DummyConnected() ? Localize("Disconnect Dummy") : Localize("Connect Dummy"), 0, &Button))
	{
		if(!Client()->DummyConnected())
		{
			Client()->DummyConnect();
		}
		else
		{
			if(GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmDisconnectTime && g_Config.m_ClConfirmDisconnectTime >= 0)
			{
				PopupConfirm(Localize("Disconnect Dummy"), Localize("Are you sure that you want to disconnect your dummy?"), Localize("Yes"), Localize("No"), &CMenus::PopupConfirmDisconnectDummy);
			}
			else
			{
				Client()->DummyDisconnect(nullptr);
				SetActive(false);
			}
		}
	}

	ButtonBar.VSplitRight(5.0f, &ButtonBar, nullptr);
	ButtonBar.VSplitRight(140.0f, &ButtonBar, &Button);
	static CButtonContainer s_DemoButton;
	const bool Recording = DemoRecorder(RECORDER_MANUAL)->IsRecording();
	if(DoButton_Menu(&s_DemoButton, Recording ? Localize("Stop record") : Localize("Record demo"), 0, &Button))
	{
		if(!Recording)
			Client()->DemoRecorder_Start(GameClient()->Map()->BaseName(), true, RECORDER_MANUAL);
		else
			Client()->DemoRecorder(RECORDER_MANUAL)->Stop(IDemoRecorder::EStopMode::KEEP_FILE);
	}

	bool Paused = false;
	bool Spec = false;
	if(GameClient()->m_Snap.m_LocalClientId >= 0)
	{
		Paused = GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_Paused;
		Spec = GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_Spec;
	}
	if(GameClient()->m_FastPractice.IsLocalSpectating())
	{
		Spec = true;
	}

	if(GameClient()->m_Snap.m_pLocalInfo && GameClient()->m_Snap.m_pGameInfoObj && !Paused && !Spec)
	{
		if(GameClient()->m_Snap.m_pLocalInfo->m_Team != TEAM_SPECTATORS)
		{
			ButtonBar.VSplitLeft(120.0f, &Button, &ButtonBar);
			ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);
			static CButtonContainer s_SpectateButton;
			if(!Client()->DummyConnecting() && DoButton_Menu(&s_SpectateButton, Localize("Spectate"), 0, &Button))
			{
				if(g_Config.m_ClDummy == 0 || Client()->DummyConnected())
				{
					GameClient()->SendSwitchTeam(TEAM_SPECTATORS);
					SetActive(false);
				}
			}
		}

		if(GameClient()->IsTeamPlay())
		{
			if(GameClient()->m_Snap.m_pLocalInfo->m_Team != TEAM_RED)
			{
				ButtonBar.VSplitLeft(100.0f, &Button, &ButtonBar);
				ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);
				static CButtonContainer s_JoinRedButton;
				if(!Client()->DummyConnecting() && DoButton_Menu(&s_JoinRedButton, Localize("Join red"), 0, &Button))
				{
					GameClient()->SendSwitchTeam(TEAM_RED);
					SetActive(false);
				}
			}

			if(GameClient()->m_Snap.m_pLocalInfo->m_Team != TEAM_BLUE)
			{
				ButtonBar.VSplitLeft(100.0f, &Button, &ButtonBar);
				ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);
				static CButtonContainer s_JoinBlueButton;
				if(!Client()->DummyConnecting() && DoButton_Menu(&s_JoinBlueButton, Localize("Join blue"), 0, &Button))
				{
					GameClient()->SendSwitchTeam(TEAM_BLUE);
					SetActive(false);
				}
			}
		}
		else
		{
			if(GameClient()->m_Snap.m_pLocalInfo->m_Team != TEAM_GAME)
			{
				ButtonBar.VSplitLeft(120.0f, &Button, &ButtonBar);
				ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);
				static CButtonContainer s_JoinGameButton;
				if(!Client()->DummyConnecting() && DoButton_Menu(&s_JoinGameButton, Localize("Join game"), 0, &Button))
				{
					GameClient()->SendSwitchTeam(TEAM_GAME);
					SetActive(false);
				}
			}
		}

		if(GameClient()->m_Snap.m_pLocalInfo->m_Team != TEAM_SPECTATORS && (ShowDDRaceButtons || !GameClient()->IsTeamPlay()))
		{
			ButtonBar.VSplitLeft(65.0f, &Button, &ButtonBar);
			ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);

			static CButtonContainer s_KillButton;
			if(DoButton_Menu(&s_KillButton, Localize("Kill"), 0, &Button))
			{
				GameClient()->SendKill();
				SetActive(false);
			}
		}
	}

	if((GameClient()->m_FastPractice.Enabled() || GameClient()->m_ReceivedDDNetPlayer) && GameClient()->m_Snap.m_pLocalInfo && (ShowDDRaceButtons || !GameClient()->IsTeamPlay()))
	{
		if(GameClient()->m_Snap.m_pLocalInfo->m_Team != TEAM_SPECTATORS || Paused || Spec)
		{
			ButtonBar.VSplitLeft((!Paused && !Spec) ? 65.0f : 120.0f, &Button, &ButtonBar);
			ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);

			static CButtonContainer s_PauseButton;
			if(DoButton_Menu(&s_PauseButton, (!Paused && !Spec) ? Localize("Pause") : Localize("Join game"), 0, &Button))
			{
				Console()->ExecuteLine("say /pause", IConsole::CLIENT_ID_UNSPECIFIED);
				SetActive(false);
			}
		}
	}

	if(GameClient()->m_Snap.m_pLocalInfo && (GameClient()->m_Snap.m_pLocalInfo->m_Team == TEAM_SPECTATORS || Paused || Spec))
	{
		ButtonBar.VSplitLeft(32.0f, &Button, &ButtonBar);
		ButtonBar.VSplitLeft(5.0f, nullptr, &ButtonBar);

		static CButtonContainer s_AutoCameraButton;

		bool Active = GameClient()->m_Camera.m_AutoSpecCamera && GameClient()->m_Camera.SpectatingPlayer() && GameClient()->m_Camera.CanUseAutoSpecCamera();
		bool Enabled = g_Config.m_ClSpecAutoSync;
		if(Ui()->DoButton_FontIcon(&s_AutoCameraButton, FontIcon::CAMERA, !Active, &Button, BUTTONFLAG_LEFT, IGraphics::CORNER_ALL, Enabled))
		{
			GameClient()->m_Camera.ToggleAutoSpecCamera();
		}
		GameClient()->m_Camera.UpdateAutoSpecCameraTooltip();
		GameClient()->m_Tooltips.DoToolTip(&s_AutoCameraButton, &Button, GameClient()->m_Camera.AutoSpecCameraTooltip());
	}

	if(g_Config.m_ClTouchControls)
	{
		ButtonBar2.VSplitLeft(200.0f, &Button, &ButtonBar2);
		static char s_TouchControlsEditCheckbox;
		if(DoButton_CheckBox(&s_TouchControlsEditCheckbox, Localize("Edit touch controls"), GameClient()->m_TouchControls.IsEditingActive(), &Button))
		{
			if(GameClient()->m_TouchControls.IsEditingActive() && m_MenusIngameTouchControls.UnsavedChanges())
			{
				m_MenusIngameTouchControls.m_pOldSelectedButton = GameClient()->m_TouchControls.SelectedButton();
				m_MenusIngameTouchControls.m_pNewSelectedButton = nullptr;
				PopupConfirm(Localize("Unsaved changes"), Localize("Save all changes before turning off the editor?"), Localize("Save"), Localize("Cancel"), &CMenus::PopupConfirmTurnOffEditor);
			}
			else
			{
				GameClient()->m_TouchControls.SetEditingActive(!GameClient()->m_TouchControls.IsEditingActive());
				if(GameClient()->m_TouchControls.IsEditingActive())
				{
					GameClient()->m_TouchControls.ResetVirtualVisibilities();
					m_MenusIngameTouchControls.m_EditElement = CMenusIngameTouchControls::EElementType::LAYOUT;
				}
				else
				{
					m_MenusIngameTouchControls.ResetButtonPointers();
				}
			}
		}

		ButtonBar2.VSplitRight(80.0f, &ButtonBar2, &Button);
		static CButtonContainer s_CloseButton;
		if(DoButton_Menu(&s_CloseButton, Localize("Close"), 0, &Button))
		{
			SetActive(false);
		}

		ButtonBar2.VSplitRight(5.0f, &ButtonBar2, nullptr);
		ButtonBar2.VSplitRight(160.0f, &ButtonBar2, &Button);
		static CButtonContainer s_RemoveConsoleButton;
		if(DoButton_Menu(&s_RemoveConsoleButton, Localize("Remote console"), 0, &Button))
		{
			Console()->ExecuteLine("toggle_remote_console", IConsole::CLIENT_ID_UNSPECIFIED);
		}

		ButtonBar2.VSplitRight(5.0f, &ButtonBar2, nullptr);
		ButtonBar2.VSplitRight(120.0f, &ButtonBar2, &Button);
		static CButtonContainer s_LocalConsoleButton;
		if(DoButton_Menu(&s_LocalConsoleButton, Localize("Console"), 0, &Button))
		{
			Console()->ExecuteLine("toggle_local_console", IConsole::CLIENT_ID_UNSPECIFIED);
		}
		// Only when these are all false, the preview page is rendered. Once the page is not rendered, update is needed upon next rendering.
		if(!GameClient()->m_TouchControls.IsEditingActive() || m_MenusIngameTouchControls.m_CurrentMenu != CMenusIngameTouchControls::EMenuType::MENU_BUTTONS || GameClient()->m_TouchControls.IsButtonEditing())
			m_MenusIngameTouchControls.m_NeedUpdatePreview = true;
		// Quit preview all buttons automatically.
		if(!GameClient()->m_TouchControls.IsEditingActive() || m_MenusIngameTouchControls.m_CurrentMenu != CMenusIngameTouchControls::EMenuType::MENU_PREVIEW)
			GameClient()->m_TouchControls.SetPreviewAllButtons(false);
		if(GameClient()->m_TouchControls.IsEditingActive())
		{
			// Resolve issues if needed before rendering, so the elements could have a correct value on this frame.
			// Issues need to be resolved before popup. So CheckCachedSettings could not be bad.
			m_MenusIngameTouchControls.ResolveIssues();
			// Do Popups if needed.
			CTouchControls::CPopupParam PopupParam = GameClient()->m_TouchControls.RequiredPopup();
			if(PopupParam.m_PopupType != CTouchControls::EPopupType::NUM_POPUPS)
			{
				m_MenusIngameTouchControls.DoPopupType(PopupParam);
				return;
			}
			if(m_MenusIngameTouchControls.m_FirstEnter)
			{
				m_MenusIngameTouchControls.m_aCachedVisibilities[(int)CTouchControls::EButtonVisibility::DEMO_PLAYER] = CMenusIngameTouchControls::EVisibilityType::EXCLUDE;
				m_MenusIngameTouchControls.m_ColorActive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorActive()).Pack(true);
				m_MenusIngameTouchControls.m_ColorInactive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorInactive()).Pack(true);
				m_MenusIngameTouchControls.m_FirstEnter = false;
			}
			// Their width is all 505.0f, height is adjustable, you can directly change its h value, so no need for changing where tab is.
			CUIRect SelectingTab;
			MainView.HSplitTop(40.0f, nullptr, &MainView);
			MainView.VMargin((MainView.w - CMenusIngameTouchControls::BUTTON_EDITOR_WIDTH) / 2.0f, &MainView);
			MainView.HSplitTop(25.0f, &SelectingTab, &MainView);

			m_MenusIngameTouchControls.RenderSelectingTab(SelectingTab);
			switch(m_MenusIngameTouchControls.m_CurrentMenu)
			{
			case CMenusIngameTouchControls::EMenuType::MENU_FILE: m_MenusIngameTouchControls.RenderTouchControlsEditor(MainView); break;
			case CMenusIngameTouchControls::EMenuType::MENU_BUTTONS: m_MenusIngameTouchControls.RenderTouchButtonEditor(MainView); break;
			case CMenusIngameTouchControls::EMenuType::MENU_SETTINGS: m_MenusIngameTouchControls.RenderConfigSettings(MainView); break;
			case CMenusIngameTouchControls::EMenuType::MENU_PREVIEW: m_MenusIngameTouchControls.RenderPreviewSettings(MainView); break;
			default: dbg_assert_failed("Unknown selected tab value = %d.", (int)m_MenusIngameTouchControls.m_CurrentMenu);
			}
		}
	}
}

void CMenus::PopupConfirmDisconnect()
{
	Client()->Disconnect();
}

void CMenus::PopupConfirmDisconnectDummy()
{
	Client()->DummyDisconnect(nullptr);
	SetActive(false);
}

void CMenus::PopupConfirmDiscardTouchControlsChanges()
{
	if(GameClient()->m_TouchControls.LoadConfigurationFromFile(IStorage::TYPE_ALL))
	{
		m_MenusIngameTouchControls.m_ColorActive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorActive()).Pack(true);
		m_MenusIngameTouchControls.m_ColorInactive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorInactive()).Pack(true);
		GameClient()->m_TouchControls.SetEditingChanges(false);
	}
	else
	{
		SWarning Warning(Localize("Error loading touch controls"), Localize("Could not load touch controls from file. See local console for details."));
		Warning.m_AutoHide = false;
		Client()->AddWarning(Warning);
	}
}

void CMenus::PopupConfirmResetTouchControls()
{
	bool Success = false;
	for(int StorageType = IStorage::TYPE_SAVE + 1; StorageType < Storage()->NumPaths(); ++StorageType)
	{
		if(GameClient()->m_TouchControls.LoadConfigurationFromFile(StorageType))
		{
			Success = true;
			break;
		}
	}
	if(Success)
	{
		m_MenusIngameTouchControls.m_ColorActive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorActive()).Pack(true);
		m_MenusIngameTouchControls.m_ColorInactive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorInactive()).Pack(true);
		GameClient()->m_TouchControls.SetEditingChanges(true);
	}
	else
	{
		SWarning Warning(Localize("Error loading touch controls"), Localize("Could not load default touch controls from file. See local console for details."));
		Warning.m_AutoHide = false;
		Client()->AddWarning(Warning);
	}
}

void CMenus::PopupConfirmImportTouchControlsClipboard()
{
	if(GameClient()->m_TouchControls.LoadConfigurationFromClipboard())
	{
		m_MenusIngameTouchControls.m_ColorActive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorActive()).Pack(true);
		m_MenusIngameTouchControls.m_ColorInactive = color_cast<ColorHSLA>(GameClient()->m_TouchControls.BackgroundColorInactive()).Pack(true);
		GameClient()->m_TouchControls.SetEditingChanges(true);
	}
	else
	{
		SWarning Warning(Localize("Error loading touch controls"), Localize("Could not load touch controls from clipboard. See local console for details."));
		Warning.m_AutoHide = false;
		Client()->AddWarning(Warning);
	}
}

void CMenus::PopupConfirmDeleteButton()
{
	GameClient()->m_TouchControls.DeleteSelectedButton();
	m_MenusIngameTouchControls.ResetCachedSettings();
	GameClient()->m_TouchControls.SetEditingChanges(true);
}

void CMenus::PopupCancelDeselectButton()
{
	m_MenusIngameTouchControls.ResetButtonPointers();
	m_MenusIngameTouchControls.SetUnsavedChanges(false);
	m_MenusIngameTouchControls.ResetCachedSettings();
}

void CMenus::PopupConfirmSelectedNotVisible()
{
	if(m_MenusIngameTouchControls.UnsavedChanges())
	{
		// The m_pSelectedButton can't nullptr, because this function is triggered when selected button not visible.
		m_MenusIngameTouchControls.m_pOldSelectedButton = GameClient()->m_TouchControls.SelectedButton();
		m_MenusIngameTouchControls.m_pNewSelectedButton = nullptr;
		m_MenusIngameTouchControls.m_CloseMenu = true;
		m_MenusIngameTouchControls.ChangeSelectedButtonWhileHavingUnsavedChanges();
	}
	else
	{
		m_MenusIngameTouchControls.ResetButtonPointers();
		GameClient()->m_Menus.SetActive(false);
	}
}

void CMenus::PopupConfirmChangeSelectedButton()
{
	if(m_MenusIngameTouchControls.CheckCachedSettings())
	{
		GameClient()->m_TouchControls.SetSelectedButton(m_MenusIngameTouchControls.m_pNewSelectedButton);
		m_MenusIngameTouchControls.SaveCachedSettingsToTarget(m_MenusIngameTouchControls.m_pOldSelectedButton);
		// Update wild pointer.
		if(m_MenusIngameTouchControls.m_pNewSelectedButton != nullptr)
			m_MenusIngameTouchControls.m_pNewSelectedButton = GameClient()->m_TouchControls.SelectedButton();
		GameClient()->m_TouchControls.SetEditingChanges(true);
		m_MenusIngameTouchControls.SetUnsavedChanges(false);
		PopupCancelChangeSelectedButton();
	}
}

void CMenus::PopupCancelChangeSelectedButton()
{
	GameClient()->m_TouchControls.SetSelectedButton(m_MenusIngameTouchControls.m_pNewSelectedButton);
	m_MenusIngameTouchControls.CacheAllSettingsFromTarget(m_MenusIngameTouchControls.m_pNewSelectedButton);
	m_MenusIngameTouchControls.SetUnsavedChanges(false);
	if(m_MenusIngameTouchControls.m_pNewSelectedButton != nullptr)
	{
		m_MenusIngameTouchControls.UpdateSampleButton();
	}
	else
	{
		m_MenusIngameTouchControls.ResetButtonPointers();
	}
	if(m_MenusIngameTouchControls.m_CloseMenu)
		GameClient()->m_Menus.SetActive(false);
}

void CMenus::PopupConfirmTurnOffEditor()
{
	if(m_MenusIngameTouchControls.CheckCachedSettings())
	{
		m_MenusIngameTouchControls.SaveCachedSettingsToTarget(m_MenusIngameTouchControls.m_pOldSelectedButton);
		GameClient()->m_TouchControls.SetEditingActive(!GameClient()->m_TouchControls.IsEditingActive());
		m_MenusIngameTouchControls.ResetButtonPointers();
	}
}

void CMenus::PopupConfirmOpenWiki()
{
	Client()->ViewLink(Localize("https://wiki.ddnet.org/wiki/Touch_controls"));
}

void CMenus::RenderPlayers(CUIRect MainView)
{
	CUIRect Button, Button2, ButtonBar, PlayerList, Player;
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(IngameGlass)
	{
		using TClientLiquidGlass::Px;
		TClientLiquidGlass::DrawIngameSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, Px(24.0f));
		MainView.Margin(Px(14.0f), &MainView);

		static CLineInputBuffered<64> s_PlayersFilter;
		static CListBox s_GlassPlayersListBox;
		static char s_aGlassPlayerIds[MAX_CLIENTS][5] = {{0}};

		int aFilteredIndices[MAX_CLIENTS];
		int FilteredCount = 0;
		int TotalOtherPlayers = 0;
		const char *pFilter = s_PlayersFilter.GetString();
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(!GameClient()->m_Snap.m_apInfoByName[i])
				continue;
			const int Index = GameClient()->m_Snap.m_apInfoByName[i]->m_ClientId;
			if(Index == GameClient()->m_Snap.m_LocalClientId)
				continue;
			++TotalOtherPlayers;
			if(pFilter[0] != '\0')
			{
				char aNameBuf[MAX_NAME_LENGTH];
				char aClanBuf[MAX_CLAN_LENGTH];
				GameClient()->StreamerName(Index, aNameBuf, sizeof(aNameBuf));
				GameClient()->StreamerClan(Index, aClanBuf, sizeof(aClanBuf));
				if(!str_utf8_find_nocase(aNameBuf, pFilter) && !str_utf8_find_nocase(aClanBuf, pFilter))
					continue;
			}
			aFilteredIndices[FilteredCount++] = Index;
		}

		const float ColW = Px(68.0f);
		const float ColGap = Px(6.0f);
		const float ControlsTotalW = ColW * 4.0f + ColGap * 3.0f;

		CUIRect TopBar;
		MainView.HSplitTop(Px(34.0f), &TopBar, &MainView);
		MainView.HSplitTop(Px(10.0f), nullptr, &MainView);

		CUIRect HeaderLeft, HeaderCols;
		const float HeaderRightPad = Px(14.0f) + (s_GlassPlayersListBox.ScrollbarShown() ? s_GlassPlayersListBox.ScrollbarWidth() : 0.0f);
		TopBar.VSplitRight(ControlsTotalW + HeaderRightPad, &HeaderLeft, &HeaderCols);
		HeaderCols.VSplitRight(HeaderRightPad, &HeaderCols, nullptr);

		{
			const char *pTitle = Localize("Players");
			const float TitleSize = Px(19.0f);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&HeaderLeft, pTitle, TitleSize, TEXTALIGN_ML);
			const float TitleW = TextRender()->TextWidth(TitleSize, pTitle);

			char aCount[16];
			str_format(aCount, sizeof(aCount), "%d", TotalOtherPlayers);
			const float CountFont = Px(11.0f);
			const float CountW = std::max(Px(24.0f), TextRender()->TextWidth(CountFont, aCount) + Px(12.0f));
			CUIRect CountPill;
			CountPill.x = HeaderLeft.x + TitleW + Px(8.0f);
			CountPill.w = CountW;
			CountPill.h = Px(20.0f);
			CountPill.y = HeaderLeft.y + (HeaderLeft.h - CountPill.h) * 0.5f;
			if(CountPill.x + CountPill.w < HeaderLeft.x + HeaderLeft.w)
			{
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), CountPill,
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f),
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f),
					IGraphics::CORNER_ALL, CountPill.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				TextRender()->TextColor(ColorRGBA(0.949f, 0.957f, 0.980f, 0.84f));
				Ui()->DoLabel(&CountPill, aCount, CountFont, TEXTALIGN_MC);
			}

			const float SearchAvail = HeaderLeft.x + HeaderLeft.w - (CountPill.x + CountPill.w + Px(12.0f));
			if(SearchAvail >= Px(120.0f))
			{
				CUIRect SearchBox;
				SearchBox.w = std::min(Px(210.0f), SearchAvail);
				SearchBox.h = Px(30.0f);
				SearchBox.x = HeaderLeft.x + HeaderLeft.w - SearchBox.w - Px(10.0f);
				SearchBox.y = HeaderLeft.y + (HeaderLeft.h - SearchBox.h) * 0.5f;
				Ui()->DoEditBox_Search(&s_PlayersFilter, &SearchBox, Px(12.0f), !Ui()->IsPopupOpen());
			}
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		struct SColSpec
		{
			const char *m_pIcon;
			const char *m_pLabel;
			ColorRGBA m_Tint;
		};
		const SColSpec aCols[4] = {
			{FontIcon::VOLUME_XMARK, TCLocalize("Mute chat"), ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f)},
			{FontIcon::COMMENT_SLASH, TCLocalize("Mute emotes"), ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f)},
			{FontIcon::HEART, TCLocalize("Friends"), ColorRGBA(1.0f, 0.271f, 0.227f, 0.94f)},
			{FontIcon::SKULL, TCLocalize("Blacklist"), ColorRGBA(1.0f, 0.42f, 0.39f, 0.94f)},
		};
		CUIRect ColStrip = HeaderCols;
		for(int c = 0; c < 4; ++c)
		{
			CUIRect HeadCell;
			ColStrip.VSplitLeft(ColW, &HeadCell, &ColStrip);
			if(c < 3)
				ColStrip.VSplitLeft(ColGap, nullptr, &ColStrip);

			const float IconFont = Px(10.5f);
			const float LabelFont = Px(11.0f);
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			const float IconW = TextRender()->TextWidth(IconFont, aCols[c].m_pIcon);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			const float TextW = TextRender()->TextWidth(LabelFont, aCols[c].m_pLabel);
			const float PairW = IconW + Px(4.0f) + TextW;
			const float StartX = HeadCell.x + (HeadCell.w - PairW) * 0.5f;

			CUIRect IconR{StartX, HeadCell.y, IconW + Px(2.0f), HeadCell.h};
			CUIRect TextR{StartX + IconW + Px(4.0f), HeadCell.y, TextW + Px(4.0f), HeadCell.h};
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(aCols[c].m_Tint);
			Ui()->DoLabel(&IconR, aCols[c].m_pIcon, IconFont, TEXTALIGN_ML);
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			TextRender()->TextColor(c == 3 ? ColorRGBA(1.0f, 0.52f, 0.49f, 0.92f) : ColorRGBA(0.886f, 0.910f, 0.949f, 0.72f));
			Ui()->DoLabel(&TextR, aCols[c].m_pLabel, LabelFont, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		TClientLiquidGlass::DrawIosGroupCard(Graphics(), MainView);
		CUIRect ListInner = MainView;
		ListInner.HMargin(Px(4.0f), &ListInner);
		ListInner.VMargin(Px(6.0f), &ListInner);

		if(FilteredCount == 0)
		{
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.62f));
			Ui()->DoLabel(&ListInner, TotalOtherPlayers == 0 ? TCLocalize("No other players") : TCLocalize("No matching players"), Px(13.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			return;
		}

		auto DoPlayerSwitch = [&](const void *pId, const CUIRect &Cell, bool Checked, bool Enabled, const ColorRGBA &ActiveColor, const char *pTooltip) -> bool {
			const float SwitchH = Px(20.0f);
			const float SwitchW = Px(36.0f);
			CUIRect Control;
			Control.w = SwitchW;
			Control.h = SwitchH;
			Control.x = Cell.x + (Cell.w - SwitchW) * 0.5f;
			Control.y = Cell.y + (Cell.h - SwitchH) * 0.5f;

			const bool Pressed = Enabled && Ui()->CheckActiveItem(pId);
			const bool Hot = Enabled && Ui()->HotItem() == pId;
			static std::unordered_map<const void *, TClientLiquidGlass::SScalarSpring> s_SwitchPosSprings;
			static std::unordered_map<const void *, TClientLiquidGlass::SScalarSpring> s_SwitchStretchSprings;
			const float AnimPos = s_SwitchPosSprings[pId].Sample(Checked ? 1.0f : 0.0f, 280.0f, TClientLiquidGlass::ECurve::SPRING);
			const float StretchRatio = s_SwitchStretchSprings[pId].Sample(Pressed ? 1.26f : 1.0f, 170.0f, TClientLiquidGlass::ECurve::EASE);

			const float AlphaMul = Enabled ? (Hot ? 1.0f : 0.94f) : 0.42f;
			const ColorRGBA OffColor(0.50f, 0.53f, 0.61f, 0.36f * AlphaMul);
			const ColorRGBA OnColor = ActiveColor.WithAlpha(AlphaMul);
			const ColorRGBA TrackFill(
				mix(OffColor.r, OnColor.r, AnimPos),
				mix(OffColor.g, OnColor.g, AnimPos),
				mix(OffColor.b, OnColor.b, AnimPos),
				mix(OffColor.a, OnColor.a, AnimPos));
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), Control, TrackFill, TrackFill, TrackFill, TrackFill, IGraphics::CORNER_ALL, Control.h * 0.5f);
			TClientLiquidGlass::DrawRoundedBorder(Graphics(), Control,
				ColorRGBA(1.0f, 1.0f, 1.0f, Checked ? 0.22f * AlphaMul : 0.12f * AlphaMul),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.05f * AlphaMul),
				IGraphics::CORNER_ALL, Control.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));

			const float KnobPad = SwitchH * 0.11f;
			const float KnobSize = std::max(Px(10.0f), SwitchH - 2.0f * KnobPad);
			CUIRect Knob;
			Knob.h = KnobSize;
			Knob.w = std::min(Control.w - 2.0f * KnobPad, KnobSize * StretchRatio);
			Knob.y = Control.y + (Control.h - Knob.h) * 0.5f;
			const float Travel = std::max(0.0f, Control.w - 2.0f * KnobPad - Knob.w);
			Knob.x = Control.x + KnobPad + Travel * std::clamp(AnimPos, 0.0f, 1.0f);

			CUIRect KnobShadow = Knob;
			KnobShadow.y += Px(1.0f);
			const ColorRGBA ShadowCol(0.0f, 0.0f, 0.0f, 0.22f * AlphaMul);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), KnobShadow, ShadowCol, ShadowCol, ShadowCol, ShadowCol, IGraphics::CORNER_ALL, KnobShadow.h * 0.5f);
			const ColorRGBA KnobCol(1.0f, 1.0f, 1.0f, (Pressed ? 0.92f : 1.0f) * (Enabled ? 1.0f : 0.65f));
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), Knob, KnobCol, KnobCol, KnobCol, KnobCol, IGraphics::CORNER_ALL, Knob.h * 0.5f);

			const int Clicked = Enabled ? Ui()->DoButtonLogic(pId, Checked ? 1 : 0, &Control, BUTTONFLAG_LEFT) : 0;
			if(pTooltip && pTooltip[0] != '\0')
			{
				if(!Enabled)
					Ui()->DoButtonLogic(pId, 0, &Control, BUTTONFLAG_NONE);
				GameClient()->m_Tooltips.DoToolTip(pId, &Control, pTooltip);
			}
			return Clicked != 0;
		};

		s_GlassPlayersListBox.SetDrawDefaultHighlight(false);
		s_GlassPlayersListBox.DoStart(Px(38.0f), FilteredCount, 1, 3, -1, &ListInner, false);
		for(int ItemIdx = 0; ItemIdx < FilteredCount; ++ItemIdx)
		{
			const int Index = aFilteredIndices[ItemIdx];
			CGameClient::CClientData &CurrentClient = GameClient()->m_aClients[Index];
			const CListboxItem Item = s_GlassPlayersListBox.DoNextItem(&CurrentClient);
			if(!Item.m_Visible)
				continue;

			CUIRect Row = Item.m_Rect;
			const bool RowHovered = Ui()->MouseInside(&Row);
			if(CurrentClient.m_Foe)
			{
				CUIRect Bg = Row;
				Bg.HMargin(Px(1.5f), &Bg);
				Bg.Draw(ColorRGBA(1.0f, 0.27f, 0.23f, RowHovered ? 0.13f : 0.08f), IGraphics::CORNER_ALL, Px(10.0f));
			}
			else if(RowHovered)
			{
				CUIRect Bg = Row;
				Bg.HMargin(Px(1.5f), &Bg);
				Bg.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.055f), IGraphics::CORNER_ALL, Px(10.0f));
			}

			if(ItemIdx + 1 < FilteredCount)
				TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);

			CUIRect InfoArea, SwitchStrip;
			Row.VSplitRight(ControlsTotalW + Px(8.0f), &InfoArea, &SwitchStrip);
			SwitchStrip.VSplitRight(Px(8.0f), &SwitchStrip, nullptr);
			InfoArea.VSplitLeft(Px(8.0f), nullptr, &InfoArea);

			CUIRect AvatarSlot;
			InfoArea.VSplitLeft(Px(30.0f), &AvatarSlot, &InfoArea);
			InfoArea.VSplitLeft(Px(6.0f), nullptr, &InfoArea);

			CTeeRenderInfo TeeInfo = CurrentClient.m_RenderInfo;
			TeeInfo.m_Size = Px(26.0f);
			const CAnimState *pIdleState = CAnimState::GetIdle();
			vec2 OffsetToMid;
			CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
			const vec2 TeeRenderPos(AvatarSlot.x + AvatarSlot.w * 0.5f, AvatarSlot.y + AvatarSlot.h * 0.5f + OffsetToMid.y);
			RenderTools()->RenderTee(pIdleState, &TeeInfo, CurrentClient.m_Foe ? EMOTE_ANGRY : EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);
			Ui()->DoButtonLogic(&s_aGlassPlayerIds[Index][3], 0, &AvatarSlot, BUTTONFLAG_NONE);
			GameClient()->m_Tooltips.DoToolTip(&s_aGlassPlayerIds[Index][3], &AvatarSlot, CurrentClient.m_aSkinName);

			CUIRect FlagSlot;
			InfoArea.VSplitRight(Px(44.0f), &InfoArea, &FlagSlot);
			if(!GameClient()->StreamerDefaultFlags())
			{
				const float FlagH = Px(16.0f);
				const float FlagW = FlagH * 2.0f;
				GameClient()->m_CountryFlags.Render(CurrentClient.m_Country, ColorRGBA(1.0f, 1.0f, 1.0f, 0.80f),
					FlagSlot.x + (FlagSlot.w - FlagW) * 0.5f, FlagSlot.y + (FlagSlot.h - FlagH) * 0.5f, FlagW, FlagH);
			}

			if(CurrentClient.m_Foe)
			{
				CUIRect SkullBadge;
				InfoArea.VSplitLeft(Px(20.0f), &SkullBadge, &InfoArea);
				InfoArea.VSplitLeft(Px(5.0f), nullptr, &InfoArea);
				SkullBadge.h = Px(18.0f);
				SkullBadge.w = Px(18.0f);
				SkullBadge.y = Row.y + (Row.h - SkullBadge.h) * 0.5f;
				SkullBadge.Draw(ColorRGBA(1.0f, 0.27f, 0.23f, 0.24f), IGraphics::CORNER_ALL, Px(6.0f));
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
				TextRender()->TextColor(ColorRGBA(1.0f, 0.42f, 0.39f, 0.98f));
				Ui()->DoLabel(&SkullBadge, FontIcon::SKULL, Px(10.5f), TEXTALIGN_MC);
				TextRender()->SetRenderFlags(0);
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			}

			CUIRect NameRect, ClanRect;
			InfoArea.VSplitLeft(InfoArea.w * 0.58f, &NameRect, &ClanRect);
			ClanRect.VSplitLeft(Px(8.0f), nullptr, &ClanRect);

			char aNameBuf[MAX_NAME_LENGTH];
			char aClanBuf[MAX_CLAN_LENGTH];
			GameClient()->StreamerName(Index, aNameBuf, sizeof(aNameBuf));
			GameClient()->StreamerClan(Index, aClanBuf, sizeof(aClanBuf));

			SLabelProperties NameProps;
			NameProps.m_MaxWidth = NameRect.w;
			NameProps.m_EllipsisAtEnd = true;
			TextRender()->TextColor(CurrentClient.m_Foe ? ColorRGBA(1.0f, 0.62f, 0.60f, 0.94f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&NameRect, aNameBuf, Px(13.0f), TEXTALIGN_ML, NameProps);

			SLabelProperties ClanProps;
			ClanProps.m_MaxWidth = ClanRect.w;
			ClanProps.m_EllipsisAtEnd = true;
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.66f));
			Ui()->DoLabel(&ClanRect, aClanBuf, Px(12.0f), TEXTALIGN_ML, ClanProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			CUIRect aSwitchCells[4];
			for(int c = 0; c < 4; ++c)
			{
				SwitchStrip.VSplitLeft(ColW, &aSwitchCells[c], &SwitchStrip);
				if(c < 3)
					SwitchStrip.VSplitLeft(ColGap, nullptr, &SwitchStrip);
			}

			const bool FriendFilterForced = g_Config.m_ClShowChatFriends && !CurrentClient.m_Friend;
			const ColorRGBA AmberActive(1.0f, 0.624f, 0.039f, 1.0f);
			const ColorRGBA RedActive(1.0f, 0.271f, 0.227f, 1.0f);

			const bool ChatMuted = FriendFilterForced || CurrentClient.m_ChatIgnore || CurrentClient.m_Foe;
			if(DoPlayerSwitch(&s_aGlassPlayerIds[Index][0], aSwitchCells[0], ChatMuted, !FriendFilterForced && !CurrentClient.m_Foe, AmberActive,
				   CurrentClient.m_Foe ? TCLocalize("Muted by blacklist") : (CurrentClient.m_ChatIgnore ? Localize("Unmute") : Localize("Mute"))))
			{
				CurrentClient.m_ChatIgnore ^= 1;
			}

			const bool EmoteMuted = FriendFilterForced || CurrentClient.m_EmoticonIgnore;
			if(DoPlayerSwitch(&s_aGlassPlayerIds[Index][1], aSwitchCells[1], EmoteMuted, !FriendFilterForced, AmberActive,
				   CurrentClient.m_EmoticonIgnore ? Localize("Unmute emoticons") : Localize("Mute emoticons")))
			{
				CurrentClient.m_EmoticonIgnore ^= 1;
			}

			const void *pFriendId = &s_aGlassPlayerIds[Index][2];
			const bool FriendPressed = Ui()->CheckActiveItem(pFriendId);
			const bool FriendHot = Ui()->HotItem() == pFriendId;
			const float FriendAlpha = FriendPressed ? 0.65f : (FriendHot ? 1.0f : 0.90f);
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(CurrentClient.m_Friend ? RedActive.WithAlpha(FriendAlpha) : ColorRGBA(0.60f, 0.60f, 0.60f, FriendAlpha));
			Ui()->DoLabel(&aSwitchCells[2], FontIcon::HEART, Px(FriendPressed ? 17.0f : 19.0f), TEXTALIGN_MC);
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			GameClient()->m_Tooltips.DoToolTip(pFriendId, &aSwitchCells[2], CurrentClient.m_Friend ? Localize("Remove friend") : Localize("Add friend"));
			if(Ui()->DoButtonLogic(pFriendId, CurrentClient.m_Friend ? 1 : 0, &aSwitchCells[2], BUTTONFLAG_LEFT))
			{
				if(CurrentClient.m_Friend)
					GameClient()->Friends()->RemoveFriend(CurrentClient.m_aName, CurrentClient.m_aClan);
				else
					GameClient()->Friends()->AddFriend(CurrentClient.m_aName, CurrentClient.m_aClan);
				CurrentClient.m_Friend = !CurrentClient.m_Friend;
				GameClient()->Client()->ServerBrowserUpdate();
			}

			if(DoPlayerSwitch(&s_aGlassPlayerIds[Index][4], aSwitchCells[3], CurrentClient.m_Foe, true, RedActive,
				   CurrentClient.m_Foe ? TCLocalize("Remove from blacklist") : TCLocalize("Add to blacklist (skull & mute chat)")))
			{
				if(CurrentClient.m_Foe)
					GameClient()->Foes()->RemoveFriend(CurrentClient.m_aName, CurrentClient.m_aClan);
				else
					GameClient()->Foes()->AddFriend(CurrentClient.m_aName, CurrentClient.m_aClan);
				CurrentClient.m_Foe = !CurrentClient.m_Foe;
			}
		}

		s_GlassPlayersListBox.DoEnd();
		return;
	}
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);

	// list background color
	MainView.Margin(10.0f, &PlayerList);
	PlayerList.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	PlayerList.Margin(10.0f, &PlayerList);

	// headline
	PlayerList.HSplitTop(34.0f, &ButtonBar, &PlayerList);
	ButtonBar.VSplitRight(231.0f, &Player, &ButtonBar);
	Ui()->DoLabel(&Player, Localize("Player"), 24.0f, TEXTALIGN_ML);

	ButtonBar.HMargin(1.0f, &ButtonBar);
	float Width = ButtonBar.h * 2.0f;
	ButtonBar.VSplitLeft(Width, &Button, &ButtonBar);
	RenderTools()->RenderIcon(IMAGE_GUIICONS, SPRITE_GUIICON_MUTE, &Button);

	ButtonBar.VSplitLeft(20.0f, nullptr, &ButtonBar);
	ButtonBar.VSplitLeft(Width, &Button, &ButtonBar);
	RenderTools()->RenderIcon(IMAGE_GUIICONS, SPRITE_GUIICON_EMOTICON_MUTE, &Button);

	ButtonBar.VSplitLeft(20.0f, nullptr, &ButtonBar);
	ButtonBar.VSplitLeft(Width, &Button, &ButtonBar);
	RenderTools()->RenderIcon(IMAGE_GUIICONS, SPRITE_GUIICON_FRIEND, &Button);

	int TotalPlayers = 0;
	for(const auto &pInfoByName : GameClient()->m_Snap.m_apInfoByName)
	{
		if(!pInfoByName)
			continue;

		int Index = pInfoByName->m_ClientId;

		if(Index == GameClient()->m_Snap.m_LocalClientId)
			continue;

		TotalPlayers++;
	}

	static CListBox s_ListBox;
	s_ListBox.DoStart(24.0f, TotalPlayers, 1, 3, -1, &PlayerList);

	// options
	static char s_aPlayerIds[MAX_CLIENTS][4] = {{0}};

	for(int i = 0, Count = 0; i < MAX_CLIENTS; ++i)
	{
		if(!GameClient()->m_Snap.m_apInfoByName[i])
			continue;

		int Index = GameClient()->m_Snap.m_apInfoByName[i]->m_ClientId;
		if(Index == GameClient()->m_Snap.m_LocalClientId)
			continue;

		CGameClient::CClientData &CurrentClient = GameClient()->m_aClients[Index];
		const CListboxItem Item = s_ListBox.DoNextItem(&CurrentClient);

		Count++;

		if(!Item.m_Visible)
			continue;

		CUIRect Row = Item.m_Rect;
		if(Count % 2 == 1)
			Row.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, IngameGlass ? 0.06f : 0.25f), IGraphics::CORNER_ALL, IngameGlass ? TClientLiquidGlass::Px(8.0f) : 5.0f);
		Row.VSplitRight(s_ListBox.ScrollbarWidthMax() - s_ListBox.ScrollbarWidth(), &Row, nullptr);
		Row.VSplitRight(300.0f, &Player, &Row);

		// player info
		Player.VSplitLeft(28.0f, &Button, &Player);

		CTeeRenderInfo TeeInfo = CurrentClient.m_RenderInfo;
		TeeInfo.m_Size = Button.h;

		const CAnimState *pIdleState = CAnimState::GetIdle();
		vec2 OffsetToMid;
		CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
		vec2 TeeRenderPos(Button.x + Button.h / 2, Button.y + Button.h / 2 + OffsetToMid.y);
		RenderTools()->RenderTee(pIdleState, &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);
		Ui()->DoButtonLogic(&s_aPlayerIds[Index][3], 0, &Button, BUTTONFLAG_NONE);
		GameClient()->m_Tooltips.DoToolTip(&s_aPlayerIds[Index][3], &Button, CurrentClient.m_aSkinName);

		Player.HSplitTop(1.5f, nullptr, &Player);
		Player.VSplitMid(&Player, &Button);
		Row.VSplitRight(210.0f, &Button2, &Row);

		char aNameBuf[MAX_NAME_LENGTH];
		GameClient()->StreamerName(Index, aNameBuf, sizeof(aNameBuf));
		Ui()->DoLabel(&Player, aNameBuf, 14.0f, TEXTALIGN_ML);
		char aClanBuf[MAX_CLAN_LENGTH];
		GameClient()->StreamerClan(Index, aClanBuf, sizeof(aClanBuf));
		Ui()->DoLabel(&Button, aClanBuf, 14.0f, TEXTALIGN_ML);

		if(!GameClient()->StreamerDefaultFlags())
			GameClient()->m_CountryFlags.Render(CurrentClient.m_Country, ColorRGBA(1.0f, 1.0f, 1.0f, 0.5f),
				Button2.x, Button2.y + Button2.h / 2.0f - 0.75f * Button2.h / 2.0f, 1.5f * Button2.h, 0.75f * Button2.h);

		// ignore chat button
		Row.HMargin(2.0f, &Row);
		Row.VSplitLeft(Width, &Button, &Row);
		Button.VSplitLeft((Width - Button.h) / 4.0f, nullptr, &Button);
		Button.VSplitLeft(Button.h, &Button, nullptr);
		if(g_Config.m_ClShowChatFriends && !CurrentClient.m_Friend)
			DoButton_Toggle(&s_aPlayerIds[Index][0], 1, &Button, false);
		else if(DoButton_Toggle(&s_aPlayerIds[Index][0], CurrentClient.m_ChatIgnore, &Button, true))
			CurrentClient.m_ChatIgnore ^= 1;

		// ignore emoticon button
		Row.VSplitLeft(30.0f, nullptr, &Row);
		Row.VSplitLeft(Width, &Button, &Row);
		Button.VSplitLeft((Width - Button.h) / 4.0f, nullptr, &Button);
		Button.VSplitLeft(Button.h, &Button, nullptr);
		if(g_Config.m_ClShowChatFriends && !CurrentClient.m_Friend)
			DoButton_Toggle(&s_aPlayerIds[Index][1], 1, &Button, false);
		else if(DoButton_Toggle(&s_aPlayerIds[Index][1], CurrentClient.m_EmoticonIgnore, &Button, true))
			CurrentClient.m_EmoticonIgnore ^= 1;

		// friend button
		Row.VSplitLeft(10.0f, nullptr, &Row);
		Row.VSplitLeft(Width, &Button, &Row);
		Button.VSplitLeft((Width - Button.h) / 4.0f, nullptr, &Button);
		Button.VSplitLeft(Button.h, &Button, nullptr);
		if(DoButton_Toggle(&s_aPlayerIds[Index][2], CurrentClient.m_Friend, &Button, true))
		{
			if(CurrentClient.m_Friend)
				GameClient()->Friends()->RemoveFriend(CurrentClient.m_aName, CurrentClient.m_aClan);
			else
				GameClient()->Friends()->AddFriend(CurrentClient.m_aName, CurrentClient.m_aClan);

			GameClient()->Client()->ServerBrowserUpdate();
		}
	}

	s_ListBox.DoEnd();
}

static struct SServerInfoMotdLayoutCache
{
	int m_Mode = 0;
	int64_t m_UpdateTime = -1;
	float m_Width = 0.0f;
	float m_Font = 0.0f;
	int m_TcFontSize = -1;
	float m_Height = 0.0f;
} s_ServerInfoMotdCache;

void CMenus::RenderServerInfo(CUIRect MainView)
{
	const float FontSizeTitle = 32.0f;
	const float FontSizeBody = 20.0f;

	const CServerInfo &CurrentServerInfo = Client()->ServerInfo();

	CUIRect ServerInfo, GameInfo, Motd;
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(IngameGlass)
	{
		using TClientLiquidGlass::Px;
		TClientLiquidGlass::DrawIngameSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, Px(24.0f));
		MainView.Margin(Px(14.0f), &MainView);

		const float Gap = Px(12.0f);
		CUIRect TopSplit, BottomMotd;
		MainView.HSplitTop(MainView.h * 0.54f, &TopSplit, &BottomMotd);
		BottomMotd.HSplitTop(Gap, nullptr, &BottomMotd);
		TopSplit.VSplitMid(&ServerInfo, &GameInfo, Gap);

		auto DrawKvRow = [&](CUIRect &CardInner, const char *pKey, const char *pVal, const ColorRGBA *pValColor, bool Sep, float RowH = -1.0f) {
			CUIRect Row;
			CardInner.HSplitTop(RowH > 0.0f ? RowH : Px(29.0f), &Row, &CardInner);
			if(Row.h <= 0.0f)
				return;
			CUIRect Inner = Row;
			Inner.VMargin(Px(14.0f), &Inner);
			CUIRect KRect, VRect;
			Inner.VSplitLeft(Inner.w * 0.38f, &KRect, &VRect);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
			Ui()->DoLabel(&KRect, pKey, Px(11.5f), TEXTALIGN_ML);
			TextRender()->TextColor(pValColor ? *pValColor : ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			SLabelProperties VProps;
			VProps.m_MaxWidth = VRect.w;
			VProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&VRect, pVal, Px(12.0f), TEXTALIGN_MR, VProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Sep)
				TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);
		};

		// 左卡：服务器信息
		{
			CUIRect HeadRow;
			ServerInfo.HSplitTop(Px(22.0f), &HeadRow, &ServerInfo);
			HeadRow.VSplitLeft(Px(4.0f), nullptr, &HeadRow);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.66f));
			Ui()->DoLabel(&HeadRow, Localize("Server info"), Px(11.5f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			TClientLiquidGlass::DrawIosGroupCard(Graphics(), ServerInfo);
			CUIRect Card = ServerInfo;
			Card.HMargin(Px(8.0f), &Card);

			// 服务器标题 + 社区图标
			CUIRect NameRow;
			Card.HSplitTop(Px(32.0f), &NameRow, &Card);
			TClientLiquidGlass::DrawIosRowSeparator(Graphics(), NameRow);
			CUIRect NameInner = NameRow;
			NameInner.VMargin(Px(14.0f), &NameInner);
			const CCommunity *pCommunity = ServerBrowser()->Community(CurrentServerInfo.m_aCommunityId);
			if(pCommunity != nullptr)
			{
				const CCommunityIcon *pIcon = m_CommunityIcons.Find(pCommunity->Id());
				if(pIcon != nullptr)
				{
					CUIRect IconR;
					NameInner.VSplitRight(Px(36.0f), &NameInner, &IconR);
					NameInner.VSplitRight(Px(6.0f), &NameInner, nullptr);
					IconR.HMargin(Px(6.0f), &IconR);
					m_CommunityIcons.Render(pIcon, IconR, true);
					static char s_GlassCommTipId;
					Ui()->DoButtonLogic(&s_GlassCommTipId, 0, &IconR, BUTTONFLAG_NONE);
					GameClient()->m_Tooltips.DoToolTip(&s_GlassCommTipId, &IconR, pCommunity->Name());
				}
			}
			SLabelProperties NameProps;
			NameProps.m_MaxWidth = NameInner.w;
			NameProps.m_EllipsisAtEnd = true;
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
			Ui()->DoLabel(&NameInner, CurrentServerInfo.m_aName, Px(14.0f), TEXTALIGN_ML, NameProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			// 底部操作条：收藏开关 + 复制信息胶囊
			CUIRect ActionBar;
			Card.HSplitBottom(Px(36.0f), &Card, &ActionBar);
			ActionBar.HSplitTop(Px(4.0f), nullptr, &ActionBar);
			ActionBar.VMargin(Px(12.0f), &ActionBar);

			DrawKvRow(Card, Localize("Address"), CurrentServerInfo.m_aAddress, nullptr, true);
			if(GameClient()->m_Snap.m_pLocalInfo)
			{
				char aPing[32];
				const int PingVal = GameClient()->m_Snap.m_pLocalInfo->m_Latency;
				str_format(aPing, sizeof(aPing), "%d ms", PingVal);
				const ColorRGBA PingCol = PingVal <= 60 ? ColorRGBA(0.30f, 0.90f, 0.52f, 0.96f) : (PingVal <= 120 ? ColorRGBA(1.0f, 0.80f, 0.25f, 0.96f) : ColorRGBA(1.0f, 0.42f, 0.38f, 0.96f));
				DrawKvRow(Card, Localize("Ping"), aPing, &PingCol, true);
			}
			DrawKvRow(Card, Localize("Version"), CurrentServerInfo.m_aVersion, nullptr, true);
			DrawKvRow(Card, Localize("Password"), CurrentServerInfo.m_Flags & SERVER_FLAG_PASSWORD ? Localize("Yes") : Localize("No"), nullptr, false);

			CUIRect FavBtn, CopyBtn;
			ActionBar.VSplitMid(&FavBtn, &CopyBtn, Px(8.0f));
			const TRISTATE IsFavorite = Favorites()->IsFavorite(CurrentServerInfo.m_aAddresses, CurrentServerInfo.m_NumAddresses);
			const bool FavOn = IsFavorite != TRISTATE::NONE;
			static CButtonContainer s_GlassFavBtn, s_GlassCopyInfoBtn;
			static int64_t s_GlassCopyInfoTick = 0;

			{
				const bool Hot = Ui()->HotItem() == &s_GlassFavBtn || Ui()->CheckActiveItem(&s_GlassFavBtn);
				TClientLiquidGlass::DrawPillButton(Graphics(), FavBtn, Hot, FavOn, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, FavBtn.h * 0.5f);
				TextRender()->TextColor(FavOn ? ColorRGBA(1.0f, 0.88f, 0.42f, 0.98f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.92f));
				Ui()->DoLabel(&FavBtn, FavOn ? TCLocalize("Favorited ★") : Localize("Favorite"), Px(11.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_GlassFavBtn, FavOn ? 1 : 0, &FavBtn, BUTTONFLAG_LEFT))
				{
					if(FavOn)
						Favorites()->Remove(CurrentServerInfo.m_aAddresses, CurrentServerInfo.m_NumAddresses);
					else
						Favorites()->Add(CurrentServerInfo.m_aAddresses, CurrentServerInfo.m_NumAddresses);
				}
			}
			{
				const bool CopiedNow = s_GlassCopyInfoTick != 0 && (time_get() - s_GlassCopyInfoTick) < time_freq() * 3 / 2;
				const bool Hot = Ui()->HotItem() == &s_GlassCopyInfoBtn || Ui()->CheckActiveItem(&s_GlassCopyInfoBtn);
				TClientLiquidGlass::DrawPillButton(Graphics(), CopyBtn, Hot, CopiedNow, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, CopyBtn.h * 0.5f);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.94f));
				Ui()->DoLabel(&CopyBtn, CopiedNow ? TCLocalize("Copied") : Localize("Copy info"), Px(11.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_GlassCopyInfoBtn, 0, &CopyBtn, BUTTONFLAG_LEFT))
				{
					char aInfo[256];
					str_format(aInfo, sizeof(aInfo), "%s\nAddress: ddnet://%s\nMy IGN: %s\n", CurrentServerInfo.m_aName, CurrentServerInfo.m_aAddress, Client()->PlayerName());
					Input()->SetClipboardText(aInfo);
					s_GlassCopyInfoTick = time_get();
				}
			}
		}

		// 右卡：对局规则与人数
		{
			CUIRect HeadRow;
			GameInfo.HSplitTop(Px(22.0f), &HeadRow, &GameInfo);
			HeadRow.VSplitLeft(Px(4.0f), nullptr, &HeadRow);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.66f));
			Ui()->DoLabel(&HeadRow, Localize("Game info"), Px(11.5f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			TClientLiquidGlass::DrawIosGroupCard(Graphics(), GameInfo);
			CUIRect Card = GameInfo;
			Card.HMargin(Px(8.0f), &Card);

			const auto *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
			int GameInfoRows = 3; // Game type, Map, Players
			if(pGameInfoObj)
			{
				if(pGameInfoObj->m_ScoreLimit)
					GameInfoRows++;
				if(pGameInfoObj->m_TimeLimit)
					GameInfoRows++;
				if(pGameInfoObj->m_RoundCurrent && pGameInfoObj->m_RoundNum)
					GameInfoRows++;
			}
			if(GameClient()->m_GameInfo.m_DDRaceTeam)
				GameInfoRows++;
			const float GameRowH = std::min(Px(29.0f), std::max(Px(18.0f), std::floor(Card.h / (float)std::max(1, GameInfoRows))));

			const ColorRGBA AccentText = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.95f);
			DrawKvRow(Card, Localize("Game type"), CurrentServerInfo.m_aGameType, &AccentText, true, GameRowH);
			DrawKvRow(Card, Localize("Map"), CurrentServerInfo.m_aMap, nullptr, true, GameRowH);

			char aBuf[128];
			if(pGameInfoObj)
			{
				if(pGameInfoObj->m_ScoreLimit)
				{
					str_format(aBuf, sizeof(aBuf), "%d", pGameInfoObj->m_ScoreLimit);
					DrawKvRow(Card, Localize("Score limit"), aBuf, nullptr, true, GameRowH);
				}
				if(pGameInfoObj->m_TimeLimit)
				{
					str_format(aBuf, sizeof(aBuf), "%d min", pGameInfoObj->m_TimeLimit);
					DrawKvRow(Card, TCLocalize("Time limit"), aBuf, nullptr, true, GameRowH);
				}
				if(pGameInfoObj->m_RoundCurrent && pGameInfoObj->m_RoundNum)
				{
					str_format(aBuf, sizeof(aBuf), "%d / %d", pGameInfoObj->m_RoundCurrent, pGameInfoObj->m_RoundNum);
					DrawKvRow(Card, TCLocalize("Round"), aBuf, nullptr, true, GameRowH);
				}
			}

			if(GameClient()->m_GameInfo.m_DDRaceTeam)
			{
				const char *pTeamMode = nullptr;
				switch(Config()->m_SvTeam)
				{
				case SV_TEAM_FORBIDDEN: pTeamMode = Localize("forbidden", "Team status"); break;
				case SV_TEAM_ALLOWED: pTeamMode = g_Config.m_SvSoloServer ? Localize("solo", "Team status") : Localize("allowed", "Team status"); break;
				case SV_TEAM_MANDATORY: pTeamMode = Localize("required", "Team status"); break;
				case SV_TEAM_FORCED_SOLO: pTeamMode = Localize("solo", "Team status"); break;
				default: pTeamMode = "-"; break;
				}
				const int MinTeamSize = GameClient()->MinTeamSize();
				const int MaxTeamSize = GameClient()->MaxTeamSize();
				if((Config()->m_SvTeam == SV_TEAM_ALLOWED || Config()->m_SvTeam == SV_TEAM_MANDATORY) && (MinTeamSize != DefaultConfig::SvMinTeamSize || MaxTeamSize != DefaultConfig::SvMaxTeamSize))
					str_format(aBuf, sizeof(aBuf), "%s (%d–%d)", pTeamMode, MinTeamSize, MaxTeamSize);
				else
					str_copy(aBuf, pTeamMode);
				DrawKvRow(Card, Localize("Teams"), aBuf, nullptr, true, GameRowH);
			}

			str_format(aBuf, sizeof(aBuf), "%d / %d", GameClient()->m_Snap.m_NumPlayers, CurrentServerInfo.m_MaxClients);
			DrawKvRow(Card, Localize("Players"), aBuf, nullptr, false, GameRowH);
		}

		// 下卡：服务器公告 MOTD
		{
			CUIRect HeadRow;
			BottomMotd.HSplitTop(Px(22.0f), &HeadRow, &BottomMotd);
			HeadRow.VSplitLeft(Px(4.0f), nullptr, &HeadRow);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.66f));
			Ui()->DoLabel(&HeadRow, Localize("MOTD"), Px(11.5f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			TClientLiquidGlass::DrawIosGroupCard(Graphics(), BottomMotd);
			BottomMotd.Margin(Px(14.0f), &BottomMotd);
			if(!GameClient()->m_Motd.ServerMotd()[0])
			{
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.50f));
				Ui()->DoLabel(&BottomMotd, "-", Px(13.0f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				return;
			}

			const float MotdFont = Px(13.0f);
			static CScrollRegion s_GlassMotdScroll;
			CScrollRegionParams ScrollParams;
			ScrollParams.m_ScrollUnit = MotdFont * 4.5f;
			ScrollParams.m_ScrollbarMargin = Px(4.0f);
			s_GlassMotdScroll.Begin(&BottomMotd, &ScrollParams);

			if(!m_MotdTextContainerIndex.Valid() ||
				s_ServerInfoMotdCache.m_Mode != 1 ||
				s_ServerInfoMotdCache.m_UpdateTime != GameClient()->m_Motd.ServerMotdUpdateTime() ||
				std::abs(s_ServerInfoMotdCache.m_Width - BottomMotd.w) > 1.0f ||
				std::abs(s_ServerInfoMotdCache.m_Font - MotdFont) > 0.05f ||
				s_ServerInfoMotdCache.m_TcFontSize != g_Config.m_TcFontSize)
			{
				CTextCursor Cursor;
				Cursor.m_FontSize = MotdFont;
				Cursor.m_LineWidth = BottomMotd.w;
				TextRender()->RecreateTextContainer(m_MotdTextContainerIndex, &Cursor, GameClient()->m_Motd.ServerMotd());
				s_ServerInfoMotdCache = {1, GameClient()->m_Motd.ServerMotdUpdateTime(), BottomMotd.w, MotdFont, g_Config.m_TcFontSize, Cursor.Height()};
			}

			CUIRect MotdTextArea;
			BottomMotd.HSplitTop(s_ServerInfoMotdCache.m_Height, &MotdTextArea, &BottomMotd);
			s_GlassMotdScroll.AddRect(MotdTextArea);
			if(m_MotdTextContainerIndex.Valid())
				TextRender()->RenderTextContainer(m_MotdTextContainerIndex, ColorRGBA(0.96f, 0.97f, 1.0f, 0.94f), ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f), MotdTextArea.x, MotdTextArea.y);
			s_GlassMotdScroll.End();
		}
		return;
	}
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
	MainView.Margin(10.0f, &MainView);
	MainView.HSplitMid(&ServerInfo, &Motd, 10.0f);
	ServerInfo.VSplitMid(&ServerInfo, &GameInfo, 10.0f);

	if(IngameGlass)
		TClientLiquidGlass::DrawIngameSurface(Graphics(), ServerInfo, TClientLiquidGlass::ESurface::CARD, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(16.0f));
	else
		ServerInfo.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	ServerInfo.Margin(10.0f, &ServerInfo);

	CUIRect Label;
	ServerInfo.HSplitTop(FontSizeTitle, &Label, &ServerInfo);
	ServerInfo.HSplitTop(5.0f, nullptr, &ServerInfo);
	Ui()->DoLabel(&Label, Localize("Server info"), FontSizeTitle, TEXTALIGN_ML);

	ServerInfo.HSplitTop(FontSizeBody, &Label, &ServerInfo);
	ServerInfo.HSplitTop(FontSizeBody, nullptr, &ServerInfo);
	Ui()->DoLabel(&Label, CurrentServerInfo.m_aName, FontSizeBody, TEXTALIGN_ML);

	ServerInfo.HSplitTop(FontSizeBody, &Label, &ServerInfo);
	char aBuf[256];
	str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Address"), CurrentServerInfo.m_aAddress);
	Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

	if(GameClient()->m_Snap.m_pLocalInfo)
	{
		ServerInfo.HSplitTop(FontSizeBody, &Label, &ServerInfo);
		str_format(aBuf, sizeof(aBuf), "%s: %d", Localize("Ping"), GameClient()->m_Snap.m_pLocalInfo->m_Latency);
		Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);
	}

	ServerInfo.HSplitTop(FontSizeBody, &Label, &ServerInfo);
	str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Version"), CurrentServerInfo.m_aVersion);
	Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

	ServerInfo.HSplitTop(FontSizeBody, &Label, &ServerInfo);
	str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Password"), CurrentServerInfo.m_Flags & SERVER_FLAG_PASSWORD ? Localize("Yes") : Localize("No"));
	Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

	const CCommunity *pCommunity = ServerBrowser()->Community(CurrentServerInfo.m_aCommunityId);
	if(pCommunity != nullptr)
	{
		ServerInfo.HSplitTop(FontSizeBody, &Label, &ServerInfo);
		str_format(aBuf, sizeof(aBuf), "%s:", Localize("Community"));
		Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

		const CCommunityIcon *pIcon = m_CommunityIcons.Find(pCommunity->Id());
		if(pIcon != nullptr)
		{
			Label.VSplitLeft(TextRender()->TextWidth(FontSizeBody, aBuf) + 8.0f, nullptr, &Label);
			Label.VSplitLeft(2.0f * Label.h, &Label, nullptr);
			m_CommunityIcons.Render(pIcon, Label, true);
			static char s_CommunityTooltipButtonId;
			Ui()->DoButtonLogic(&s_CommunityTooltipButtonId, 0, &Label, BUTTONFLAG_NONE);
			GameClient()->m_Tooltips.DoToolTip(&s_CommunityTooltipButtonId, &Label, pCommunity->Name());
		}
	}

	// copy info button
	{
		CUIRect Button;
		ServerInfo.HSplitBottom(20.0f, &ServerInfo, &Button);
		Button.VSplitRight(200.0f, &ServerInfo, &Button);
		static CButtonContainer s_CopyButton;
		if(DoButton_Menu(&s_CopyButton, Localize("Copy info"), 0, &Button))
		{
			char aInfo[256];
			str_format(
				aInfo,
				sizeof(aInfo),
				"%s\n"
				"Address: ddnet://%s\n"
				"My IGN: %s\n",
				CurrentServerInfo.m_aName,
				CurrentServerInfo.m_aAddress,
				Client()->PlayerName());
			Input()->SetClipboardText(aInfo);
		}
	}

	// favorite checkbox
	{
		CUIRect Button;
		TRISTATE IsFavorite = Favorites()->IsFavorite(CurrentServerInfo.m_aAddresses, CurrentServerInfo.m_NumAddresses);
		ServerInfo.HSplitBottom(20.0f, &ServerInfo, &Button);
		static int s_AddFavButton = 0;
		if(DoButton_CheckBox(&s_AddFavButton, Localize("Favorite"), IsFavorite != TRISTATE::NONE, &Button))
		{
			if(IsFavorite != TRISTATE::NONE)
				Favorites()->Remove(CurrentServerInfo.m_aAddresses, CurrentServerInfo.m_NumAddresses);
			else
				Favorites()->Add(CurrentServerInfo.m_aAddresses, CurrentServerInfo.m_NumAddresses);
		}
	}

	if(IngameGlass)
		TClientLiquidGlass::DrawIngameSurface(Graphics(), GameInfo, TClientLiquidGlass::ESurface::CARD, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(16.0f));
	else
		GameInfo.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	GameInfo.Margin(10.0f, &GameInfo);

	GameInfo.HSplitTop(FontSizeTitle, &Label, &GameInfo);
	GameInfo.HSplitTop(5.0f, nullptr, &GameInfo);
	Ui()->DoLabel(&Label, Localize("Game info"), FontSizeTitle, TEXTALIGN_ML);

	GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
	str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Game type"), CurrentServerInfo.m_aGameType);
	Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

	GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
	str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Map"), CurrentServerInfo.m_aMap);
	Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

	const auto *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	if(pGameInfoObj)
	{
		if(pGameInfoObj->m_ScoreLimit)
		{
			GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
			str_format(aBuf, sizeof(aBuf), "%s: %d", Localize("Score limit"), pGameInfoObj->m_ScoreLimit);
			Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);
		}

		if(pGameInfoObj->m_TimeLimit)
		{
			GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
			str_format(aBuf, sizeof(aBuf), Localize("Time limit: %d min"), pGameInfoObj->m_TimeLimit);
			Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);
		}

		if(pGameInfoObj->m_RoundCurrent && pGameInfoObj->m_RoundNum)
		{
			GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
			str_format(aBuf, sizeof(aBuf), Localize("Round %d/%d"), pGameInfoObj->m_RoundCurrent, pGameInfoObj->m_RoundNum);
			Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);
		}
	}

	if(GameClient()->m_GameInfo.m_DDRaceTeam)
	{
		const char *pTeamMode = nullptr;
		switch(Config()->m_SvTeam)
		{
		case SV_TEAM_FORBIDDEN:
			pTeamMode = Localize("forbidden", "Team status");
			break;
		case SV_TEAM_ALLOWED:
			if(g_Config.m_SvSoloServer)
				pTeamMode = Localize("solo", "Team status");
			else
				pTeamMode = Localize("allowed", "Team status");
			break;
		case SV_TEAM_MANDATORY:
			pTeamMode = Localize("required", "Team status");
			break;
		case SV_TEAM_FORCED_SOLO:
			pTeamMode = Localize("solo", "Team status");
			break;
		default:
			dbg_assert_failed("unknown team mode");
		}
		int MinTeamSize = GameClient()->MinTeamSize();
		int MaxTeamSize = GameClient()->MaxTeamSize();
		if((Config()->m_SvTeam == SV_TEAM_ALLOWED || Config()->m_SvTeam == SV_TEAM_MANDATORY) && (MinTeamSize != DefaultConfig::SvMinTeamSize || MaxTeamSize != DefaultConfig::SvMaxTeamSize))
		{
			if(MinTeamSize != DefaultConfig::SvMinTeamSize && MaxTeamSize != DefaultConfig::SvMaxTeamSize)
				str_format(aBuf, sizeof(aBuf), "%s: %s (%s %d, %s %d)", Localize("Teams"), pTeamMode, Localize("minimum", "Team size"), MinTeamSize, Localize("maximum", "Team size"), MaxTeamSize);
			else if(MinTeamSize != DefaultConfig::SvMinTeamSize)
				str_format(aBuf, sizeof(aBuf), "%s: %s (%s %d)", Localize("Teams"), pTeamMode, Localize("minimum", "Team size"), MinTeamSize);
			else
				str_format(aBuf, sizeof(aBuf), "%s: %s (%s %d)", Localize("Teams"), pTeamMode, Localize("maximum", "Team size"), MaxTeamSize);
		}
		else
			str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Teams"), pTeamMode);
		GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
		Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);
	}

	GameInfo.HSplitTop(FontSizeBody, &Label, &GameInfo);
	str_format(aBuf, sizeof(aBuf), "%s: %d/%d", Localize("Players"), GameClient()->m_Snap.m_NumPlayers, CurrentServerInfo.m_MaxClients);
	Ui()->DoLabel(&Label, aBuf, FontSizeBody, TEXTALIGN_ML);

	RenderServerInfoMotd(Motd);
}

void CMenus::RenderServerInfoMotd(CUIRect Motd)
{
	const float MotdFontSize = 16.0f;
	if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
		TClientLiquidGlass::DrawIngameSurface(Graphics(), Motd, TClientLiquidGlass::ESurface::CARD, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(16.0f));
	else
		Motd.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	Motd.Margin(10.0f, &Motd);

	CUIRect MotdHeader;
	Motd.HSplitTop(2.0f * MotdFontSize, &MotdHeader, &Motd);
	Motd.HSplitTop(5.0f, nullptr, &Motd);
	Ui()->DoLabel(&MotdHeader, Localize("MOTD"), 2.0f * MotdFontSize, TEXTALIGN_ML);

	if(!GameClient()->m_Motd.ServerMotd()[0])
		return;

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 5 * MotdFontSize;
	s_ScrollRegion.Begin(&Motd, &ScrollParams);

	if(!m_MotdTextContainerIndex.Valid() ||
		s_ServerInfoMotdCache.m_Mode != 2 ||
		s_ServerInfoMotdCache.m_UpdateTime == -1 ||
		s_ServerInfoMotdCache.m_UpdateTime != GameClient()->m_Motd.ServerMotdUpdateTime() ||
		std::abs(s_ServerInfoMotdCache.m_Width - Motd.w) > 1.0f ||
		std::abs(s_ServerInfoMotdCache.m_Font - MotdFontSize) > 0.05f ||
		s_ServerInfoMotdCache.m_TcFontSize != g_Config.m_TcFontSize)
	{
		CTextCursor Cursor;
		Cursor.m_FontSize = MotdFontSize;
		Cursor.m_LineWidth = Motd.w;
		TextRender()->RecreateTextContainer(m_MotdTextContainerIndex, &Cursor, GameClient()->m_Motd.ServerMotd());
		s_ServerInfoMotdCache = {2, GameClient()->m_Motd.ServerMotdUpdateTime(), Motd.w, MotdFontSize, g_Config.m_TcFontSize, Cursor.Height()};
	}

	CUIRect MotdTextArea;
	Motd.HSplitTop(s_ServerInfoMotdCache.m_Height, &MotdTextArea, &Motd);
	s_ScrollRegion.AddRect(MotdTextArea);

	if(m_MotdTextContainerIndex.Valid())
		TextRender()->RenderTextContainer(m_MotdTextContainerIndex, TextRender()->DefaultTextColor(), TextRender()->DefaultTextOutlineColor(), MotdTextArea.x, MotdTextArea.y);

	s_ScrollRegion.End();
}

bool CMenus::RenderServerControlServer(CUIRect MainView, bool UpdateScroll)
{
	CUIRect List = MainView;
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	int NumVoteOptions = 0;
	int aIndices[MAX_VOTE_OPTIONS];
	int Selected = -1;
	int TotalShown = 0;

	int i = 0;
	for(const CVoteOptionClient *pOption = GameClient()->m_Voting.FirstOption(); pOption; pOption = pOption->m_pNext, i++)
	{
		if(!m_FilterInput.IsEmpty() && !str_utf8_find_nocase(pOption->m_aDescription, m_FilterInput.GetString()))
			continue;
		if(i == m_CallvoteSelectedOption)
			Selected = TotalShown;
		TotalShown++;
	}

	static CListBox s_ListBox;
	if(IngameGlass)
	{
		using TClientLiquidGlass::Px;
		s_ListBox.SetDrawDefaultHighlight(false);
		s_ListBox.DoAutoSpacing(Px(2.0f));
		s_ListBox.DoStart(Px(32.0f), TotalShown, 1, 3, Selected, &List, false);

		i = 0;
		for(const CVoteOptionClient *pOption = GameClient()->m_Voting.FirstOption(); pOption; pOption = pOption->m_pNext, i++)
		{
			if(!m_FilterInput.IsEmpty() && !str_utf8_find_nocase(pOption->m_aDescription, m_FilterInput.GetString()))
				continue;
			aIndices[NumVoteOptions] = i;
			NumVoteOptions++;

			const CListboxItem Item = s_ListBox.DoNextItem(pOption);
			if(!Item.m_Visible)
				continue;

			CUIRect Row = Item.m_Rect;
			Row.VMargin(Px(2.0f), &Row);
			const bool IsSelected = Item.m_Selected;
			const bool IsHot = Ui()->HotItem() == pOption;
			if(IsSelected)
			{
				const ColorRGBA Acc = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, Row.x, Row.y);
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), Row,
					Acc.WithAlpha(0.22f),
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.28f),
					IGraphics::CORNER_ALL, Px(10.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			}
			else if(IsHot)
			{
				Row.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.075f), IGraphics::CORNER_ALL, Px(10.0f));
			}

			CUIRect Label = Row;
			Label.VMargin(Px(12.0f), &Label);
			TextRender()->TextColor(IsSelected ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.88f));
			SLabelProperties Props;
			Props.m_MaxWidth = Label.w;
			Props.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&Label, pOption->m_aDescription, Px(12.5f), TEXTALIGN_ML, Props);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		Selected = s_ListBox.DoEnd();
		if(TotalShown == 0 && !GameClient()->m_Voting.IsReceivingOptions())
		{
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.56f));
			Ui()->DoLabel(&MainView, TCLocalize("No matching vote options"), Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		if(UpdateScroll)
			s_ListBox.ScrollToSelected();
		m_CallvoteSelectedOption = Selected != -1 ? aIndices[Selected] : -1;
		return s_ListBox.WasItemActivated();
	}

	s_ListBox.SetDrawDefaultHighlight(true);
	s_ListBox.DoAutoSpacing(0.0f);
	s_ListBox.DoStart(19.0f, TotalShown, 1, 3, Selected, &List);

	i = 0;
	for(const CVoteOptionClient *pOption = GameClient()->m_Voting.FirstOption(); pOption; pOption = pOption->m_pNext, i++)
	{
		if(!m_FilterInput.IsEmpty() && !str_utf8_find_nocase(pOption->m_aDescription, m_FilterInput.GetString()))
			continue;
		aIndices[NumVoteOptions] = i;
		NumVoteOptions++;

		const CListboxItem Item = s_ListBox.DoNextItem(pOption);
		if(!Item.m_Visible)
			continue;

		CUIRect Label;
		Item.m_Rect.VMargin(2.0f, &Label);
		Ui()->DoLabel(&Label, pOption->m_aDescription, 13.0f, TEXTALIGN_ML);
	}

	Selected = s_ListBox.DoEnd();
	if(UpdateScroll)
		s_ListBox.ScrollToSelected();
	m_CallvoteSelectedOption = Selected != -1 ? aIndices[Selected] : -1;
	return s_ListBox.WasItemActivated();
}

bool CMenus::RenderServerControlKick(CUIRect MainView, bool FilterSpectators, bool UpdateScroll)
{
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	int NumOptions = 0;
	int Selected = -1;
	int aPlayerIds[MAX_CLIENTS];
	for(const auto &pInfoByName : GameClient()->m_Snap.m_apInfoByName)
	{
		if(!pInfoByName)
			continue;

		int Index = pInfoByName->m_ClientId;
		if(Index == GameClient()->m_Snap.m_LocalClientId || (FilterSpectators && pInfoByName->m_Team == TEAM_SPECTATORS))
			continue;

		const char *pDisplayName = GameClient()->StreamerName(Index);
		if(!str_utf8_find_nocase(pDisplayName, m_FilterInput.GetString()))
			continue;

		if(m_CallvoteSelectedPlayer == Index)
			Selected = NumOptions;
		aPlayerIds[NumOptions] = Index;
		NumOptions++;
	}

	static CListBox s_ListBox;
	if(IngameGlass)
	{
		using TClientLiquidGlass::Px;
		s_ListBox.SetDrawDefaultHighlight(false);
		s_ListBox.DoAutoSpacing(Px(2.0f));
		s_ListBox.DoStart(Px(36.0f), NumOptions, 1, 3, Selected, &MainView, false);

		for(int i = 0; i < NumOptions; i++)
		{
			const int ClientId = aPlayerIds[i];
			const CListboxItem Item = s_ListBox.DoNextItem(&aPlayerIds[i]);
			if(!Item.m_Visible)
				continue;

			CUIRect Row = Item.m_Rect;
			Row.VMargin(Px(2.0f), &Row);
			const bool IsSelected = Item.m_Selected;
			const bool IsHot = Ui()->HotItem() == &aPlayerIds[i];
			if(IsSelected)
			{
				const ColorRGBA Acc = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, Row.x, Row.y);
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), Row,
					Acc.WithAlpha(0.22f),
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.28f),
					IGraphics::CORNER_ALL, Px(10.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			}
			else if(IsHot)
			{
				Row.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.075f), IGraphics::CORNER_ALL, Px(10.0f));
			}

			CUIRect Inner = Row;
			Inner.VMargin(Px(10.0f), &Inner);
			CUIRect TeeRect, Label;
			Inner.VSplitLeft(Px(26.0f), &TeeRect, &Label);
			Label.VSplitLeft(Px(6.0f), nullptr, &Label);

			CTeeRenderInfo TeeInfo = GameClient()->m_aClients[ClientId].m_RenderInfo;
			TeeInfo.m_Size = Px(23.0f);
			const CAnimState *pIdleState = CAnimState::GetIdle();
			vec2 OffsetToMid;
			CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
			vec2 TeeRenderPos(TeeRect.x + TeeRect.w * 0.5f, TeeRect.y + TeeRect.h * 0.5f + OffsetToMid.y);
			RenderTools()->RenderTee(pIdleState, &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);

			if(GameClient()->m_aClients[ClientId].m_Friend)
			{
				const char *pFriendTag = TCLocalize("Friend");
				const float TagW = TextRender()->TextWidth(Px(10.0f), pFriendTag) + Px(14.0f);
				CUIRect TagSlot, TagPill;
				Label.VSplitRight(TagW, &Label, &TagSlot);
				Label.VSplitRight(Px(8.0f), &Label, nullptr);
				TagPill = TagSlot;
				TagPill.HMargin(std::max(0.0f, (TagSlot.h - Px(19.0f)) * 0.5f), &TagPill);
				TagPill.Draw(ColorRGBA(0.204f, 0.780f, 0.349f, 0.20f), IGraphics::CORNER_ALL, TagPill.h * 0.5f);
				TextRender()->TextColor(ColorRGBA(0.525f, 0.937f, 0.675f, 0.96f));
				Ui()->DoLabel(&TagPill, pFriendTag, Px(10.0f), TEXTALIGN_MC);
			}

			TextRender()->TextColor(IsSelected ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.90f));
			SLabelProperties Props;
			Props.m_MaxWidth = Label.w;
			Props.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&Label, GameClient()->StreamerName(ClientId), Px(13.0f), TEXTALIGN_ML, Props);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		Selected = s_ListBox.DoEnd();
		if(NumOptions == 0)
		{
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.56f));
			Ui()->DoLabel(&MainView, TCLocalize("No matching vote options"), Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		if(UpdateScroll)
			s_ListBox.ScrollToSelected();
		m_CallvoteSelectedPlayer = Selected != -1 ? aPlayerIds[Selected] : -1;
		return s_ListBox.WasItemActivated();
	}

	s_ListBox.SetDrawDefaultHighlight(true);
	s_ListBox.DoAutoSpacing(0.0f);
	s_ListBox.DoStart(24.0f, NumOptions, 1, 3, Selected, &MainView);

	for(int i = 0; i < NumOptions; i++)
	{
		const CListboxItem Item = s_ListBox.DoNextItem(&aPlayerIds[i]);
		if(!Item.m_Visible)
			continue;

		CUIRect TeeRect, Label;
		Item.m_Rect.VSplitLeft(Item.m_Rect.h, &TeeRect, &Label);

		CTeeRenderInfo TeeInfo = GameClient()->m_aClients[aPlayerIds[i]].m_RenderInfo;
		TeeInfo.m_Size = TeeRect.h;

		const CAnimState *pIdleState = CAnimState::GetIdle();
		vec2 OffsetToMid;
		CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
		vec2 TeeRenderPos(TeeRect.x + TeeInfo.m_Size / 2, TeeRect.y + TeeInfo.m_Size / 2 + OffsetToMid.y);

		RenderTools()->RenderTee(pIdleState, &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);

		Ui()->DoLabel(&Label, GameClient()->StreamerName(aPlayerIds[i]), 16.0f, TEXTALIGN_ML);
	}

	Selected = s_ListBox.DoEnd();
	if(UpdateScroll)
		s_ListBox.ScrollToSelected();
	m_CallvoteSelectedPlayer = Selected != -1 ? aPlayerIds[Selected] : -1;
	return s_ListBox.WasItemActivated();
}

void CMenus::RenderServerControl(CUIRect MainView)
{
	enum class EServerControlTab
	{
		SETTINGS,
		KICKVOTE,
		SPECVOTE,
	};
	static EServerControlTab s_ControlPage = EServerControlTab::SETTINGS;

	const auto ExecuteSelectedVote = [&](bool ForceVote) {
		if(s_ControlPage == EServerControlTab::SETTINGS)
		{
			if(ForceVote || (0 <= m_CallvoteSelectedOption && m_CallvoteSelectedOption < GameClient()->m_Voting.NumOptions()))
			{
				GameClient()->m_Voting.CallvoteOption(m_CallvoteSelectedOption, m_CallvoteReasonInput.GetString(), ForceVote);
				if(!ForceVote && g_Config.m_UiCloseWindowAfterChangingSetting)
					SetActive(false);
			}
		}
		else if(s_ControlPage == EServerControlTab::KICKVOTE)
		{
			if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
				GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
			{
				GameClient()->m_Voting.CallvoteKick(m_CallvoteSelectedPlayer, m_CallvoteReasonInput.GetString(), ForceVote);
				SetActive(false);
			}
		}
		else if(s_ControlPage == EServerControlTab::SPECVOTE)
		{
			if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
				GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
			{
				GameClient()->m_Voting.CallvoteSpectate(m_CallvoteSelectedPlayer, m_CallvoteReasonInput.GetString(), ForceVote);
				SetActive(false);
			}
		}
		m_CallvoteReasonInput.Clear();
	};

	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(IngameGlass)
	{
		using TClientLiquidGlass::Px;
		TClientLiquidGlass::DrawIngameSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, Px(22.0f));
		MainView.Margin(Px(16.0f), &MainView);

		CUIRect RconExtension;
		if(Client()->RconAuthed())
		{
			MainView.HSplitBottom(Px(86.0f), &MainView, &RconExtension);
			MainView.HSplitBottom(Px(10.0f), &MainView, nullptr);
		}

		// 顶部：分类分段胶囊 + 右侧搜索框
		CUIRect BrowserBar, QuickSearch;
		MainView.HSplitTop(Px(34.0f), &BrowserBar, &MainView);
		MainView.HSplitTop(Px(10.0f), nullptr, &MainView);

		const float SearchW = std::min(Px(240.0f), BrowserBar.w * 0.36f);
		BrowserBar.VSplitRight(SearchW, &BrowserBar, &QuickSearch);
		BrowserBar.VSplitRight(Px(10.0f), &BrowserBar, nullptr);
		QuickSearch.HMargin(Px(1.0f), &QuickSearch);

		const char *apTabNames[3] = {
			Localize("Change settings"),
			Localize("Kick player"),
			Localize("Move player to spectators"),
		};
		const EServerControlTab aTabValues[3] = {
			EServerControlTab::SETTINGS,
			EServerControlTab::KICKVOTE,
			EServerControlTab::SPECVOTE,
		};
		const float SegFont = Px(12.0f);
		float aSegW[3];
		float TotalSegW = Px(6.0f);
		for(int i = 0; i < 3; ++i)
		{
			aSegW[i] = TextRender()->TextWidth(SegFont, apTabNames[i]) + Px(24.0f);
			TotalSegW += aSegW[i];
		}
		CUIRect SegPill = BrowserBar;
		if(TotalSegW < SegPill.w)
			SegPill.w = TotalSegW;
		else if(TotalSegW > SegPill.w && TotalSegW > Px(6.0f))
		{
			const float Scale = (SegPill.w - Px(6.0f)) / std::max(1.0f, TotalSegW - Px(6.0f));
			for(int i = 0; i < 3; ++i)
				aSegW[i] *= Scale;
		}
		TClientLiquidGlass::DrawSegPill(Graphics(), SegPill);
		CUIRect SegInner = SegPill;
		SegInner.Margin(Px(3.0f), &SegInner);

		CUIRect aSegRects[3];
		int ActiveTabIdx = 0;
		for(int i = 0; i < 3; ++i)
		{
			if(i < 2)
				SegInner.VSplitLeft(aSegW[i], &aSegRects[i], &SegInner);
			else
				aSegRects[i] = SegInner;
			if(s_ControlPage == aTabValues[i])
				ActiveTabIdx = i;
		}
		{
			static TClientLiquidGlass::SLensAnimator s_VoteTabLens;
			bool Stretching = false;
			const CUIRect Lens = s_VoteTabLens.Sample(ActiveTabIdx, aSegRects[ActiveTabIdx], &Stretching);
			TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
		}
		static CButtonContainer s_aGlassVoteTabs[3];
		for(int i = 0; i < 3; ++i)
		{
			const bool Sel = ActiveTabIdx == i;
			if(Ui()->DoButtonLogic(&s_aGlassVoteTabs[i], Sel, &aSegRects[i], BUTTONFLAG_LEFT))
				s_ControlPage = aTabValues[i];
			if(!Sel && Ui()->HotItem() == &s_aGlassVoteTabs[i])
				aSegRects[i].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, aSegRects[i].h * 0.5f);
			TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.76f));
			SLabelProperties Props;
			Props.m_MaxWidth = aSegRects[i].w - Px(8.0f);
			Props.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&aSegRects[i], apTabNames[i], SegFont, TEXTALIGN_MC, Props);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		if(m_ControlPageOpening)
		{
			m_ControlPageOpening = false;
			Ui()->SetActiveItem(&m_FilterInput);
			m_FilterInput.SelectAll();
		}
		const bool Searching = Ui()->DoEditBox_Search(&m_FilterInput, &QuickSearch, Px(12.0f), !Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive());

		// 预留底部已选状态与主发起按钮条
		CUIRect BottomBar;
		MainView.HSplitBottom(Px(36.0f), &MainView, &BottomBar);
		MainView.HSplitBottom(Px(10.0f), &MainView, nullptr);

		// 中间玻璃卡片投票列表
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), MainView);
		CUIRect ListInner = MainView;
		ListInner.Margin(Px(6.0f), &ListInner);

		bool Call = false;
		if(s_ControlPage == EServerControlTab::SETTINGS)
			Call = RenderServerControlServer(ListInner, Searching);
		else if(s_ControlPage == EServerControlTab::KICKVOTE)
			Call = RenderServerControlKick(ListInner, false, Searching);
		else if(s_ControlPage == EServerControlTab::SPECVOTE)
			Call = RenderServerControlKick(ListInner, true, Searching);

		// 解析当前选中项标题
		const char *pSelectedDesc = nullptr;
		if(s_ControlPage == EServerControlTab::SETTINGS)
		{
			if(0 <= m_CallvoteSelectedOption && m_CallvoteSelectedOption < GameClient()->m_Voting.NumOptions())
			{
				int Idx = 0;
				for(const CVoteOptionClient *pOption = GameClient()->m_Voting.FirstOption(); pOption; pOption = pOption->m_pNext, ++Idx)
				{
					if(Idx == m_CallvoteSelectedOption)
					{
						pSelectedDesc = pOption->m_aDescription;
						break;
					}
				}
			}
		}
		else if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
			GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
		{
			pSelectedDesc = GameClient()->StreamerName(m_CallvoteSelectedPlayer);
		}
		const bool HasValidSelection = pSelectedDesc != nullptr && pSelectedDesc[0] != '\0';

		// 右侧“发起此投票”主按钮 + 理由输入框 + 左侧“已选：…”提示
		const char *pCallText = TCLocalize("Call this vote");
		const float CallBtnW = std::max(Px(116.0f), TextRender()->TextWidth(Px(12.5f), pCallText) + Px(30.0f));
		CUIRect CallBtn, ReasonBox;
		BottomBar.VSplitRight(CallBtnW, &BottomBar, &CallBtn);
		BottomBar.VSplitRight(Px(10.0f), &BottomBar, nullptr);
		BottomBar.VSplitRight(std::min(Px(190.0f), BottomBar.w * 0.44f), &BottomBar, &ReasonBox);
		BottomBar.VSplitRight(Px(12.0f), &BottomBar, nullptr);

		ReasonBox.HMargin(Px(2.0f), &ReasonBox);
		if(Input()->KeyPress(KEY_R) && Input()->ModifierIsPressed())
		{
			Ui()->SetActiveItem(&m_CallvoteReasonInput);
			m_CallvoteReasonInput.SelectAll();
		}
		m_CallvoteReasonInput.SetEmptyText(Localize("Reason:"));
		Ui()->DoEditBox(&m_CallvoteReasonInput, &ReasonBox, Px(12.0f));

		static CButtonContainer s_GlassCallVoteBtn;
		{
			const bool Hot = HasValidSelection && (Ui()->HotItem() == &s_GlassCallVoteBtn || Ui()->CheckActiveItem(&s_GlassCallVoteBtn));
			const CUIRect DrawCall = HasValidSelection ? TClientLiquidGlass::ScaleRectCenter(CallBtn, TClientLiquidGlass::SamplePressScale(&s_GlassCallVoteBtn, Ui()->CheckActiveItem(&s_GlassCallVoteBtn), Hot)) : CallBtn;
				if(HasValidSelection)
				{
					TClientLiquidGlass::DrawAccent(Graphics(), DrawCall, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, DrawCall.h * 0.5f);
					TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.98f));
				}
			else
			{
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), DrawCall,
					ColorRGBA(0.502f, 0.525f, 0.588f, 0.14f),
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f),
					IGraphics::CORNER_ALL, DrawCall.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.42f));
			}
			Ui()->DoLabel(&DrawCall, pCallText, Px(12.5f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if((HasValidSelection && Ui()->DoButtonLogic(&s_GlassCallVoteBtn, 0, &CallBtn, BUTTONFLAG_LEFT)) || Call)
				ExecuteSelectedVote(false);
		}

		if(s_ControlPage == EServerControlTab::SETTINGS && GameClient()->m_Voting.IsReceivingOptions())
		{
			CUIRect Spinner, LoadingLabel;
			BottomBar.VSplitLeft(Px(18.0f), &Spinner, &LoadingLabel);
			LoadingLabel.VSplitLeft(Px(6.0f), nullptr, &LoadingLabel);
			Ui()->RenderProgressSpinner(Spinner.Center(), Px(7.0f));
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.72f));
			Ui()->DoLabel(&LoadingLabel, Localize("Loading…"), Px(12.0f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		else
		{
			char aHint[256];
			if(HasValidSelection)
				str_format(aHint, sizeof(aHint), "%s %s", TCLocalize("Selected:"), pSelectedDesc);
			else
				str_copy(aHint, TCLocalize("Select an item to call vote"));
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, HasValidSelection ? 0.78f : 0.50f));
			SLabelProperties HintProps;
			HintProps.m_MaxWidth = BottomBar.w;
			HintProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&BottomBar, aHint, Px(12.0f), TEXTALIGN_ML, HintProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		if(Client()->RconAuthed())
		{
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), RconExtension);
			RconExtension.Margin(Px(8.0f), &RconExtension);
			CUIRect RconRow0, Button;
			RconExtension.HSplitTop(Px(24.0f), &RconRow0, &RconExtension);
			RconExtension.HSplitTop(Px(4.0f), nullptr, &RconExtension);

			RconRow0.VSplitLeft(Px(110.0f), &Button, &RconRow0);
			static CButtonContainer s_GlassForceVoteBtn;
			if(DoButton_Menu(&s_GlassForceVoteBtn, Localize("Force vote"), 0, &Button))
				ExecuteSelectedVote(true);

			if(s_ControlPage == EServerControlTab::SETTINGS)
			{
				RconRow0.VSplitRight(Px(110.0f), &RconRow0, &Button);
				static CButtonContainer s_GlassRemoveVoteBtn;
				if(DoButton_Menu(&s_GlassRemoveVoteBtn, Localize("Remove"), 0, &Button))
					GameClient()->m_Voting.RemovevoteOption(m_CallvoteSelectedOption);

				CUIRect RconHeaderRow, RconInputRow, DescRect, CmdRect;
				RconExtension.HSplitTop(Px(18.0f), &RconHeaderRow, &RconInputRow);
				RconHeaderRow.VSplitLeft(Px(220.0f), &DescRect, &CmdRect);
				CmdRect.VSplitLeft(Px(12.0f), nullptr, &CmdRect);
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.68f));
				Ui()->DoLabel(&DescRect, Localize("Vote description:"), Px(11.0f), TEXTALIGN_ML);
				Ui()->DoLabel(&CmdRect, Localize("Vote command:"), Px(11.0f), TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				static CLineInputBuffered<VOTE_DESC_LENGTH> s_GlassVoteDescInput;
				static CLineInputBuffered<VOTE_CMD_LENGTH> s_GlassVoteCmdInput;
				RconInputRow.VSplitRight(Px(110.0f), &RconInputRow, &Button);
				RconInputRow.VSplitRight(Px(10.0f), &RconInputRow, nullptr);
				static CButtonContainer s_GlassAddVoteBtn;
				if(DoButton_Menu(&s_GlassAddVoteBtn, Localize("Add"), 0, &Button))
				{
					if(!s_GlassVoteDescInput.IsEmpty() && !s_GlassVoteCmdInput.IsEmpty())
						GameClient()->m_Voting.AddvoteOption(s_GlassVoteDescInput.GetString(), s_GlassVoteCmdInput.GetString());
				}

				RconInputRow.VSplitLeft(Px(220.0f), &DescRect, &CmdRect);
				CmdRect.VSplitLeft(Px(12.0f), nullptr, &CmdRect);
				Ui()->DoEditBox(&s_GlassVoteDescInput, &DescRect, Px(12.0f));
				Ui()->DoEditBox(&s_GlassVoteCmdInput, &CmdRect, Px(12.0f));
			}
		}
		return;
	}

	// render background
	CUIRect Bottom, RconExtension, TabBar, Button;
	MainView.HSplitTop(20.0f, &Bottom, &MainView);
	Bottom.Draw(ms_ColorTabbarActive, IGraphics::CORNER_NONE, 0.0f);
	MainView.HSplitTop(20.0f, &TabBar, &MainView);
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
	MainView.Margin(10.0f, &MainView);

	if(Client()->RconAuthed())
		MainView.HSplitBottom(90.0f, &MainView, &RconExtension);

	// tab bar
	TabBar.VSplitLeft(TabBar.w / 3, &Button, &TabBar);
	static CButtonContainer s_Button0;
	if(DoButton_MenuTab(&s_Button0, Localize("Change settings"), s_ControlPage == EServerControlTab::SETTINGS, &Button, IGraphics::CORNER_NONE))
		s_ControlPage = EServerControlTab::SETTINGS;

	TabBar.VSplitMid(&Button, &TabBar);
	static CButtonContainer s_Button1;
	if(DoButton_MenuTab(&s_Button1, Localize("Kick player"), s_ControlPage == EServerControlTab::KICKVOTE, &Button, IGraphics::CORNER_NONE))
		s_ControlPage = EServerControlTab::KICKVOTE;

	static CButtonContainer s_Button2;
	if(DoButton_MenuTab(&s_Button2, Localize("Move player to spectators"), s_ControlPage == EServerControlTab::SPECVOTE, &TabBar, IGraphics::CORNER_NONE))
		s_ControlPage = EServerControlTab::SPECVOTE;

	// render page
	MainView.HSplitBottom(ms_ButtonHeight + 5 * 2, &MainView, &Bottom);
	Bottom.HMargin(5.0f, &Bottom);
	Bottom.HSplitTop(5.0f, nullptr, &Bottom);

	// render quick search
	CUIRect QuickSearch;
	Bottom.VSplitLeft(5.0f, nullptr, &Bottom);
	Bottom.VSplitLeft(250.0f, &QuickSearch, &Bottom);
	if(m_ControlPageOpening)
	{
		m_ControlPageOpening = false;
		Ui()->SetActiveItem(&m_FilterInput);
		m_FilterInput.SelectAll();
	}
	bool Searching = Ui()->DoEditBox_Search(&m_FilterInput, &QuickSearch, 14.0f, !Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive());

	// vote menu
	bool Call = false;
	if(s_ControlPage == EServerControlTab::SETTINGS)
		Call = RenderServerControlServer(MainView, Searching);
	else if(s_ControlPage == EServerControlTab::KICKVOTE)
		Call = RenderServerControlKick(MainView, false, Searching);
	else if(s_ControlPage == EServerControlTab::SPECVOTE)
		Call = RenderServerControlKick(MainView, true, Searching);

	// call vote
	Bottom.VSplitRight(10.0f, &Bottom, nullptr);
	Bottom.VSplitRight(120.0f, &Bottom, &Button);

	static CButtonContainer s_CallVoteButton;
	if(DoButton_Menu(&s_CallVoteButton, Localize("Call vote"), 0, &Button) || Call)
	{
		if(s_ControlPage == EServerControlTab::SETTINGS)
		{
			if(0 <= m_CallvoteSelectedOption && m_CallvoteSelectedOption < GameClient()->m_Voting.NumOptions())
			{
				GameClient()->m_Voting.CallvoteOption(m_CallvoteSelectedOption, m_CallvoteReasonInput.GetString());
				if(g_Config.m_UiCloseWindowAfterChangingSetting)
					SetActive(false);
			}
		}
		else if(s_ControlPage == EServerControlTab::KICKVOTE)
		{
			if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
				GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
			{
				GameClient()->m_Voting.CallvoteKick(m_CallvoteSelectedPlayer, m_CallvoteReasonInput.GetString());
				SetActive(false);
			}
		}
		else if(s_ControlPage == EServerControlTab::SPECVOTE)
		{
			if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
				GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
			{
				GameClient()->m_Voting.CallvoteSpectate(m_CallvoteSelectedPlayer, m_CallvoteReasonInput.GetString());
				SetActive(false);
			}
		}
		m_CallvoteReasonInput.Clear();
	}

	// render kick reason
	CUIRect Reason;
	Bottom.VSplitRight(20.0f, &Bottom, nullptr);
	Bottom.VSplitRight(200.0f, &Bottom, &Reason);
	const char *pLabel = Localize("Reason:");
	Ui()->DoLabel(&Reason, pLabel, 14.0f, TEXTALIGN_ML);
	float w = TextRender()->TextWidth(14.0f, pLabel, -1, -1.0f);
	Reason.VSplitLeft(w + 10.0f, nullptr, &Reason);
	if(Input()->KeyPress(KEY_R) && Input()->ModifierIsPressed())
	{
		Ui()->SetActiveItem(&m_CallvoteReasonInput);
		m_CallvoteReasonInput.SelectAll();
	}
	Ui()->DoEditBox(&m_CallvoteReasonInput, &Reason, 14.0f);

	// vote option loading indicator
	if(s_ControlPage == EServerControlTab::SETTINGS && GameClient()->m_Voting.IsReceivingOptions())
	{
		CUIRect Spinner, LoadingLabel;
		Bottom.VSplitLeft(20.0f, nullptr, &Bottom);
		Bottom.VSplitLeft(16.0f, &Spinner, &Bottom);
		Bottom.VSplitLeft(5.0f, nullptr, &Bottom);
		Bottom.VSplitRight(10.0f, &LoadingLabel, nullptr);
		Ui()->RenderProgressSpinner(Spinner.Center(), 8.0f);
		Ui()->DoLabel(&LoadingLabel, Localize("Loading…"), 14.0f, TEXTALIGN_ML);
	}

	// extended features (only available when authed in rcon)
	if(Client()->RconAuthed())
	{
		// background
		RconExtension.HSplitTop(10.0f, nullptr, &RconExtension);
		RconExtension.HSplitTop(20.0f, &Bottom, &RconExtension);
		RconExtension.HSplitTop(5.0f, nullptr, &RconExtension);

		// force vote
		Bottom.VSplitLeft(5.0f, nullptr, &Bottom);
		Bottom.VSplitLeft(120.0f, &Button, &Bottom);

		static CButtonContainer s_ForceVoteButton;
		if(DoButton_Menu(&s_ForceVoteButton, Localize("Force vote"), 0, &Button))
		{
			if(s_ControlPage == EServerControlTab::SETTINGS)
			{
				GameClient()->m_Voting.CallvoteOption(m_CallvoteSelectedOption, m_CallvoteReasonInput.GetString(), true);
			}
			else if(s_ControlPage == EServerControlTab::KICKVOTE)
			{
				if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
					GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
				{
					GameClient()->m_Voting.CallvoteKick(m_CallvoteSelectedPlayer, m_CallvoteReasonInput.GetString(), true);
					SetActive(false);
				}
			}
			else if(s_ControlPage == EServerControlTab::SPECVOTE)
			{
				if(m_CallvoteSelectedPlayer >= 0 && m_CallvoteSelectedPlayer < MAX_CLIENTS &&
					GameClient()->m_Snap.m_apPlayerInfos[m_CallvoteSelectedPlayer])
				{
					GameClient()->m_Voting.CallvoteSpectate(m_CallvoteSelectedPlayer, m_CallvoteReasonInput.GetString(), true);
					SetActive(false);
				}
			}
			m_CallvoteReasonInput.Clear();
		}

		if(s_ControlPage == EServerControlTab::SETTINGS)
		{
			// remove vote
			Bottom.VSplitRight(10.0f, &Bottom, nullptr);
			Bottom.VSplitRight(120.0f, nullptr, &Button);
			static CButtonContainer s_RemoveVoteButton;
			if(DoButton_Menu(&s_RemoveVoteButton, Localize("Remove"), 0, &Button))
				GameClient()->m_Voting.RemovevoteOption(m_CallvoteSelectedOption);

			// add vote
			RconExtension.HSplitTop(20.0f, &Bottom, &RconExtension);
			Bottom.VSplitLeft(5.0f, nullptr, &Bottom);
			Bottom.VSplitLeft(250.0f, &Button, &Bottom);
			Ui()->DoLabel(&Button, Localize("Vote description:"), 14.0f, TEXTALIGN_ML);

			Bottom.VSplitLeft(20.0f, nullptr, &Button);
			Ui()->DoLabel(&Button, Localize("Vote command:"), 14.0f, TEXTALIGN_ML);

			static CLineInputBuffered<VOTE_DESC_LENGTH> s_VoteDescriptionInput;
			static CLineInputBuffered<VOTE_CMD_LENGTH> s_VoteCommandInput;
			RconExtension.HSplitTop(20.0f, &Bottom, &RconExtension);
			Bottom.VSplitRight(10.0f, &Bottom, nullptr);
			Bottom.VSplitRight(120.0f, &Bottom, &Button);
			static CButtonContainer s_AddVoteButton;
			if(DoButton_Menu(&s_AddVoteButton, Localize("Add"), 0, &Button))
				if(!s_VoteDescriptionInput.IsEmpty() && !s_VoteCommandInput.IsEmpty())
					GameClient()->m_Voting.AddvoteOption(s_VoteDescriptionInput.GetString(), s_VoteCommandInput.GetString());

			Bottom.VSplitLeft(5.0f, nullptr, &Bottom);
			Bottom.VSplitLeft(250.0f, &Button, &Bottom);
			Ui()->DoEditBox(&s_VoteDescriptionInput, &Button, 14.0f);

			Bottom.VMargin(20.0f, &Button);
			Ui()->DoEditBox(&s_VoteCommandInput, &Button, 14.0f);
		}
	}
}

void CMenus::RenderInGameNetwork(CUIRect MainView)
{
	if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		RenderServerbrowser(MainView);
		return;
	}
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);

	CUIRect TabBar, Button;
	MainView.HSplitTop(24.0f, &TabBar, &MainView);

	int NewPage = g_Config.m_UiPage;

	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);

	TabBar.VSplitLeft(75.0f, &Button, &TabBar);
	static CButtonContainer s_InternetButton;
	if(DoButton_MenuTab(&s_InternetButton, FontIcon::EARTH_AMERICAS, g_Config.m_UiPage == PAGE_INTERNET, &Button, IGraphics::CORNER_NONE))
	{
		NewPage = PAGE_INTERNET;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_InternetButton, &Button, Localize("Internet"));

	TabBar.VSplitLeft(75.0f, &Button, &TabBar);
	static CButtonContainer s_LanButton;
	if(DoButton_MenuTab(&s_LanButton, FontIcon::NETWORK_WIRED, g_Config.m_UiPage == PAGE_LAN, &Button, IGraphics::CORNER_NONE))
	{
		NewPage = PAGE_LAN;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_LanButton, &Button, Localize("LAN"));

	TabBar.VSplitLeft(75.0f, &Button, &TabBar);
	static CButtonContainer s_FavoritesButton;
	if(DoButton_MenuTab(&s_FavoritesButton, FontIcon::STAR, g_Config.m_UiPage == PAGE_FAVORITES, &Button, IGraphics::CORNER_NONE))
	{
		NewPage = PAGE_FAVORITES;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_FavoritesButton, &Button, Localize("Favorites"));

	const int MaxPage = PAGE_FAVORITES + ServerBrowser()->FavoriteCommunities().size();
	if(
		!Ui()->IsPopupOpen() &&
		CLineInput::GetActiveInput() == nullptr &&
		(g_Config.m_UiPage >= PAGE_INTERNET && g_Config.m_UiPage <= MaxPage) &&
		(m_MenuPage >= PAGE_INTERNET && m_MenuPage <= PAGE_FAVORITE_COMMUNITY_5))
	{
		if(Input()->KeyPress(KEY_RIGHT))
		{
			NewPage = g_Config.m_UiPage + 1;
			if(NewPage > MaxPage)
				NewPage = PAGE_INTERNET;
		}
		if(Input()->KeyPress(KEY_LEFT))
		{
			NewPage = g_Config.m_UiPage - 1;
			if(NewPage < PAGE_INTERNET)
				NewPage = MaxPage;
		}
	}

	size_t FavoriteCommunityIndex = 0;
	static CButtonContainer s_aFavoriteCommunityButtons[5];
	static_assert(std::size(s_aFavoriteCommunityButtons) == (size_t)PAGE_FAVORITE_COMMUNITY_5 - PAGE_FAVORITE_COMMUNITY_1 + 1);
	for(const CCommunity *pCommunity : ServerBrowser()->FavoriteCommunities())
	{
		TabBar.VSplitLeft(75.0f, &Button, &TabBar);
		const int Page = PAGE_FAVORITE_COMMUNITY_1 + FavoriteCommunityIndex;
		if(DoButton_MenuTab(&s_aFavoriteCommunityButtons[FavoriteCommunityIndex], FontIcon::ELLIPSIS, g_Config.m_UiPage == Page, &Button, IGraphics::CORNER_NONE, nullptr, nullptr, nullptr, nullptr, 10.0f, m_CommunityIcons.Find(pCommunity->Id())))
		{
			NewPage = Page;
		}
		GameClient()->m_Tooltips.DoToolTip(&s_aFavoriteCommunityButtons[FavoriteCommunityIndex], &Button, pCommunity->Name());

		++FavoriteCommunityIndex;
		if(FavoriteCommunityIndex >= std::size(s_aFavoriteCommunityButtons))
			break;
	}

	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

	if(NewPage != g_Config.m_UiPage)
	{
		SetMenuPage(NewPage);
	}

	RenderServerbrowser(MainView);
}

// ghost stuff
int CMenus::GhostlistFetchCallback(const CFsFileInfo *pInfo, int IsDir, int StorageType, void *pUser)
{
	CMenus *pSelf = (CMenus *)pUser;
	const char *pMap = pSelf->GameClient()->Map()->BaseName();
	if(IsDir || !str_endswith(pInfo->m_pName, ".gho") || !str_startswith(pInfo->m_pName, pMap))
		return 0;

	char aFilename[IO_MAX_PATH_LENGTH];
	str_format(aFilename, sizeof(aFilename), "%s/%s", pSelf->GameClient()->m_Ghost.GetGhostDir(), pInfo->m_pName);

	CGhostInfo Info;
	if(!pSelf->GameClient()->m_Ghost.GhostLoader()->GetGhostInfo(aFilename, &Info, pMap, pSelf->GameClient()->Map()->Sha256(), pSelf->GameClient()->Map()->Crc()))
		return 0;

	CGhostItem Item;
	str_copy(Item.m_aFilename, aFilename);
	str_copy(Item.m_aPlayer, Info.m_aOwner);
	Item.m_Date = pInfo->m_TimeModified;
	Item.m_Time = Info.m_Time;
	if(Item.m_Time > 0)
		pSelf->m_vGhosts.push_back(Item);

	if(time_get_nanoseconds() - pSelf->m_GhostPopulateStartTime > 500ms)
	{
		pSelf->RenderLoading(Localize("Loading ghost files"), "", 0);
	}

	return 0;
}

void CMenus::GhostlistPopulate()
{
	m_vGhosts.clear();
	m_GhostPopulateStartTime = time_get_nanoseconds();
	Storage()->ListDirectoryInfo(IStorage::TYPE_ALL, GameClient()->m_Ghost.GetGhostDir(), GhostlistFetchCallback, this);
	SortGhostlist();

	CGhostItem *pOwnGhost = nullptr;
	for(auto &Ghost : m_vGhosts)
	{
		Ghost.m_Failed = false;
		if(str_comp(Ghost.m_aPlayer, Client()->PlayerName()) == 0 && (!pOwnGhost || Ghost < *pOwnGhost))
			pOwnGhost = &Ghost;
	}

	if(pOwnGhost)
	{
		pOwnGhost->m_Own = true;
		pOwnGhost->m_Slot = GameClient()->m_Ghost.Load(pOwnGhost->m_aFilename);
	}
}

CMenus::CGhostItem *CMenus::GetOwnGhost()
{
	for(auto &Ghost : m_vGhosts)
		if(Ghost.m_Own)
			return &Ghost;
	return nullptr;
}

void CMenus::UpdateOwnGhost(CGhostItem Item)
{
	int Own = -1;
	for(size_t i = 0; i < m_vGhosts.size(); i++)
		if(m_vGhosts[i].m_Own)
			Own = i;

	if(Own == -1)
	{
		Item.m_Own = true;
	}
	else if(g_Config.m_ClRaceGhostSaveBest && (Item.HasFile() || !m_vGhosts[Own].HasFile()))
	{
		Item.m_Own = true;
		DeleteGhostItem(Own);
	}
	else if(m_vGhosts[Own].m_Time > Item.m_Time)
	{
		Item.m_Own = true;
		m_vGhosts[Own].m_Own = false;
		m_vGhosts[Own].m_Slot = -1;
	}
	else
	{
		Item.m_Own = false;
		Item.m_Slot = -1;
	}

	Item.m_Date = std::time(nullptr);
	Item.m_Failed = false;
	m_vGhosts.insert(std::lower_bound(m_vGhosts.begin(), m_vGhosts.end(), Item), Item);
	SortGhostlist();
}

void CMenus::DeleteGhostItem(int Index)
{
	if(m_vGhosts[Index].HasFile())
		Storage()->RemoveFile(m_vGhosts[Index].m_aFilename, IStorage::TYPE_SAVE);
	m_vGhosts.erase(m_vGhosts.begin() + Index);
}

void CMenus::SortGhostlist()
{
	if(g_Config.m_GhSort == GHOST_SORT_NAME)
		std::stable_sort(m_vGhosts.begin(), m_vGhosts.end(), [](const CGhostItem &Left, const CGhostItem &Right) {
			return g_Config.m_GhSortOrder ? (str_comp(Left.m_aPlayer, Right.m_aPlayer) > 0) : (str_comp(Left.m_aPlayer, Right.m_aPlayer) < 0);
		});
	else if(g_Config.m_GhSort == GHOST_SORT_TIME)
		std::stable_sort(m_vGhosts.begin(), m_vGhosts.end(), [](const CGhostItem &Left, const CGhostItem &Right) {
			return g_Config.m_GhSortOrder ? (Left.m_Time > Right.m_Time) : (Left.m_Time < Right.m_Time);
		});
	else if(g_Config.m_GhSort == GHOST_SORT_DATE)
		std::stable_sort(m_vGhosts.begin(), m_vGhosts.end(), [](const CGhostItem &Left, const CGhostItem &Right) {
			return g_Config.m_GhSortOrder ? (Left.m_Date > Right.m_Date) : (Left.m_Date < Right.m_Date);
		});
}

void CMenus::RenderGhost(CUIRect MainView)
{
	// render background
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(IngameGlass)
	{
		using TClientLiquidGlass::Px;
		TClientLiquidGlass::DrawIngameSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, Px(24.0f));
		MainView.Margin(Px(14.0f), &MainView);

		const int NumGhosts = (int)m_vGhosts.size();
		int NumFailed = 0;
		int NumActivated = 0;
		for(int i = 0; i < NumGhosts; ++i)
		{
			if(m_vGhosts[i].m_Failed)
				++NumFailed;
			if(m_vGhosts[i].Active())
				++NumActivated;
		}

		// 顶栏：标题 + 数量徽标 + 右侧快捷操作（重载 / 打开目录 / 全部激活或停用）
		CUIRect TopBar, FooterBar;
		MainView.HSplitTop(Px(34.0f), &TopBar, &MainView);
		MainView.HSplitTop(Px(10.0f), nullptr, &MainView);
		MainView.HSplitBottom(Px(36.0f), &MainView, &FooterBar);
		MainView.HSplitBottom(Px(10.0f), &MainView, nullptr);

		{
			static CButtonContainer s_GlassGhostReloadBtn, s_GlassGhostDirBtn, s_GlassGhostAllBtn;
			CUIRect LeftInfo = TopBar;

			if(NumGhosts - NumFailed > 0)
			{
				const bool ActivateAll = ((NumGhosts - NumFailed) != NumActivated) && GameClient()->m_Ghost.FreeSlots();
				const char *pAllText = ActivateAll ? Localize("Activate all") : Localize("Deactivate all");
				const float AllW = std::max(Px(106.0f), TextRender()->TextWidth(Px(11.5f), pAllText) + Px(24.0f));
				CUIRect AllBtn;
				LeftInfo.VSplitRight(AllW, &LeftInfo, &AllBtn);
				LeftInfo.VSplitRight(Px(8.0f), &LeftInfo, nullptr);
				AllBtn.HMargin(Px(2.0f), &AllBtn);
				const bool Hot = Ui()->HotItem() == &s_GlassGhostAllBtn || Ui()->CheckActiveItem(&s_GlassGhostAllBtn);
				TClientLiquidGlass::DrawPillButton(Graphics(), AllBtn, Hot, !ActivateAll, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, AllBtn.h * 0.5f);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.94f));
				Ui()->DoLabel(&AllBtn, pAllText, Px(11.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_GlassGhostAllBtn, 0, &AllBtn, BUTTONFLAG_LEFT))
				{
					for(int i = 0; i < NumGhosts; i++)
					{
						CGhostItem *pGhost = &m_vGhosts[i];
						if(pGhost->m_Failed || (ActivateAll && pGhost->m_Slot != -1))
							continue;
						if(ActivateAll)
						{
							if(!GameClient()->m_Ghost.FreeSlots())
								break;
							pGhost->m_Slot = GameClient()->m_Ghost.Load(pGhost->m_aFilename);
							if(pGhost->m_Slot == -1)
								pGhost->m_Failed = true;
						}
						else
						{
							GameClient()->m_Ghost.UnloadAll();
							pGhost->m_Slot = -1;
						}
					}
				}
			}

			const char *pDirLabel = Localize("Ghosts directory");
			const float DirW = std::max(Px(112.0f), TextRender()->TextWidth(Px(11.5f), pDirLabel) + Px(24.0f));
			CUIRect DirBtn, ReloadBtn;
			LeftInfo.VSplitRight(DirW, &LeftInfo, &DirBtn);
			LeftInfo.VSplitRight(Px(8.0f), &LeftInfo, nullptr);
			LeftInfo.VSplitRight(Px(30.0f), &LeftInfo, &ReloadBtn);
			LeftInfo.VSplitRight(Px(8.0f), &LeftInfo, nullptr);

			DirBtn.HMargin(Px(2.0f), &DirBtn);
			{
				const bool Hot = Ui()->HotItem() == &s_GlassGhostDirBtn || Ui()->CheckActiveItem(&s_GlassGhostDirBtn);
				TClientLiquidGlass::DrawPillButton(Graphics(), DirBtn, Hot, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, DirBtn.h * 0.5f);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.94f));
				Ui()->DoLabel(&DirBtn, pDirLabel, Px(11.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_GlassGhostDirBtn, 0, &DirBtn, BUTTONFLAG_LEFT))
				{
					char aBuf[IO_MAX_PATH_LENGTH];
					Storage()->GetCompletePath(IStorage::TYPE_SAVE, "ghosts", aBuf, sizeof(aBuf));
					Storage()->CreateFolder("ghosts", IStorage::TYPE_SAVE);
					Client()->ViewFile(aBuf);
				}
			}
			ReloadBtn.HMargin(Px(2.0f), &ReloadBtn);
			{
				const bool Hot = Ui()->HotItem() == &s_GlassGhostReloadBtn || Ui()->CheckActiveItem(&s_GlassGhostReloadBtn);
				TClientLiquidGlass::DrawPillButton(Graphics(), ReloadBtn, Hot, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, ReloadBtn.h * 0.5f);
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.92f));
				Ui()->DoLabel(&ReloadBtn, FontIcon::ARROW_ROTATE_RIGHT, Px(11.5f), TEXTALIGN_MC);
				TextRender()->SetRenderFlags(0);
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_GlassGhostReloadBtn, 0, &ReloadBtn, BUTTONFLAG_LEFT) || Input()->KeyPress(KEY_F5) || (Input()->KeyPress(KEY_R) && Input()->ModifierIsPressed()))
				{
					GameClient()->m_Ghost.UnloadAll();
					GhostlistPopulate();
				}
			}

			const char *pTitle = Localize("Ghost");
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&LeftInfo, pTitle, Px(19.0f), TEXTALIGN_ML);
			const float TitleW = TextRender()->TextWidth(Px(19.0f), pTitle);
			char aCount[32];
			str_format(aCount, sizeof(aCount), "%d / %d", NumActivated, NumGhosts);
			const float PillW = TextRender()->TextWidth(Px(10.5f), aCount) + Px(14.0f);
			CUIRect CountPill{LeftInfo.x + TitleW + Px(10.0f), LeftInfo.y + (LeftInfo.h - Px(20.0f)) * 0.5f, PillW, Px(20.0f)};
			if(CountPill.x + CountPill.w < LeftInfo.x + LeftInfo.w)
			{
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), CountPill,
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f),
					IGraphics::CORNER_ALL, CountPill.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				TextRender()->TextColor(ColorRGBA(0.92f, 0.95f, 0.99f, 0.84f));
				Ui()->DoLabel(&CountPill, aCount, Px(10.5f), TEXTALIGN_MC);
			}
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		// 主卡片：可排序表头 + 圆角玻璃列表
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), MainView);
		CUIRect CardInner = MainView;
		CardInner.HMargin(Px(4.0f), &CardInner);
		CardInner.VMargin(Px(8.0f), &CardInner);

		CUIRect HeaderRow;
		CardInner.HSplitTop(Px(28.0f), &HeaderRow, &CardInner);
		TClientLiquidGlass::DrawIosRowSeparator(Graphics(), HeaderRow);

		const float ColStatusW = Px(56.0f);
		const float ColTimeW = Px(115.0f);
		const float ColDateW = Px(165.0f);
		CUIRect HStatus, HRest, HName, HTime, HDate;
		HeaderRow.VSplitRight(Px(14.0f), &HRest, nullptr);
		HRest.VSplitLeft(ColStatusW, &HStatus, &HRest);
		HRest.VSplitRight(ColDateW, &HRest, &HDate);
		HRest.VSplitRight(ColTimeW, &HName, &HTime);

		struct SGhostSortCol
		{
			const char *m_pLabel;
			int m_Sort;
			CUIRect m_Rect;
		};
		static CButtonContainer s_aGhostSortBtns[3];
		SGhostSortCol aSortCols[3] = {
			{Localize("Name"), GHOST_SORT_NAME, HName},
			{Localize("Time"), GHOST_SORT_TIME, HTime},
			{Localize("Date"), GHOST_SORT_DATE, HDate},
		};
		for(int c = 0; c < 3; ++c)
		{
			const bool ActiveSort = g_Config.m_GhSort == aSortCols[c].m_Sort;
			TextRender()->TextColor(ActiveSort ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass) : ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
			Ui()->DoLabel(&aSortCols[c].m_Rect, aSortCols[c].m_pLabel, Px(11.0f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_aGhostSortBtns[c], ActiveSort ? 1 : 0, &aSortCols[c].m_Rect, BUTTONFLAG_LEFT))
			{
				if(ActiveSort)
					g_Config.m_GhSortOrder ^= 1;
				else
					g_Config.m_GhSortOrder = 0;
				g_Config.m_GhSort = aSortCols[c].m_Sort;
				SortGhostlist();
			}
		}

		static int s_GlassGhostSelected = 0;
		static CListBox s_GlassGhostListBox;
		if(NumGhosts == 0)
		{
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.56f));
			Ui()->DoLabel(&CardInner, TCLocalize("No ghost files for this map"), Px(13.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			return;
		}

		s_GlassGhostSelected = std::clamp(s_GlassGhostSelected, 0, NumGhosts - 1);
		s_GlassGhostListBox.SetDrawDefaultHighlight(false);
		s_GlassGhostListBox.DoStart(Px(32.0f), NumGhosts, 1, 3, s_GlassGhostSelected, &CardInner, false);
		const ColorRGBA AccentCol = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass);

		for(int i = 0; i < NumGhosts; ++i)
		{
			const CGhostItem *pGhost = &m_vGhosts[i];
			const CListboxItem Item = s_GlassGhostListBox.DoNextItem(pGhost);
			if(!Item.m_Visible)
				continue;

			CUIRect Row = Item.m_Rect;
			const bool Hovered = Ui()->MouseInside(&Row);
			if(Item.m_Selected)
			{
				CUIRect Bg = Row;
				Bg.HMargin(Px(1.5f), &Bg);
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), Bg, AccentCol.WithAlpha(0.20f), AccentCol.WithAlpha(0.50f), IGraphics::CORNER_ALL, Px(9.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			}
			else if(Hovered)
			{
				CUIRect Bg = Row;
				Bg.HMargin(Px(1.5f), &Bg);
				Bg.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.06f), IGraphics::CORNER_ALL, Px(9.0f));
			}
			if(i + 1 < NumGhosts)
				TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);

			CUIRect RStatus, RRest, RName, RTime, RDate;
			Row.VSplitLeft(ColStatusW, &RStatus, &RRest);
			RRest.VSplitRight(ColDateW, &RRest, &RDate);
			RRest.VSplitRight(ColTimeW, &RName, &RTime);

			if(pGhost->Active())
			{
				CUIRect Dot;
				Dot.w = Px(8.0f);
				Dot.h = Dot.w;
				Dot.x = RStatus.x + (RStatus.w - Dot.w) * 0.5f;
				Dot.y = RStatus.y + (RStatus.h - Dot.h) * 0.5f;
				Dot.Draw(ColorRGBA(0.22f, 0.86f, 0.44f, 0.96f), IGraphics::CORNER_ALL, Dot.h * 0.5f);
			}

			const float Alpha = pGhost->HasFile() ? 0.96f : 0.54f;
			ColorRGBA NameCol(1.0f, 1.0f, 1.0f, Alpha);
			if(pGhost->m_Own)
				NameCol = ColorRGBA(0.45f, 0.94f, 0.62f, Alpha);
			else if(pGhost->m_Failed)
				NameCol = ColorRGBA(1.0f, 0.46f, 0.42f, Alpha * 0.8f);

			TextRender()->TextColor(NameCol);
			SLabelProperties NameProps;
			NameProps.m_MaxWidth = RName.w - Px(8.0f);
			NameProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&RName, pGhost->m_aPlayer, Px(12.5f), TEXTALIGN_ML, NameProps);

			char aTime[64];
			str_time(pGhost->m_Time / 10, ETimeFormat::HOURS_CENTISECS, aTime, sizeof(aTime));
			TextRender()->TextColor(ColorRGBA(0.96f, 0.97f, 1.0f, Alpha));
			Ui()->DoLabel(&RTime, aTime, Px(12.0f), TEXTALIGN_ML);

			char aDate[64];
			str_timestamp_ex(pGhost->m_Date, aDate, sizeof(aDate), TimestampFormat::SPACE);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f * Alpha));
			Ui()->DoLabel(&RDate, aDate, Px(11.5f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		s_GlassGhostSelected = s_GlassGhostListBox.DoEnd();
		if(s_GlassGhostSelected < 0 || s_GlassGhostSelected >= (int)m_vGhosts.size())
			return;

		// 底栏：左侧显示选中影子摘要，右侧放置保存/删除/激活主按钮
		CGhostItem *pGhost = &m_vGhosts[s_GlassGhostSelected];
		CGhostItem *pOwnGhost = GetOwnGhost();
		const int ReservedSlots = !pGhost->m_Own && !(pOwnGhost && pOwnGhost->Active());
		const bool CanToggleActive = !pGhost->m_Failed && pGhost->HasFile() && (pGhost->Active() || GameClient()->m_Ghost.FreeSlots() > ReservedSlots);

		CUIRect FooterLeft = FooterBar;
		if(CanToggleActive)
		{
			CUIRect ActBtn;
			FooterLeft.VSplitRight(Px(124.0f), &FooterLeft, &ActBtn);
			FooterLeft.VSplitRight(Px(8.0f), &FooterLeft, nullptr);
			static CButtonContainer s_GlassGhostActBtn;
			const char *pActLabel = pGhost->Active() ? Localize("Deactivate") : Localize("Activate");
				if(pGhost->Active())
				{
					const bool Hot = Ui()->HotItem() == &s_GlassGhostActBtn || Ui()->CheckActiveItem(&s_GlassGhostActBtn);
					TClientLiquidGlass::DrawPillButton(Graphics(), ActBtn, Hot, true, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, ActBtn.h * 0.5f);
					TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
				}
				else
				{
					TClientLiquidGlass::DrawAccent(Graphics(), ActBtn, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, ActBtn.h * 0.5f);
					TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.98f));
				}
				Ui()->DoLabel(&ActBtn, pActLabel, Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_GlassGhostActBtn, 0, &ActBtn, BUTTONFLAG_LEFT) || s_GlassGhostListBox.WasItemActivated())
			{
				if(pGhost->Active())
				{
					GameClient()->m_Ghost.Unload(pGhost->m_Slot);
					pGhost->m_Slot = -1;
				}
				else
				{
					pGhost->m_Slot = GameClient()->m_Ghost.Load(pGhost->m_aFilename);
					if(pGhost->m_Slot == -1)
						pGhost->m_Failed = true;
				}
			}
		}

		{
			CUIRect DelBtn;
			FooterLeft.VSplitRight(Px(96.0f), &FooterLeft, &DelBtn);
			FooterLeft.VSplitRight(Px(8.0f), &FooterLeft, nullptr);
			static CButtonContainer s_GlassGhostDelBtn;
			const bool Hot = Ui()->HotItem() == &s_GlassGhostDelBtn || Ui()->CheckActiveItem(&s_GlassGhostDelBtn);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), DelBtn,
				ColorRGBA(1.0f, 0.27f, 0.23f, Hot ? 0.28f : 0.16f),
				ColorRGBA(1.0f, 0.35f, 0.30f, Hot ? 0.52f : 0.32f),
				IGraphics::CORNER_ALL, DelBtn.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			TextRender()->TextColor(ColorRGBA(1.0f, 0.56f, 0.54f, 0.98f));
			Ui()->DoLabel(&DelBtn, Localize("Delete"), Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_GlassGhostDelBtn, 0, &DelBtn, BUTTONFLAG_LEFT))
			{
				if(pGhost->Active())
					GameClient()->m_Ghost.Unload(pGhost->m_Slot);
				DeleteGhostItem(s_GlassGhostSelected);
				s_GlassGhostSelected = std::min(s_GlassGhostSelected, (int)m_vGhosts.size() - 1);
				return;
			}
		}

		const bool Recording = GameClient()->m_Ghost.GhostRecorder()->IsRecording();
		if(!pGhost->HasFile() && !Recording && pGhost->Active())
		{
			CUIRect SaveBtn;
			FooterLeft.VSplitRight(Px(96.0f), &FooterLeft, &SaveBtn);
			FooterLeft.VSplitRight(Px(8.0f), &FooterLeft, nullptr);
			static CButtonContainer s_GlassGhostSaveBtn;
			const bool Hot = Ui()->HotItem() == &s_GlassGhostSaveBtn || Ui()->CheckActiveItem(&s_GlassGhostSaveBtn);
			TClientLiquidGlass::DrawPillButton(Graphics(), SaveBtn, Hot, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, SaveBtn.h * 0.5f);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&SaveBtn, Localize("Save"), Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_GlassGhostSaveBtn, 0, &SaveBtn, BUTTONFLAG_LEFT))
				GameClient()->m_Ghost.SaveGhost(pGhost);
		}

		char aSelSummary[160];
		char aTimeStr[32];
		str_time(pGhost->m_Time / 10, ETimeFormat::HOURS_CENTISECS, aTimeStr, sizeof(aTimeStr));
		str_format(aSelSummary, sizeof(aSelSummary), "%s %s · %s", TCLocalize("Selected:"), pGhost->m_aPlayer, aTimeStr);
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.78f));
		Ui()->DoLabel(&FooterLeft, aSelSummary, Px(12.0f), TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return;
	}
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);

	MainView.HSplitTop(10.0f, nullptr, &MainView);
	MainView.HSplitBottom(IngameGlass ? 10.0f : 5.0f, &MainView, nullptr);
	MainView.VSplitLeft(IngameGlass ? 10.0f : 5.0f, nullptr, &MainView);
	MainView.VSplitRight(IngameGlass ? 10.0f : 5.0f, &MainView, nullptr);

	CUIRect Headers, Status;
	CUIRect View = MainView;

	View.HSplitTop(IngameGlass ? 22.0f : 17.0f, &Headers, &View);
	View.HSplitBottom(28.0f, &View, &Status);

	// split of the scrollbar
	Headers.Draw(ColorRGBA(1, 1, 1, IngameGlass ? 0.09f : 0.25f), IGraphics::CORNER_T, IngameGlass ? TClientLiquidGlass::Px(10.0f) : 5.0f);
	Headers.VSplitRight(20.0f, &Headers, nullptr);

	class CColumn
	{
	public:
		const char *m_pCaption;
		int m_Id;
		int m_Sort;
		float m_Width;
		CUIRect m_Rect;
	};

	enum
	{
		COL_ACTIVE = 0,
		COL_NAME,
		COL_TIME,
		COL_DATE,
	};

	static CColumn s_aCols[] = {
		{"", -1, GHOST_SORT_NONE, 2.0f, {0}},
		{"", COL_ACTIVE, GHOST_SORT_NONE, 30.0f, {0}},
		{Localizable("Name"), COL_NAME, GHOST_SORT_NAME, 200.0f, {0}},
		{Localizable("Time"), COL_TIME, GHOST_SORT_TIME, 90.0f, {0}},
		{Localizable("Date"), COL_DATE, GHOST_SORT_DATE, 150.0f, {0}},
	};

	int NumCols = std::size(s_aCols);

	// do layout
	for(int i = 0; i < NumCols; i++)
	{
		Headers.VSplitLeft(s_aCols[i].m_Width, &s_aCols[i].m_Rect, &Headers);

		if(i + 1 < NumCols)
			Headers.VSplitLeft(2, nullptr, &Headers);
	}

	// do headers
	for(const auto &Col : s_aCols)
	{
		if(DoButton_GridHeader(&Col.m_Id, Localize(Col.m_pCaption), g_Config.m_GhSort == Col.m_Sort, &Col.m_Rect))
		{
			if(Col.m_Sort != GHOST_SORT_NONE)
			{
				if(g_Config.m_GhSort == Col.m_Sort)
					g_Config.m_GhSortOrder ^= 1;
				else
					g_Config.m_GhSortOrder = 0;
				g_Config.m_GhSort = Col.m_Sort;

				SortGhostlist();
			}
		}
	}

	View.Draw(IngameGlass ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.04f) : ColorRGBA(0, 0, 0, 0.15f), 0, 0);

	const int NumGhosts = m_vGhosts.size();
	int NumFailed = 0;
	int NumActivated = 0;
	static int s_SelectedIndex = 0;
	static CListBox s_ListBox;
	s_ListBox.DoStart(17.0f, NumGhosts, 1, 3, s_SelectedIndex, &View, false);

	for(int i = 0; i < NumGhosts; i++)
	{
		const CGhostItem *pGhost = &m_vGhosts[i];
		const CListboxItem Item = s_ListBox.DoNextItem(pGhost);

		if(pGhost->m_Failed)
			NumFailed++;
		if(pGhost->Active())
			NumActivated++;

		if(!Item.m_Visible)
			continue;

		ColorRGBA Color = ColorRGBA(1.0f, 1.0f, 1.0f);
		if(pGhost->m_Own)
			Color = color_cast<ColorRGBA>(ColorHSLA(0.33f, 1.0f, 0.75f));

		if(pGhost->m_Failed)
			Color = ColorRGBA(0.6f, 0.6f, 0.6f, 1.0f);

		TextRender()->TextColor(Color.WithAlpha(pGhost->HasFile() ? 1.0f : 0.5f));

		for(int c = 0; c < NumCols; c++)
		{
			CUIRect Button;
			Button.x = s_aCols[c].m_Rect.x;
			Button.y = Item.m_Rect.y;
			Button.h = Item.m_Rect.h;
			Button.w = s_aCols[c].m_Rect.w;

			int Id = s_aCols[c].m_Id;

			if(Id == COL_ACTIVE)
			{
				if(pGhost->Active())
				{
					Graphics()->WrapClamp();
					Graphics()->TextureSet(GameClient()->m_EmoticonsSkin.m_aSpriteEmoticons[(SPRITE_OOP + 7) - SPRITE_OOP]);
					Graphics()->QuadsBegin();
					IGraphics::CQuadItem QuadItem(Button.x + Button.w / 2, Button.y + Button.h / 2, 20.0f, 20.0f);
					Graphics()->QuadsDraw(&QuadItem, 1);

					Graphics()->QuadsEnd();
					Graphics()->WrapNormal();
				}
			}
			else if(Id == COL_NAME)
			{
				Ui()->DoLabel(&Button, pGhost->m_aPlayer, 12.0f, TEXTALIGN_ML);
			}
			else if(Id == COL_TIME)
			{
				char aBuf[64];
				str_time(pGhost->m_Time / 10, ETimeFormat::HOURS_CENTISECS, aBuf, sizeof(aBuf));
				Ui()->DoLabel(&Button, aBuf, 12.0f, TEXTALIGN_ML);
			}
			else if(Id == COL_DATE)
			{
				char aBuf[64];
				str_timestamp_ex(pGhost->m_Date, aBuf, sizeof(aBuf), TimestampFormat::SPACE);
				Ui()->DoLabel(&Button, aBuf, 12.0f, TEXTALIGN_ML);
			}
		}

		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	}

	s_SelectedIndex = s_ListBox.DoEnd();

	Status.Draw(ColorRGBA(1, 1, 1, IngameGlass ? 0.09f : 0.25f), IGraphics::CORNER_B, IngameGlass ? TClientLiquidGlass::Px(10.0f) : 5.0f);
	Status.Margin(5.0f, &Status);

	CUIRect Button;
	Status.VSplitLeft(25.0f, &Button, &Status);

	static CButtonContainer s_ReloadButton;
	static CButtonContainer s_DirectoryButton;
	static CButtonContainer s_ActivateAll;

	if(Ui()->DoButton_FontIcon(&s_ReloadButton, FontIcon::ARROW_ROTATE_RIGHT, 0, &Button, BUTTONFLAG_LEFT) || Input()->KeyPress(KEY_F5) || (Input()->KeyPress(KEY_R) && Input()->ModifierIsPressed()))
	{
		GameClient()->m_Ghost.UnloadAll();
		GhostlistPopulate();
	}

	Status.VSplitLeft(5.0f, &Button, &Status);
	Status.VSplitLeft(175.0f, &Button, &Status);
	if(DoButton_Menu(&s_DirectoryButton, Localize("Ghosts directory"), 0, &Button))
	{
		char aBuf[IO_MAX_PATH_LENGTH];
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, "ghosts", aBuf, sizeof(aBuf));
		Storage()->CreateFolder("ghosts", IStorage::TYPE_SAVE);
		Client()->ViewFile(aBuf);
	}

	Status.VSplitLeft(5.0f, &Button, &Status);
	if(NumGhosts - NumFailed > 0)
	{
		Status.VSplitLeft(175.0f, &Button, &Status);
		bool ActivateAll = ((NumGhosts - NumFailed) != NumActivated) && GameClient()->m_Ghost.FreeSlots();

		const char *pActionText = ActivateAll ? Localize("Activate all") : Localize("Deactivate all");
		if(DoButton_Menu(&s_ActivateAll, pActionText, 0, &Button))
		{
			for(int i = 0; i < NumGhosts; i++)
			{
				CGhostItem *pGhost = &m_vGhosts[i];
				if(pGhost->m_Failed || (ActivateAll && pGhost->m_Slot != -1))
					continue;

				if(ActivateAll)
				{
					if(!GameClient()->m_Ghost.FreeSlots())
						break;

					pGhost->m_Slot = GameClient()->m_Ghost.Load(pGhost->m_aFilename);
					if(pGhost->m_Slot == -1)
						pGhost->m_Failed = true;
				}
				else
				{
					GameClient()->m_Ghost.UnloadAll();
					pGhost->m_Slot = -1;
				}
			}
		}
	}

	if(s_SelectedIndex == -1 || s_SelectedIndex >= (int)m_vGhosts.size())
		return;

	CGhostItem *pGhost = &m_vGhosts[s_SelectedIndex];

	CGhostItem *pOwnGhost = GetOwnGhost();
	int ReservedSlots = !pGhost->m_Own && !(pOwnGhost && pOwnGhost->Active());
	if(!pGhost->m_Failed && pGhost->HasFile() && (pGhost->Active() || GameClient()->m_Ghost.FreeSlots() > ReservedSlots))
	{
		Status.VSplitRight(120.0f, &Status, &Button);

		static CButtonContainer s_GhostButton;
		const char *pText = pGhost->Active() ? Localize("Deactivate") : Localize("Activate");
		if(DoButton_Menu(&s_GhostButton, pText, 0, &Button) || s_ListBox.WasItemActivated())
		{
			if(pGhost->Active())
			{
				GameClient()->m_Ghost.Unload(pGhost->m_Slot);
				pGhost->m_Slot = -1;
			}
			else
			{
				pGhost->m_Slot = GameClient()->m_Ghost.Load(pGhost->m_aFilename);
				if(pGhost->m_Slot == -1)
					pGhost->m_Failed = true;
			}
		}
		Status.VSplitRight(5.0f, &Status, nullptr);
	}

	Status.VSplitRight(120.0f, &Status, &Button);

	static CButtonContainer s_DeleteButton;
	if(DoButton_Menu(&s_DeleteButton, Localize("Delete"), 0, &Button))
	{
		if(pGhost->Active())
			GameClient()->m_Ghost.Unload(pGhost->m_Slot);
		DeleteGhostItem(s_SelectedIndex);
		s_SelectedIndex = std::min(s_SelectedIndex, (int)m_vGhosts.size() - 1);
		return;
	}

	Status.VSplitRight(5.0f, &Status, nullptr);

	bool Recording = GameClient()->m_Ghost.GhostRecorder()->IsRecording();
	if(!pGhost->HasFile() && !Recording && pGhost->Active())
	{
		static CButtonContainer s_SaveButton;
		Status.VSplitRight(120.0f, &Status, &Button);
		if(DoButton_Menu(&s_SaveButton, Localize("Save"), 0, &Button))
			GameClient()->m_Ghost.SaveGhost(pGhost);
	}
}

void CMenus::RenderIngameHint()
{
	// With touch controls enabled there is a Close button in the menu and usually no Escape key available.
	if(g_Config.m_ClTouchControls)
		return;

	if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		Ui()->MapScreen();
		const CUIRect *pScreen = Ui()->Screen();
		const char *pHint = Localize("Menu opened. Press Esc key again to close menu.");
		const float FontSz = TClientLiquidGlass::Px(10.5f);
		const float PillW = TextRender()->TextWidth(FontSz, pHint) + TClientLiquidGlass::Px(24.0f);
		const float PillH = TClientLiquidGlass::Px(24.0f);
		CUIRect HintPill = {pScreen->x + (pScreen->w - PillW) * 0.5f, pScreen->y + pScreen->h - PillH - TClientLiquidGlass::Px(12.0f), PillW, PillH};
		TClientLiquidGlass::DrawHudGlass(Graphics(), HintPill, IGraphics::CORNER_ALL, PillH * 0.5f);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.86f));
		Ui()->DoLabel(&HintPill, pHint, FontSz, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return;
	}

	float Width = 300 * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(Width, 300);
	TextRender()->TextColor(1, 1, 1, 1);
	TextRender()->Text(5, 280, 5, Localize("Menu opened. Press Esc key again to close menu."), -1.0f);
	Ui()->MapScreen();
}
