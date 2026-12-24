/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */

#include "spectator.h"

#include "camera.h"

#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/gameclient.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tclient/spectator_friends.h>
#include <game/localization.h>

#include <limits>

bool CSpectator::CanChangeSpectatorId()
{
	// don't change SpectatorId when not spectating
	if(!GameClient()->m_Snap.m_SpecInfo.m_Active)
		return false;

	// stop follow mode from changing SpectatorId
	if(Client()->State() == IClient::STATE_DEMOPLAYBACK && GameClient()->m_DemoSpecId == SPEC_FOLLOW)
		return false;

	return true;
}

void CSpectator::SpectateNext(bool Reverse)
{
	int CurIndex = -1;
	const CNetObj_PlayerInfo **paPlayerInfos = GameClient()->m_Snap.m_apInfoByDDTeamName;

	// m_SpectatorId may be uninitialized if m_Active is false
	if(GameClient()->m_Snap.m_SpecInfo.m_Active)
	{
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(paPlayerInfos[i] && paPlayerInfos[i]->m_ClientId == GameClient()->m_Snap.m_SpecInfo.m_SpectatorId)
			{
				CurIndex = i;
				break;
			}
		}
	}

	int Start;
	if(CurIndex != -1)
	{
		if(Reverse)
			Start = CurIndex - 1;
		else
			Start = CurIndex + 1;
	}
	else
	{
		if(Reverse)
			Start = -1;
		else
			Start = 0;
	}

	int Increment = Reverse ? -1 : 1;

	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		int PlayerIndex = (Start + i * Increment) % MAX_CLIENTS;
		// % in C++ takes the sign of the dividend, not divisor
		if(PlayerIndex < 0)
			PlayerIndex += MAX_CLIENTS;

		const CNetObj_PlayerInfo *pPlayerInfo = paPlayerInfos[PlayerIndex];
		if(pPlayerInfo && pPlayerInfo->m_Team != TEAM_SPECTATORS)
		{
			Spectate(pPlayerInfo->m_ClientId);
			break;
		}
	}
}

void CSpectator::ConKeySpectator(IConsole::IResult *pResult, void *pUserData)
{
	CSpectator *pSelf = (CSpectator *)pUserData;

	if(pSelf->GameClient()->m_Scoreboard.IsActive())
		return;

	if(pSelf->GameClient()->m_Snap.m_SpecInfo.m_Active || pSelf->Client()->State() == IClient::STATE_DEMOPLAYBACK)
		pSelf->m_Active = pResult->GetInteger(0) != 0;
	else
		pSelf->m_Active = false;
}

void CSpectator::ConSpectate(IConsole::IResult *pResult, void *pUserData)
{
	CSpectator *pSelf = (CSpectator *)pUserData;
	if(!pSelf->CanChangeSpectatorId())
		return;

	pSelf->Spectate(pResult->GetInteger(0));
}

void CSpectator::ConSpectateNext(IConsole::IResult *pResult, void *pUserData)
{
	CSpectator *pSelf = (CSpectator *)pUserData;
	if(!pSelf->CanChangeSpectatorId())
		return;

	pSelf->SpectateNext(false);
}

void CSpectator::ConSpectatePrevious(IConsole::IResult *pResult, void *pUserData)
{
	CSpectator *pSelf = (CSpectator *)pUserData;
	if(!pSelf->CanChangeSpectatorId())
		return;

	pSelf->SpectateNext(true);
}

void CSpectator::ConSpectateClosest(IConsole::IResult *pResult, void *pUserData)
{
	CSpectator *pSelf = (CSpectator *)pUserData;
	pSelf->SpectateClosest();
}

void CSpectator::ConMultiView(IConsole::IResult *pResult, void *pUserData)
{
	CSpectator *pSelf = (CSpectator *)pUserData;
	int Input = pResult->GetInteger(0);

	if(Input == -1)
		std::fill(std::begin(pSelf->GameClient()->m_aMultiViewId), std::end(pSelf->GameClient()->m_aMultiViewId), false); // remove everyone from multiview
	else if(Input < MAX_CLIENTS && Input >= 0)
		pSelf->GameClient()->m_aMultiViewId[Input] = !pSelf->GameClient()->m_aMultiViewId[Input]; // activate or deactivate one player from multiview
}

CSpectator::CSpectator()
{
	m_SelectorMouse = vec2(0.0f, 0.0f);
	CSpectator::OnReset();
}

void CSpectator::OnConsoleInit()
{
	Console()->Register("+spectate", "", CFGFLAG_CLIENT, ConKeySpectator, this, "Open spectator mode selector");
	Console()->Register("spectate", "i[spectator-id]", CFGFLAG_CLIENT, ConSpectate, this, "Switch spectator mode");
	Console()->Register("spectate_next", "", CFGFLAG_CLIENT, ConSpectateNext, this, "Spectate the next player");
	Console()->Register("spectate_previous", "", CFGFLAG_CLIENT, ConSpectatePrevious, this, "Spectate the previous player");
	Console()->Register("spectate_closest", "", CFGFLAG_CLIENT, ConSpectateClosest, this, "Spectate the closest player");
	Console()->Register("spectate_multiview", "i[id]", CFGFLAG_CLIENT, ConMultiView, this, "Add/remove Client-IDs to spectate them exclusively (-1 to reset)");
}

namespace
{
	struct SGlassSpectatorState
	{
		vec2 m_CursorPos{0.0f, 0.0f};
		bool m_CursorInitialized = false;
		float m_ScrollTarget = 0.0f;
		float m_ScrollCurrent = 0.0f;
		float m_MaxScroll = 0.0f;
		bool m_DraggingZoom = false;
		std::chrono::nanoseconds m_OpenTime{0};
	};

	SGlassSpectatorState &GlassSpecState()
	{
		static SGlassSpectatorState s_State;
		return s_State;
	}
}

bool CSpectator::OnCursorMove(float x, float y, IInput::ECursorType CursorType)
{
	if(!m_Active)
		return false;

	Ui()->ConvertMouseMove(&x, &y, CursorType);
	m_SelectorMouse += vec2(x, y);

	if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		SGlassSpectatorState &Glass = GlassSpecState();
		const CUIRect *pScreen = Ui()->Screen();
		const float WinW = std::max(1.0f, (float)Graphics()->WindowWidth());
		const float WinH = std::max(1.0f, (float)Graphics()->WindowHeight());
		if(!Glass.m_CursorInitialized)
		{
			Glass.m_CursorPos = vec2(pScreen->w * 0.5f, pScreen->h * 0.5f);
			Glass.m_CursorInitialized = true;
		}
		Glass.m_CursorPos.x = std::clamp(Glass.m_CursorPos.x + x * (pScreen->w / WinW), pScreen->x + 2.0f, pScreen->x + pScreen->w - 2.0f);
		Glass.m_CursorPos.y = std::clamp(Glass.m_CursorPos.y + y * (pScreen->h / WinH), pScreen->y + 2.0f, pScreen->y + pScreen->h - 2.0f);
	}
	return true;
}

bool CSpectator::OnInput(const IInput::CEvent &Event)
{
	if(IsActive() && Event.m_Flags & IInput::FLAG_PRESS && Event.m_Key == KEY_ESCAPE)
	{
		OnRelease();
		return true;
	}

	if(IsActive() && TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		if((Event.m_Flags & IInput::FLAG_PRESS) && (Event.m_Key == KEY_MOUSE_WHEEL_UP || Event.m_Key == KEY_MOUSE_WHEEL_DOWN))
		{
			SGlassSpectatorState &Glass = GlassSpecState();
			const float Step = TClientLiquidGlass::Px(68.0f);
			if(Event.m_Key == KEY_MOUSE_WHEEL_UP)
				Glass.m_ScrollTarget = std::max(0.0f, Glass.m_ScrollTarget - Step);
			else
				Glass.m_ScrollTarget = std::min(Glass.m_MaxScroll, Glass.m_ScrollTarget + Step);
			return true;
		}
	}

	if(g_Config.m_ClSpectatorMouseclicks)
	{
		if(GameClient()->m_Snap.m_SpecInfo.m_Active && !IsActive() && !GameClient()->m_MultiViewActivated &&
			!Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive() && !GameClient()->m_Menus.IsActive())
		{
			if(Event.m_Flags & IInput::FLAG_PRESS && Event.m_Key == KEY_MOUSE_1)
			{
				if(GameClient()->m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW)
					Spectate(SPEC_FREEVIEW);
				else
					SpectateClosest();
				return true;
			}
		}
	}

	if(GameClient()->m_Camera.SpectatingPlayer() && GameClient()->m_Camera.CanUseAutoSpecCamera())
	{
		if(Event.m_Flags & IInput::FLAG_PRESS && Event.m_Key == KEY_MOUSE_2)
		{
			GameClient()->m_Camera.ResetAutoSpecCamera();
			return true;
		}
	}

	return false;
}

void CSpectator::OnRelease()
{
	OnReset();
}

void CSpectator::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	if(!GameClient()->m_MultiViewActivated && m_MultiViewActivateDelay != 0.0f)
	{
		if(m_MultiViewActivateDelay <= Client()->LocalTime())
		{
			m_MultiViewActivateDelay = 0.0f;
			GameClient()->m_MultiViewActivated = true;
		}
	}

	if(!m_Active)
	{
		// closing the spectator menu
		if(m_WasActive)
		{
			if(m_SelectedSpectatorId != NO_SELECTION)
			{
				if(m_SelectedSpectatorId == MULTI_VIEW)
					GameClient()->m_MultiViewActivated = true;
				else if(m_SelectedSpectatorId == SPEC_FREEVIEW || m_SelectedSpectatorId == SPEC_FOLLOW)
					GameClient()->m_MultiViewActivated = false;

				if(!GameClient()->m_MultiViewActivated)
					Spectate(m_SelectedSpectatorId);

				if(GameClient()->m_MultiViewActivated && m_SelectedSpectatorId != MULTI_VIEW && GameClient()->m_Teams.Team(m_SelectedSpectatorId) != GameClient()->m_MultiViewTeam)
				{
					GameClient()->ResetMultiView();
					Spectate(m_SelectedSpectatorId);
					m_MultiViewActivateDelay = Client()->LocalTime() + 0.3f;
				}
			}
			m_WasActive = false;
		}
		return;
	}

	if(!GameClient()->m_Snap.m_SpecInfo.m_Active && Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		m_Active = false;
		m_WasActive = false;
		return;
	}

	const bool FirstOpenFrame = !m_WasActive;
	m_WasActive = true;
	m_SelectedSpectatorId = NO_SELECTION;

	// TClient: 好友分列展示。先收集非观战玩家（保持 m_apInfoByDDTeamName 的
	// DD 队伍 + 名字序），再稳定分区把好友排到最前 —— 组内相对顺序不变。
	struct SSpecEntry
	{
		const CNetObj_PlayerInfo *m_pInfo;
		int m_DdTeam;
		bool m_Friend;
	};
	SSpecEntry aDisplay[MAX_CLIENTS];
	bool aIsFriend[MAX_CLIENTS];
	int aDisplayOrder[MAX_CLIENTS];
	int TotalPlayers = 0;
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apInfoByDDTeamName[i];
		if(!pInfo || pInfo->m_Team == TEAM_SPECTATORS)
			continue;
		aDisplay[TotalPlayers] = {pInfo, GameClient()->m_Teams.Team(pInfo->m_ClientId), GameClient()->m_aClients[pInfo->m_ClientId].m_Friend != 0};
		aIsFriend[TotalPlayers] = aDisplay[TotalPlayers].m_Friend;
		++TotalPlayers;
	}
	const int FriendCount = tclient_spectator_friends::BuildFriendFirstOrder(aIsFriend, TotalPlayers, aDisplayOrder, g_Config.m_TcSpectatorFriendsFirst != 0);

	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(IngameGlass)
	{
		TClientLiquidGlass::CFrameScope GlassScope(true);
		using TClientLiquidGlass::Px;
		Ui()->MapScreen();
		const CUIRect FullScreen = *Ui()->Screen();
		SGlassSpectatorState &Glass = GlassSpecState();
			if(!Glass.m_CursorInitialized)
			{
				Glass.m_CursorPos = vec2(FullScreen.x + FullScreen.w * 0.84f, FullScreen.y + FullScreen.h * 0.48f);
				Glass.m_CursorInitialized = true;
			}
		Glass.m_CursorPos.x = std::clamp(Glass.m_CursorPos.x, FullScreen.x + 2.0f, FullScreen.x + FullScreen.w - 2.0f);
		Glass.m_CursorPos.y = std::clamp(Glass.m_CursorPos.y, FullScreen.y + 2.0f, FullScreen.y + FullScreen.h - 2.0f);
		if(FirstOpenFrame)
		{
			Glass.m_OpenTime = time_get_nanoseconds();
			Glass.m_DraggingZoom = false;
		}

		const bool WasTouchPressed = m_TouchState.m_AnyPressed;
		Ui()->UpdateTouchState(m_TouchState);
		if(m_TouchState.m_AnyPressed)
		{
			Glass.m_CursorPos = vec2(
				FullScreen.x + m_TouchState.m_PrimaryPosition.x * FullScreen.w,
				FullScreen.y + m_TouchState.m_PrimaryPosition.y * FullScreen.h);
		}

		const vec2 Cursor = Glass.m_CursorPos;
		const bool MousePressed = Input()->KeyPress(KEY_MOUSE_1) || m_TouchState.m_PrimaryPressed;
		const bool MouseDown = Input()->KeyIsPressed(KEY_MOUSE_1) || m_TouchState.m_AnyPressed;
		const bool RightPressed = Input()->KeyPress(KEY_MOUSE_2);
		if(!MouseDown)
			Glass.m_DraggingZoom = false;

		const double OpenElapsedMs = std::chrono::duration<double, std::milli>(time_get_nanoseconds() - Glass.m_OpenTime).count();
		const float EnterK = TClientLiquidGlass::EvaluateCurve(TClientLiquidGlass::ECurve::SPRING_SMOOTH, static_cast<float>(std::clamp(OpenElapsedMs / 300.0, 0.0, 1.0)));

		const bool IsDemo = Client()->State() == IClient::STATE_DEMOPLAYBACK;
		const int CurSpecId = IsDemo ? GameClient()->m_DemoSpecId : GameClient()->m_Snap.m_SpecInfo.m_SpectatorId;
		const bool DemoHasFollow = IsDemo && GameClient()->m_Snap.m_LocalClientId >= 0;
		const bool ZoomAllowed = GameClient()->m_Camera.ZoomAllowed();

		TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));

		// ================== 1. 底部胶囊控制栏 (spec-transport liquid-dock) ==================
		const char *pFreeLabel = Localize("Free-View");
		const char *pMultiLabel = Localize("Multi-View");
		const char *pFollowLabel = Localize("Follow");
		const char *pZoomLabel = TCLocalize("Zoom");
		const char *pExitLabel = IsDemo ? Localize("Close") : TCLocalize("Exit spectate");

		const float BtnFont = Px(11.5f);
		const float IconBtnSize = Px(32.0f);
		const float MetaW = Px(136.0f);
		const float FreeBtnW = TextRender()->TextWidth(BtnFont, pFreeLabel) + Px(22.0f);
		const float MultiBtnW = TextRender()->TextWidth(BtnFont, pMultiLabel) + Px(22.0f);
		const float FollowBtnW = DemoHasFollow ? (TextRender()->TextWidth(BtnFont, pFollowLabel) + Px(20.0f)) : 0.0f;
		const float ZoomGroupW = ZoomAllowed ? (TextRender()->TextWidth(Px(11.0f), pZoomLabel) + Px(94.0f)) : 0.0f;
		const float ExitBtnW = std::max(Px(76.0f), TextRender()->TextWidth(BtnFont, pExitLabel) + Px(24.0f));
		const float Gap = Px(7.0f);
		const float DockPadX = Px(10.0f);

		float TotalDockW = DockPadX * 2.0f + IconBtnSize + Gap + MetaW + Gap + IconBtnSize + Gap + Px(1.0f) + Gap + FreeBtnW + Gap + MultiBtnW;
		if(DemoHasFollow)
			TotalDockW += Gap + FollowBtnW;
		if(ZoomAllowed)
			TotalDockW += Gap + ZoomGroupW;
		TotalDockW += Gap + ExitBtnW;
		TotalDockW = std::min(TotalDockW, FullScreen.w - Px(28.0f));

			const float DockH = Px(46.0f);
			const float StatusInset = g_Config.m_TcStatusBar ? (float)g_Config.m_TcStatusBarHeight * (FullScreen.h / 300.0f) : 0.0f;
		CUIRect DockRect;
		DockRect.w = TotalDockW;
		DockRect.h = DockH;
		DockRect.x = FullScreen.x + (FullScreen.w - DockRect.w) * 0.5f;
		DockRect.y = FullScreen.y + FullScreen.h - DockRect.h - Px(46.0f) - StatusInset + Px(14.0f) * (1.0f - EnterK);

		TClientLiquidGlass::DrawIngameSurface(Graphics(), DockRect, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, DockRect.h * 0.5f);

		CUIRect DockRow = DockRect;
		DockRow.VMargin(DockPadX, &DockRow);
		DockRow.HMargin(Px(7.0f), &DockRow);

		const auto DrawDockIconBtn = [&](const CUIRect &BtnR, const char *pIconGlyph) -> bool {
			const bool Hot = BtnR.Inside(Cursor);
			TClientLiquidGlass::DrawPillButton(Graphics(), BtnR, Hot, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, BtnR.h * 0.5f);
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, Hot ? 0.98f : 0.88f));
			Ui()->DoLabel(&BtnR, pIconGlyph, Px(11.5f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			return Hot && MousePressed;
		};

		CUIRect PrevBtn, MetaBox, NextBtn;
		DockRow.VSplitLeft(IconBtnSize, &PrevBtn, &DockRow);
		DockRow.VSplitLeft(Gap, nullptr, &DockRow);
		DockRow.VSplitLeft(MetaW, &MetaBox, &DockRow);
		DockRow.VSplitLeft(Gap, nullptr, &DockRow);
		DockRow.VSplitLeft(IconBtnSize, &NextBtn, &DockRow);
		DockRow.VSplitLeft(Gap, nullptr, &DockRow);

		if(DrawDockIconBtn(PrevBtn, FontIcon::CHEVRON_LEFT))
		{
			GameClient()->m_MultiViewActivated = false;
			SpectateNext(true);
		}
		if(DrawDockIconBtn(NextBtn, FontIcon::CHEVRON_RIGHT))
		{
			GameClient()->m_MultiViewActivated = false;
			SpectateNext(false);
		}

		// 当前跟随目标标题与队伍标签
		char aModeText[64];
		char aTargetName[64];
		if(GameClient()->m_MultiViewActivated)
		{
			str_copy(aModeText, Localize("Multi-View"));
			str_format(aTargetName, sizeof(aTargetName), "%s %d", TCLocalize("Team"), GameClient()->m_MultiViewTeam);
		}
		else if(IsDemo && CurSpecId == SPEC_FOLLOW)
		{
			str_copy(aModeText, TCLocalize("Following"));
			str_copy(aTargetName, Localize("Follow"));
		}
		else if(CurSpecId >= 0 && CurSpecId < MAX_CLIENTS && GameClient()->m_Snap.m_apPlayerInfos[CurSpecId])
		{
			const int TargetTeam = GameClient()->m_Teams.Team(CurSpecId);
			if(TargetTeam > 0)
				str_format(aModeText, sizeof(aModeText), "%s · %s %d", TCLocalize("Following"), TCLocalize("Team"), TargetTeam);
			else
				str_copy(aModeText, TCLocalize("Following"));
			str_copy(aTargetName, GameClient()->StreamerName(CurSpecId));
		}
		else
		{
			str_copy(aModeText, TCLocalize("Free camera"));
			str_copy(aTargetName, Localize("Free-View"));
		}

		CUIRect ModeLine, NameLine;
		MetaBox.HSplitTop(Px(13.0f), &ModeLine, &NameLine);
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.62f));
		Ui()->DoLabel(&ModeLine, aModeText, Px(9.5f), TEXTALIGN_MC);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
		SLabelProperties TargetProps;
		TargetProps.m_MaxWidth = NameLine.w - Px(4.0f);
		TargetProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&NameLine, aTargetName, Px(12.5f), TEXTALIGN_MC, TargetProps);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		// 竖向微分隔线
		CUIRect DivRect;
		DockRow.VSplitLeft(Px(1.0f), &DivRect, &DockRow);
		DockRow.VSplitLeft(Gap, nullptr, &DockRow);
		DivRect.HMargin(Px(5.0f), &DivRect);
		DivRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f), IGraphics::CORNER_NONE, 0.0f);

		// 右侧退出观战主按钮（从右侧切出保证不被压缩）
		CUIRect ExitBtn;
		DockRow.VSplitRight(ExitBtnW, &DockRow, &ExitBtn);
		DockRow.VSplitRight(Gap, &DockRow, nullptr);
		{
			const bool HotExit = ExitBtn.Inside(Cursor);
				TClientLiquidGlass::DrawAccent(Graphics(), ExitBtn, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, ExitBtn.h * 0.5f);
				if(HotExit)
					ExitBtn.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_ALL, ExitBtn.h * 0.5f);
				TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.98f));
				Ui()->DoLabel(&ExitBtn, pExitLabel, BtnFont, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(HotExit && MousePressed)
			{
				if(!IsDemo)
				{
					if(GameClient()->m_FastPractice.ConsumeSpectateExit())
					{
						OnRelease();
						TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
						return;
					}
					const int LocalId = GameClient()->m_Snap.m_LocalClientId;
					const bool LocalPaused = LocalId >= 0 && LocalId < MAX_CLIENTS &&
						(GameClient()->m_aClients[LocalId].m_Paused || GameClient()->m_aClients[LocalId].m_Spec);
					if(LocalPaused && GameClient()->m_ReceivedDDNetPlayer)
						Console()->ExecuteLine("say /pause", IConsole::CLIENT_ID_UNSPECIFIED);
					else
						GameClient()->SendSwitchTeam(GameClient()->IsTeamPlay() ? TEAM_RED : TEAM_GAME);
				}
				OnRelease();
				TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
				return;
			}
		}

		// 自由视角 / 多视图 / Demo 跟随按钮
		const auto DrawDockTextPill = [&](const CUIRect &BtnR, const char *pText, bool Checked, int HoverSpecId) -> bool {
			const bool Hot = BtnR.Inside(Cursor);
			if(Hot && HoverSpecId != NO_SELECTION)
				m_SelectedSpectatorId = HoverSpecId;
			TClientLiquidGlass::DrawPillButton(Graphics(), BtnR, Hot, Checked, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, BtnR.h * 0.5f);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, (Checked || Hot) ? 0.98f : 0.86f));
			Ui()->DoLabel(&BtnR, pText, BtnFont, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			return Hot && MousePressed;
		};

		CUIRect FreeBtn, MultiBtn;
		DockRow.VSplitLeft(FreeBtnW, &FreeBtn, &DockRow);
		DockRow.VSplitLeft(Gap, nullptr, &DockRow);
		DockRow.VSplitLeft(MultiBtnW, &MultiBtn, &DockRow);
		const bool IsFreeView = !GameClient()->m_MultiViewActivated && CurSpecId == SPEC_FREEVIEW;
		if(DrawDockTextPill(FreeBtn, pFreeLabel, IsFreeView, SPEC_FREEVIEW))
		{
			GameClient()->m_MultiViewActivated = false;
			Spectate(SPEC_FREEVIEW);
		}
		if(DrawDockTextPill(MultiBtn, pMultiLabel, GameClient()->m_MultiViewActivated, MULTI_VIEW))
		{
			GameClient()->m_MultiViewActivated = !GameClient()->m_MultiViewActivated;
		}

		if(DemoHasFollow)
		{
			CUIRect FollowBtn;
			DockRow.VSplitLeft(Gap, nullptr, &DockRow);
			DockRow.VSplitLeft(FollowBtnW, &FollowBtn, &DockRow);
			if(DrawDockTextPill(FollowBtn, pFollowLabel, !GameClient()->m_MultiViewActivated && CurSpecId == SPEC_FOLLOW, SPEC_FOLLOW))
			{
				GameClient()->m_MultiViewActivated = false;
				Spectate(SPEC_FOLLOW);
			}
		}

		// 视野缩放滑杆
		if(ZoomAllowed && DockRow.w >= Px(72.0f))
		{
			DockRow.VSplitLeft(Gap, nullptr, &DockRow);
			CUIRect ZoomLabelR, SliderHit;
			const float ZLabelW = TextRender()->TextWidth(Px(10.5f), pZoomLabel) + Px(6.0f);
			DockRow.VSplitLeft(ZLabelW, &ZoomLabelR, &SliderHit);
			SliderHit.VSplitRight(Px(4.0f), &SliderHit, nullptr);

			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.66f));
			Ui()->DoLabel(&ZoomLabelR, pZoomLabel, Px(10.5f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			constexpr float MinLevel = 4.0f;
			constexpr float MaxLevel = 16.0f;
			const float CurZoom = std::max(0.05f, GameClient()->m_Camera.m_Zoom);
			float CurLevel = 10.0f + std::log(CurZoom) / std::log(CCamera::ZOOM_STEP);
			CurLevel = std::clamp(CurLevel, MinLevel, MaxLevel);

			const bool HotSlider = SliderHit.Inside(Cursor);
			if(HotSlider && RightPressed)
			{
				Console()->ExecuteLine("zoom", IConsole::CLIENT_ID_UNSPECIFIED);
			}
			if(HotSlider && MousePressed)
				Glass.m_DraggingZoom = true;
			if(Glass.m_DraggingZoom && MouseDown && SliderHit.w > Px(12.0f))
			{
				const float Norm = std::clamp((Cursor.x - SliderHit.x) / SliderHit.w, 0.0f, 1.0f);
				const float NewLevel = MinLevel + Norm * (MaxLevel - MinLevel);
				char aZoomCmd[64];
				str_format(aZoomCmd, sizeof(aZoomCmd), "zoom %.2f", NewLevel);
				Console()->ExecuteLine(aZoomCmd, IConsole::CLIENT_ID_UNSPECIFIED);
				CurLevel = NewLevel;
			}

			const float NormVal = std::clamp((CurLevel - MinLevel) / (MaxLevel - MinLevel), 0.0f, 1.0f);
			CUIRect Track = SliderHit;
			Track.HMargin((SliderHit.h - Px(5.0f)) * 0.5f, &Track);
			Track.Draw(ColorRGBA(0.502f, 0.525f, 0.588f, 0.30f), IGraphics::CORNER_ALL, Track.h * 0.5f);

				CUIRect FillTrack = Track;
				FillTrack.w = std::max(Track.h, Track.w * NormVal);
				TClientLiquidGlass::DrawAccent(Graphics(), FillTrack, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, Track.h * 0.5f, false);

				const float ThumbD = Px(13.0f);
				const float ThumbX = SliderHit.x + (SliderHit.w - ThumbD) * NormVal;
				CUIRect Thumb = {ThumbX, SliderHit.y + (SliderHit.h - ThumbD) * 0.5f, ThumbD, ThumbD};
				const float ThumbGlass = Glass.m_DraggingZoom ? 1.0f : (HotSlider ? 0.35f : 0.0f);
				TClientLiquidGlass::DrawTransientGlassKnob(Graphics(), Thumb, ThumbGlass, Glass.m_DraggingZoom);
		}

		// ================== 2. 右侧观战选人抽屉 (spec-drawer liquid-panel) ==================
		const float DrawerW = std::min(Px(276.0f), FullScreen.w * 0.38f);
		const float DrawerPad = Px(14.0f);
		const float HeaderH = Px(24.0f);
		const float HeaderGap = Px(10.0f);
		const float WellPad = Px(7.0f);
		const float GroupHeadH = Px(20.0f);
		const float RowH = Px(32.0f);
		const float RowGap = Px(2.0f);

		const int NumGroupHeaders = (FriendCount > 0 && FriendCount < TotalPlayers) ? 2 : (FriendCount > 0 ? 1 : 0);
		const float TotalContentH = TotalPlayers == 0 ?
			Px(44.0f) :
			(NumGroupHeaders * GroupHeadH + TotalPlayers * RowH + std::max(0, TotalPlayers - 1) * RowGap);

			const float DrawerTopY = FullScreen.y + (GameClient()->m_Voting.IsVoting() ? Px(132.0f) : Px(68.0f));
			const float MaxDrawerH = std::max(Px(160.0f), DockRect.y - DrawerTopY - Px(14.0f));
			const float IdealDrawerH = DrawerPad * 2.0f + HeaderH + HeaderGap + WellPad * 2.0f + TotalContentH;
			const float DrawerH = std::min(MaxDrawerH, IdealDrawerH);

				CUIRect DrawerRect;
				DrawerRect.w = DrawerW;
				DrawerRect.h = DrawerH;
				DrawerRect.x = FullScreen.x + FullScreen.w - Px(18.0f) - DrawerW + Px(16.0f) * (1.0f - EnterK);
				DrawerRect.y = DrawerTopY;

		if(!m_TouchState.m_AnyPressed && WasTouchPressed && !DrawerRect.Inside(Cursor) && !DockRect.Inside(Cursor))
		{
			OnRelease();
			TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
			return;
		}

		TClientLiquidGlass::DrawIngameSurface(Graphics(), DrawerRect, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, Px(22.0f));

		CUIRect DrawerInner = DrawerRect;
		DrawerInner.Margin(DrawerPad, &DrawerInner);

		CUIRect DrawerHead;
		DrawerInner.HSplitTop(HeaderH, &DrawerHead, &DrawerInner);
		DrawerInner.HSplitTop(HeaderGap, nullptr, &DrawerInner);

		char aCountBadge[64];
		str_format(aCountBadge, sizeof(aCountBadge), TCLocalize("%d available"), TotalPlayers);
		const float BadgeW = TextRender()->TextWidth(Px(10.5f), aCountBadge) + Px(16.0f);
		CUIRect HeadTitle, BadgeSlot;
		DrawerHead.VSplitRight(BadgeW, &HeadTitle, &BadgeSlot);
		HeadTitle.VSplitRight(Px(8.0f), &HeadTitle, nullptr);

		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
		Ui()->DoLabel(&HeadTitle, TCLocalize("Spectate target"), Px(14.0f), TEXTALIGN_ML);

		BadgeSlot.HMargin(Px(1.5f), &BadgeSlot);
		TClientLiquidGlass::DrawOutlinedPill(Graphics(), BadgeSlot,
			ColorRGBA(0.502f, 0.525f, 0.588f, 0.20f),
			ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f),
			IGraphics::CORNER_ALL, BadgeSlot.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.86f));
		Ui()->DoLabel(&BadgeSlot, aCountBadge, Px(10.0f), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		// 内嵌列表容器
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), DrawerInner);
		CUIRect ListViewport = DrawerInner;
		ListViewport.Margin(WellPad, &ListViewport);

		Glass.m_MaxScroll = std::max(0.0f, TotalContentH - ListViewport.h);
		Glass.m_ScrollTarget = std::clamp(Glass.m_ScrollTarget, 0.0f, Glass.m_MaxScroll);
		const float SmoothDt = std::clamp(Client()->RenderFrameTime() * 18.0f, 0.0f, 1.0f);
		Glass.m_ScrollCurrent = mix(Glass.m_ScrollCurrent, Glass.m_ScrollTarget, SmoothDt);
		if(std::fabs(Glass.m_ScrollCurrent - Glass.m_ScrollTarget) < 0.25f)
			Glass.m_ScrollCurrent = Glass.m_ScrollTarget;

		Ui()->ClipEnable(&ListViewport);
		if(TotalPlayers == 0)
		{
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.56f));
			Ui()->DoLabel(&ListViewport, TCLocalize("No players in game"), Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		else
		{
			const float RowW = Glass.m_MaxScroll > 0.5f ? (ListViewport.w - Px(7.0f)) : ListViewport.w;
			float CurY = ListViewport.y - Glass.m_ScrollCurrent;

			const auto DrawDrawerGroupLabel = [&](const char *pGroupText, const ColorRGBA &Col) {
				CUIRect GRect = {ListViewport.x + Px(6.0f), CurY, RowW - Px(12.0f), GroupHeadH};
				if(GRect.y + GRect.h >= ListViewport.y && GRect.y <= ListViewport.y + ListViewport.h)
				{
					TextRender()->TextColor(Col);
					Ui()->DoLabel(&GRect, pGroupText, Px(10.5f), TEXTALIGN_ML);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				CurY += GroupHeadH;
			};

			for(int i = 0; i < TotalPlayers; ++i)
			{
				if(FriendCount > 0 && i == 0)
					DrawDrawerGroupLabel(TCLocalize("Friends"), color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClMessageFriendColor)));
				else if(FriendCount > 0 && i == FriendCount)
					DrawDrawerGroupLabel(TCLocalize("Others"), ColorRGBA(0.886f, 0.910f, 0.949f, 0.60f));

				CUIRect Row = {ListViewport.x, CurY, RowW, RowH};
				CurY += RowH + RowGap;

				if(Row.y + Row.h < ListViewport.y || Row.y > ListViewport.y + ListViewport.h)
					continue;

				const SSpecEntry &Entry = aDisplay[aDisplayOrder[i]];
				const CNetObj_PlayerInfo *pInfo = Entry.m_pInfo;
				const int SpectatorClientId = pInfo->m_ClientId;
				const int DDTeam = Entry.m_DdTeam;

				const bool IsFollowingThis = GameClient()->m_MultiViewActivated ?
					(GameClient()->m_aMultiViewId[SpectatorClientId] != 0) :
					(CurSpecId == SpectatorClientId);
				const bool RowHovered = ListViewport.Inside(Cursor) && Row.Inside(Cursor) && !Glass.m_DraggingZoom;

				if(RowHovered)
				{
					m_SelectedSpectatorId = SpectatorClientId;
					if(MousePressed)
					{
						if(GameClient()->m_MultiViewActivated)
						{
							if(GameClient()->m_MultiViewTeam == DDTeam)
							{
								GameClient()->m_aMultiViewId[SpectatorClientId] = !GameClient()->m_aMultiViewId[SpectatorClientId];
								const int ActiveSpecId = GameClient()->m_Snap.m_SpecInfo.m_SpectatorId;
								if(ActiveSpecId < 0 || !GameClient()->m_aMultiViewId[ActiveSpecId])
								{
									int NewClientId = GameClient()->FindFirstMultiViewId();
									if(NewClientId < MAX_CLIENTS && NewClientId >= 0)
									{
										GameClient()->CleanMultiViewId(NewClientId);
										GameClient()->m_aMultiViewId[NewClientId] = true;
										Spectate(NewClientId);
									}
								}
							}
							else
							{
								GameClient()->ResetMultiView();
								Spectate(SpectatorClientId);
								m_MultiViewActivateDelay = Client()->LocalTime() + 0.3f;
							}
						}
						else
						{
							Spectate(SpectatorClientId);
						}
					}
				}

				if(IsFollowingThis)
				{
					const ColorRGBA Acc = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, Row.x, Row.y);
					TClientLiquidGlass::DrawOutlinedPill(Graphics(), Row,
						Acc.WithAlpha(0.22f),
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.28f),
						IGraphics::CORNER_ALL, Px(10.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				}
				else if(RowHovered)
				{
					Row.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, Px(10.0f));
				}

				const bool InactiveDemoChar = IsDemo && !GameClient()->m_Snap.m_aCharacters[SpectatorClientId].m_Active;
				const float ContentAlpha = InactiveDemoChar ? 0.45f : 1.0f;

				CUIRect InnerR = Row;
				InnerR.VMargin(Px(8.0f), &InnerR);

				CUIRect TeeSlot;
				InnerR.VSplitLeft(Px(24.0f), &TeeSlot, &InnerR);
				InnerR.VSplitLeft(Px(5.0f), nullptr, &InnerR);

				CTeeRenderInfo TeeInfo = GameClient()->m_aClients[SpectatorClientId].m_RenderInfo;
				TeeInfo.m_Size = Px(21.0f);
				if(GameClient()->m_Snap.m_pGameInfoObj && (GameClient()->m_Snap.m_pGameInfoObj->m_GameFlags & GAMEFLAG_FLAGS) &&
					GameClient()->m_Snap.m_pGameDataObj && (GameClient()->m_Snap.m_pGameDataObj->m_FlagCarrierRed == SpectatorClientId || GameClient()->m_Snap.m_pGameDataObj->m_FlagCarrierBlue == SpectatorClientId))
				{
					Graphics()->TextureSet(GameClient()->m_Snap.m_pGameDataObj->m_FlagCarrierBlue == SpectatorClientId ? GameClient()->m_GameSkin.m_SpriteFlagBlue : GameClient()->m_GameSkin.m_SpriteFlagRed);
					Graphics()->QuadsBegin();
					Graphics()->QuadsSetSubset(1, 0, 0, 1);
					IGraphics::CQuadItem QuadItem(TeeSlot.x + Px(1.0f), TeeSlot.y + Px(2.0f), Px(9.0f), Px(18.0f));
					Graphics()->QuadsDrawTL(&QuadItem, 1);
					Graphics()->QuadsEnd();
				}
				const CAnimState *pIdleState = CAnimState::GetIdle();
				vec2 OffsetToMid;
				CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
				RenderTools()->RenderTee(pIdleState, &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f),
					vec2(TeeSlot.x + TeeSlot.w * 0.5f, TeeSlot.y + TeeSlot.h * 0.5f + OffsetToMid.y), ContentAlpha);

				// 右侧队伍标签 / 多视图标记 / 好友心标
				if(GameClient()->m_MultiViewActivated && (GameClient()->m_aMultiViewId[SpectatorClientId] || GameClient()->m_MultiViewTeam == DDTeam))
				{
					CUIRect MvSlot;
					InnerR.VSplitRight(Px(16.0f), &InnerR, &MvSlot);
					InnerR.VSplitRight(Px(4.0f), &InnerR, nullptr);
					TextRender()->TextColor(GameClient()->m_aMultiViewId[SpectatorClientId] ? ColorRGBA(0.204f, 0.780f, 0.349f, 0.95f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.40f));
					Ui()->DoLabel(&MvSlot, GameClient()->m_aMultiViewId[SpectatorClientId] ? "⬤" : "◯", Px(10.0f), TEXTALIGN_MC);
				}

				if(DDTeam != TEAM_FLOCK)
				{
					char aTeamTag[16];
					str_format(aTeamTag, sizeof(aTeamTag), "#%d", DDTeam);
					const float TagW = TextRender()->TextWidth(Px(9.5f), aTeamTag) + Px(11.0f);
					CUIRect TeamSlot, TeamPill;
					InnerR.VSplitRight(TagW, &InnerR, &TeamSlot);
					InnerR.VSplitRight(Px(5.0f), &InnerR, nullptr);
					TeamPill = TeamSlot;
					TeamPill.HMargin(Px(6.5f), &TeamPill);
					const ColorRGBA TeamCol = GameClient()->GetDDTeamColor(DDTeam);
					TClientLiquidGlass::DrawOutlinedPill(Graphics(), TeamPill,
						TeamCol.WithAlpha(0.26f),
						TeamCol.WithAlpha(0.50f),
						IGraphics::CORNER_ALL, TeamPill.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
					TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.92f * ContentAlpha));
					Ui()->DoLabel(&TeamPill, aTeamTag, Px(9.5f), TEXTALIGN_MC);
				}

				if(Entry.m_Friend)
				{
					CUIRect HeartSlot;
					InnerR.VSplitRight(Px(14.0f), &InnerR, &HeartSlot);
					InnerR.VSplitRight(Px(4.0f), &InnerR, nullptr);
					TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
					TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
					TextRender()->TextColor(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClMessageFriendColor)).WithAlpha(0.95f * ContentAlpha));
					Ui()->DoLabel(&HeartSlot, FontIcon::HEART, Px(10.0f), TEXTALIGN_MC);
					TextRender()->SetRenderFlags(0);
					TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
				}

				char aFullName[96];
				if(g_Config.m_ClShowIds)
				{
					char aIdPrefix[16];
					GameClient()->FormatClientId(SpectatorClientId, aIdPrefix, EClientIdFormat::INDENT_AUTO);
					str_format(aFullName, sizeof(aFullName), "%s%s", aIdPrefix, GameClient()->StreamerName(SpectatorClientId));
				}
				else
				{
					str_copy(aFullName, GameClient()->StreamerName(SpectatorClientId));
				}

				ColorRGBA NameColor = IsFollowingThis ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f * ContentAlpha) : ColorRGBA(0.949f, 0.957f, 0.980f, (RowHovered ? 0.98f : 0.88f) * ContentAlpha);
				if(SpectatorClientId >= 0 && g_Config.m_TcWarList && g_Config.m_TcWarListSpectate && GameClient()->m_WarList.GetAnyWar(SpectatorClientId))
					NameColor = GameClient()->m_WarList.GetPriorityColor(SpectatorClientId).WithAlpha(ContentAlpha);

				TextRender()->TextColor(NameColor);
				SLabelProperties NameProps;
				NameProps.m_MaxWidth = InnerR.w;
				NameProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&InnerR, aFullName, Px(12.0f), TEXTALIGN_ML, NameProps);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
		Ui()->ClipDisable();

		if(Glass.m_MaxScroll > 0.5f)
		{
			const float TrackH = ListViewport.h;
			const float ThumbH = std::max(Px(22.0f), TrackH * (ListViewport.h / std::max(1.0f, TotalContentH)));
			const float ThumbY = ListViewport.y + (TrackH - ThumbH) * (Glass.m_ScrollCurrent / Glass.m_MaxScroll);
			CUIRect ScrollThumb = {ListViewport.x + ListViewport.w - Px(3.5f), ThumbY, Px(3.0f), ThumbH};
			ScrollThumb.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.28f), IGraphics::CORNER_ALL, ScrollThumb.w * 0.5f);
		}

		TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
		RenderTools()->RenderCursor(Cursor, 24.0f);
		return;
	}

	// draw background
	float Width = 400 * 3.0f * Graphics()->ScreenAspect();
	float Height = 400 * 3.0f;
	float ObjWidth = 300.0f;
	float FontSize = 20.0f;
	float BigFontSize = 20.0f;
	float StartY = -190.0f;
	float LineHeight = 60.0f;
	float TeeSizeMod = 1.0f;
	float RoundRadius = 30.0f;
	bool MultiViewSelected = false;
	int PerLine = 8;
	float BoxMove = -10.0f;
	float BoxOffset = 0.0f;

	if(TotalPlayers > 96)
	{
		FontSize = 15.0f;
		LineHeight = 15.0f;
		TeeSizeMod = 0.3f;
		PerLine = 32;
		RoundRadius = 5.0f;
		BoxMove = 3.0f;
		BoxOffset = 6.0f;
	}
	else if(TotalPlayers > 64)
	{
		FontSize = 16.0f;
		LineHeight = 19.0f;
		TeeSizeMod = 0.45f;
		PerLine = 24;
		RoundRadius = 6.0f;
		BoxMove = 3.0f;
		BoxOffset = 6.0f;
	}
	else if(TotalPlayers > 32)
	{
		FontSize = 18.0f;
		LineHeight = 30.0f;
		TeeSizeMod = 0.7f;
		PerLine = 16;
		RoundRadius = 10.0f;
		BoxMove = 3.0f;
		BoxOffset = 6.0f;
	}
	if(TotalPlayers > 16)
	{
		ObjWidth = 600.0f;
	}

	// TClient: 好友与其余玩家分列后总列数可能比旧布局多一列，按实际列数加宽面板
	const int TotalColumns = (FriendCount > 0 ? (FriendCount + PerLine - 1) / PerLine : 0) +
				 (TotalPlayers - FriendCount + PerLine - 1) / PerLine;
	ObjWidth = std::max(ObjWidth, ((TotalColumns - 1) * 290.0f + 340.0f) / 2.0f);

	// TClient: 分组标题占所在列高度，两段并排（好友列 + 其他列），
	// 面板按最高一段向下加长，底部不被裁掉。
	const float TitleHeight = std::clamp(LineHeight * 0.5f, 12.0f, 15.0f);
	const float TitleFontSize = TitleHeight * 0.8f;
	const float ExtraHeight = std::max(0.0f,
		tclient_spectator_friends::SplitColumnHeight(TotalPlayers, FriendCount, PerLine, LineHeight, TitleHeight) -
		tclient_spectator_friends::BaseMaxColumnHeight(TotalPlayers, PerLine, LineHeight));

	const vec2 ScreenSize = vec2(Width, Height);
	const vec2 ScreenCenter = ScreenSize / 2.0f;
	CUIRect SpectatorRect = {Width / 2.0f - ObjWidth, Height / 2.0f - 300.0f, ObjWidth * 2.0f, 600.0f + ExtraHeight};
	CUIRect SpectatorMouseRect;
	SpectatorRect.Margin(20.0f, &SpectatorMouseRect);

	const bool WasTouchPressed = m_TouchState.m_AnyPressed;
	Ui()->UpdateTouchState(m_TouchState);
	if(m_TouchState.m_AnyPressed)
	{
		const vec2 TouchPos = (m_TouchState.m_PrimaryPosition - vec2(0.5f, 0.5f)) * ScreenSize;
		if(SpectatorMouseRect.Inside(ScreenCenter + TouchPos))
		{
			m_SelectorMouse = TouchPos;
		}
	}
	else if(WasTouchPressed)
	{
		const vec2 TouchPos = (m_TouchState.m_PrimaryPosition - vec2(0.5f, 0.5f)) * ScreenSize;
		if(!SpectatorRect.Inside(ScreenCenter + TouchPos))
		{
			OnRelease();
			return;
		}
	}

	Graphics()->MapScreenToSize(Width, Height);

	if(IngameGlass)
		TClientLiquidGlass::DrawIngameSurface(Graphics(), SpectatorRect, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, 40.0f);
	else
		SpectatorRect.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.3f), IGraphics::CORNER_ALL, 20.0f);

	// clamp mouse position to selector area
	m_SelectorMouse.x = std::clamp(m_SelectorMouse.x, -(ObjWidth - 20.0f), ObjWidth - 20.0f);
	m_SelectorMouse.y = std::clamp(m_SelectorMouse.y, -280.0f, 280.0f);

	const bool MousePressed = Input()->KeyPress(KEY_MOUSE_1) || m_TouchState.m_PrimaryPressed;

	auto DrawSpecTopPill = [&](float PillX, float PillY, float PillW, float PillH) {
		if(IngameGlass)
		{
			CUIRect Pill = {PillX, PillY, PillW, PillH};
			TClientLiquidGlass::DrawSegLens(Graphics(), Pill, false);
		}
		else
		{
			Graphics()->DrawRect(PillX, PillY, PillW, PillH, ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, 20.0f);
		}
	};

	// draw selections
	if((Client()->State() == IClient::STATE_DEMOPLAYBACK && GameClient()->m_DemoSpecId == SPEC_FREEVIEW) ||
		(Client()->State() != IClient::STATE_DEMOPLAYBACK && GameClient()->m_Snap.m_SpecInfo.m_SpectatorId == SPEC_FREEVIEW))
	{
		DrawSpecTopPill(Width / 2.0f - (ObjWidth - 20.0f), Height / 2.0f - 280.0f, ((ObjWidth * 2.0f) / 3.0f) - 40.0f, 60.0f);
	}

	if(GameClient()->m_MultiViewActivated)
	{
		DrawSpecTopPill(Width / 2.0f - (ObjWidth - 20.0f) + (ObjWidth * 2.0f / 3.0f), Height / 2.0f - 280.0f, ((ObjWidth * 2.0f) / 3.0f) - 40.0f, 60.0f);
	}

	if(Client()->State() == IClient::STATE_DEMOPLAYBACK && GameClient()->m_Snap.m_LocalClientId >= 0 && GameClient()->m_DemoSpecId == SPEC_FOLLOW)
	{
		DrawSpecTopPill(Width / 2.0f - (ObjWidth - 20.0f) + (ObjWidth * 2.0f * 2.0f / 3.0f), Height / 2.0f - 280.0f, ((ObjWidth * 2.0f) / 3.0f) - 40.0f, 60.0f);
	}

	bool FreeViewSelected = false;
	if(m_SelectorMouse.x >= -(ObjWidth - 20.0f) && m_SelectorMouse.x <= -(ObjWidth - 20.0f) + ((ObjWidth * 2.0f) / 3.0f) - 40.0f &&
		m_SelectorMouse.y >= -280.0f && m_SelectorMouse.y <= -220.0f)
	{
		m_SelectedSpectatorId = SPEC_FREEVIEW;
		FreeViewSelected = true;
		if(MousePressed)
		{
			GameClient()->m_MultiViewActivated = false;
			Spectate(m_SelectedSpectatorId);
		}
	}
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, FreeViewSelected ? 1.0f : 0.5f);
	TextRender()->Text(Width / 2.0f - (ObjWidth - 40.0f), Height / 2.0f - 280.f + (60.f - BigFontSize) / 2.f, BigFontSize, Localize("Free-View"), -1.0f);

	if(m_SelectorMouse.x >= -(ObjWidth - 20.0f) + (ObjWidth * 2.0f / 3.0f) && m_SelectorMouse.x <= -(ObjWidth - 20.0f) + (ObjWidth * 2.0f / 3.0f) + ((ObjWidth * 2.0f) / 3.0f) - 40.0f &&
		m_SelectorMouse.y >= -280.0f && m_SelectorMouse.y <= -220.0f)
	{
		m_SelectedSpectatorId = MULTI_VIEW;
		MultiViewSelected = true;
		if(MousePressed)
		{
			GameClient()->m_MultiViewActivated = true;
		}
	}
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, MultiViewSelected ? 1.0f : 0.5f);
	TextRender()->Text(Width / 2.0f - (ObjWidth - 40.0f) + (ObjWidth * 2.0f / 3.0f), Height / 2.0f - 280.f + (60.f - BigFontSize) / 2.f, BigFontSize, Localize("Multi-View"), -1.0f);

	if(Client()->State() == IClient::STATE_DEMOPLAYBACK && GameClient()->m_Snap.m_LocalClientId >= 0)
	{
		bool FollowSelected = false;
		if(m_SelectorMouse.x >= -(ObjWidth - 20.0f) + (ObjWidth * 2.0f * 2.0f / 3.0f) && m_SelectorMouse.x <= -(ObjWidth - 20.0f) + (ObjWidth * 2.0f * 2.0f / 3.0f) + ((ObjWidth * 2.0f) / 3.0f) - 40.0f &&
			m_SelectorMouse.y >= -280.0f && m_SelectorMouse.y <= -220.0f)
		{
			m_SelectedSpectatorId = SPEC_FOLLOW;
			FollowSelected = true;
			if(MousePressed)
			{
				GameClient()->m_MultiViewActivated = false;
				Spectate(m_SelectedSpectatorId);
			}
		}
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, FollowSelected ? 1.0f : 0.5f);
		TextRender()->Text(Width / 2.0f - (ObjWidth - 40.0f) + (ObjWidth * 2.0f * 2.0f / 3.0f), Height / 2.0f - 280.0f + (60.f - BigFontSize) / 2.f, BigFontSize, Localize("Follow"), -1.0f);
	}

	float x = -(ObjWidth - 35.0f), y = StartY;

	int OldDDTeam = -1;

	// TClient: 好友 / 其余玩家 两组标题，好友组标题使用好友色。
	const auto DrawGroupTitle = [&](const char *pTitle, const ColorRGBA &TitleColor) {
		const float TitleLeft = Width / 2.0f + x - 10.0f + BoxOffset;
		const float TitleTop = Height / 2.0f + y + BoxMove;
		TextRender()->TextColor(TitleColor);
		TextRender()->Text(TitleLeft, TitleTop + (TitleHeight - TitleFontSize) / 2.0f, TitleFontSize, pTitle, -1.0f);
		Graphics()->DrawRect(TitleLeft, TitleTop + TitleHeight - 1.0f, 270.0f - BoxOffset, 1.0f,
			ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_NONE, 0.0f);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		y += TitleHeight;
	};

	int SectionRows = 0; // 当前段在当前列已画的行数
	for(int i = 0; i < TotalPlayers; ++i)
	{
		// 好友段与其余段各自占列：进入新段（"其他"段）强制换新列，
		// 段内列满才继续换列 —— 这就是"好友一列、其他一列"的分栏。
		const bool SectionStart = i == 0 || i == FriendCount;
		if(SectionStart)
		{
			if(i > 0)
				x += 290.0f;
			y = StartY;
			SectionRows = 0;
		}
		else if(SectionRows == PerLine)
		{
			x += 290.0f;
			y = StartY;
			SectionRows = 0;
		}

		if(FriendCount > 0 && i == 0)
			DrawGroupTitle(TCLocalize("Friends"), color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClMessageFriendColor)));
		else if(FriendCount > 0 && i == FriendCount)
			DrawGroupTitle(TCLocalize("Others"), ColorRGBA(1.0f, 1.0f, 1.0f, 0.85f));

		const SSpecEntry &Entry = aDisplay[aDisplayOrder[i]];
		const CNetObj_PlayerInfo *pInfo = Entry.m_pInfo;
		const int SpectatorClientId = pInfo->m_ClientId;
		const int DDTeam = Entry.m_DdTeam;
		// 好友边界和列边界都断开队伍底色，标题行两侧不连成一块
		const bool StartsGroup = SectionRows == 0;
		const bool EndsGroup = i + 1 == TotalPlayers || SectionRows + 1 == PerLine || i + 1 == FriendCount;
		const int NextDDTeam = EndsGroup ? 0 : aDisplay[aDisplayOrder[i + 1]].m_DdTeam;

		if(DDTeam != TEAM_FLOCK)
		{
			const ColorRGBA Color = GameClient()->GetDDTeamColor(DDTeam).WithAlpha(0.5f);
			int Corners = 0;
			if(StartsGroup || OldDDTeam != DDTeam)
				Corners |= IGraphics::CORNER_TL | IGraphics::CORNER_TR;
			if(EndsGroup || NextDDTeam != DDTeam)
				Corners |= IGraphics::CORNER_BL | IGraphics::CORNER_BR;
			Graphics()->DrawRect(Width / 2.0f + x - 10.0f + BoxOffset, Height / 2.0f + y + BoxMove, 270.0f - BoxOffset, LineHeight, Color, Corners, RoundRadius);
		}

		OldDDTeam = DDTeam;

		if((Client()->State() == IClient::STATE_DEMOPLAYBACK && GameClient()->m_DemoSpecId == SpectatorClientId) || (Client()->State() != IClient::STATE_DEMOPLAYBACK && GameClient()->m_Snap.m_SpecInfo.m_SpectatorId == SpectatorClientId))
		{
			Graphics()->DrawRect(Width / 2.0f + x - 10.0f + BoxOffset, Height / 2.0f + y + BoxMove, 270.0f - BoxOffset, LineHeight, ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, RoundRadius);
		}

		bool PlayerSelected = false;
		if(m_SelectorMouse.x >= x - 10.0f && m_SelectorMouse.x < x + 260.0f &&
			m_SelectorMouse.y >= y - (LineHeight / 6.0f) && m_SelectorMouse.y < y + (LineHeight * 5.0f / 6.0f))
		{
			m_SelectedSpectatorId = SpectatorClientId;
			PlayerSelected = true;
			if(MousePressed)
			{
				if(GameClient()->m_MultiViewActivated)
				{
					if(GameClient()->m_MultiViewTeam == DDTeam)
					{
						GameClient()->m_aMultiViewId[m_SelectedSpectatorId] = !GameClient()->m_aMultiViewId[m_SelectedSpectatorId];
						const int SpectatorId = GameClient()->m_Snap.m_SpecInfo.m_SpectatorId;
						if(SpectatorId < 0 || !GameClient()->m_aMultiViewId[SpectatorId])
						{
							int NewClientId = GameClient()->FindFirstMultiViewId();
							if(NewClientId < MAX_CLIENTS && NewClientId >= 0)
							{
								GameClient()->CleanMultiViewId(NewClientId);
								GameClient()->m_aMultiViewId[NewClientId] = true;
								Spectate(NewClientId);
							}
						}
					}
					else
					{
						GameClient()->ResetMultiView();
						Spectate(m_SelectedSpectatorId);
						m_MultiViewActivateDelay = Client()->LocalTime() + 0.3f;
					}
				}
				else
				{
					Spectate(m_SelectedSpectatorId);
				}
			}
		}
		float TeeAlpha;
		if(Client()->State() == IClient::STATE_DEMOPLAYBACK &&
			!GameClient()->m_Snap.m_aCharacters[SpectatorClientId].m_Active)
		{
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 0.25f);
			TeeAlpha = 0.5f;
		}
		else
		{
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, PlayerSelected ? 1.0f : 0.5f);
			TeeAlpha = 1.0f;
		}
		CTextCursor NameCursor;
		NameCursor.SetPosition(vec2(Width / 2.0f + x + 50.0f, Height / 2.0f + y + BoxMove + (LineHeight - FontSize) / 2.f));
		NameCursor.m_FontSize = FontSize;
		NameCursor.m_Flags |= TEXTFLAG_ELLIPSIS_AT_END;
		NameCursor.m_LineWidth = 180.0f;
		if(g_Config.m_ClShowIds)
		{
			char aClientId[16];
			GameClient()->FormatClientId(SpectatorClientId, aClientId, EClientIdFormat::INDENT_AUTO);
			TextRender()->TextEx(&NameCursor, aClientId);
		}

		// TClient
		// [TClient] 审计修复（2026-11-20 P3）：id=0 的玩家也应有战争名单着色
		if(pInfo->m_ClientId >= 0 && g_Config.m_TcWarList && g_Config.m_TcWarListSpectate && GameClient()->m_WarList.GetAnyWar(pInfo->m_ClientId))
		{
			TextRender()->TextColor(GameClient()->m_WarList.GetPriorityColor(pInfo->m_ClientId));
		}

		TextRender()->TextEx(&NameCursor, GameClient()->StreamerName(SpectatorClientId));

		if(GameClient()->m_MultiViewActivated)
		{
			if(GameClient()->m_aMultiViewId[SpectatorClientId])
			{
				TextRender()->TextColor(0.1f, 1.0f, 0.1f, PlayerSelected ? 1.0f : 0.5f);
				TextRender()->Text(Width / 2.0f + x + 50.0f + 180.0f, Height / 2.0f + y + BoxMove + (LineHeight - FontSize) / 2.f, FontSize - 3, "⬤", 220.0f);
			}
			else if(GameClient()->m_MultiViewTeam == DDTeam)
			{
				TextRender()->TextColor(1.0f, 0.1f, 0.1f, PlayerSelected ? 1.0f : 0.5f);
				TextRender()->Text(Width / 2.0f + x + 50.0f + 180.0f, Height / 2.0f + y + BoxMove + (LineHeight - FontSize) / 2.f, FontSize - 3, "◯", 220.0f);
			}
		}

		// flag
		if(GameClient()->m_Snap.m_pGameInfoObj && (GameClient()->m_Snap.m_pGameInfoObj->m_GameFlags & GAMEFLAG_FLAGS) &&
			GameClient()->m_Snap.m_pGameDataObj && (GameClient()->m_Snap.m_pGameDataObj->m_FlagCarrierRed == SpectatorClientId || GameClient()->m_Snap.m_pGameDataObj->m_FlagCarrierBlue == SpectatorClientId))
		{
			if(GameClient()->m_Snap.m_pGameDataObj->m_FlagCarrierBlue == SpectatorClientId)
				Graphics()->TextureSet(GameClient()->m_GameSkin.m_SpriteFlagBlue);
			else
				Graphics()->TextureSet(GameClient()->m_GameSkin.m_SpriteFlagRed);

			Graphics()->QuadsBegin();
			Graphics()->QuadsSetSubset(1, 0, 0, 1);

			float Size = LineHeight;
			IGraphics::CQuadItem QuadItem(Width / 2.0f + x - LineHeight / 5.0f, Height / 2.0f + y - LineHeight / 3.0f, Size / 2.0f, Size);
			Graphics()->QuadsDrawTL(&QuadItem, 1);
			Graphics()->QuadsEnd();
		}

		CTeeRenderInfo TeeInfo = GameClient()->m_aClients[SpectatorClientId].m_RenderInfo;
		TeeInfo.m_Size *= TeeSizeMod;

		const CAnimState *pIdleState = CAnimState::GetIdle();
		vec2 OffsetToMid;
		CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
		vec2 TeeRenderPos(Width / 2.0f + x + 20.0f, Height / 2.0f + y + BoxMove + LineHeight / 2.0f + OffsetToMid.y);

		RenderTools()->RenderTee(pIdleState, &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos, TeeAlpha);

		if(Entry.m_Friend)
		{
			TextRender()->TextColor(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClMessageFriendColor)));
			TextRender()->Text(Width / 2.0f + x - TeeInfo.m_Size / 2.0f, Height / 2.0f + y + BoxMove + (LineHeight - FontSize) / 2.f, FontSize, "♥", 220.0f);
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		}

		++SectionRows;
		y += LineHeight;
	}
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	RenderTools()->RenderCursor(ScreenCenter + m_SelectorMouse, 48.0f);
}

void CSpectator::OnReset()
{
	m_WasActive = false;
	m_Active = false;
	m_SelectedSpectatorId = NO_SELECTION;
	GlassSpecState() = SGlassSpectatorState{};
}

void CSpectator::Spectate(int SpectatorId)
{
	if(Client()->State() == IClient::STATE_DEMOPLAYBACK)
	{
		GameClient()->m_DemoSpecId = std::clamp(SpectatorId, (int)SPEC_FOLLOW, MAX_CLIENTS - 1);
		// The tick must be rendered for the spectator mode to be updated, so we do it manually when demo playback is paused
		// TODO: https://github.com/ddnet/ddnet/issues/11681
		if(DemoPlayer()->BaseInfo()->m_Paused)
			GameClient()->m_Menus.DemoSeekTick(IDemoPlayer::TICK_CURRENT);
		return;
	}

	if(GameClient()->m_FastPractice.ConsumeSpectate(SpectatorId))
		return;

	if(GameClient()->m_Snap.m_SpecInfo.m_SpectatorId == SpectatorId)
		return;

	if(Client()->IsSixup())
	{
		protocol7::CNetMsg_Cl_SetSpectatorMode Msg;
		if(SpectatorId == SPEC_FREEVIEW)
		{
			Msg.m_SpecMode = protocol7::SPEC_FREEVIEW;
			Msg.m_SpectatorId = -1;
		}
		else
		{
			Msg.m_SpecMode = protocol7::SPEC_PLAYER;
			Msg.m_SpectatorId = SpectatorId;
		}
		Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL, true);
		return;
	}
	CNetMsg_Cl_SetSpectatorMode Msg;
	Msg.m_SpectatorId = SpectatorId;
	Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL);
}

void CSpectator::SpectateClosest()
{
	if(!CanChangeSpectatorId())
		return;

	const CGameClient::CSnapState &Snap = GameClient()->m_Snap;
	int SpectatorId = Snap.m_SpecInfo.m_SpectatorId;

	int NewSpectatorId = -1;

	vec2 CurPosition = GameClient()->m_Camera.m_Center;
	if(SpectatorId != SPEC_FREEVIEW)
	{
		const CNetObj_Character &CurCharacter = Snap.m_aCharacters[SpectatorId].m_Cur;
		CurPosition = vec2(CurCharacter.m_X, CurCharacter.m_Y);
	}

	int ClosestDistance = std::numeric_limits<int>::max();
	for(int ClientId = 0; ClientId < MAX_CLIENTS; ClientId++)
	{
		if(ClientId == SpectatorId || !Snap.m_aCharacters[ClientId].m_Active || !Snap.m_apPlayerInfos[ClientId] || Snap.m_apPlayerInfos[ClientId]->m_Team == TEAM_SPECTATORS)
			continue;

		if(Client()->State() != IClient::STATE_DEMOPLAYBACK && ClientId == Snap.m_LocalClientId)
			continue;

		const CNetObj_Character &MaybeClosestCharacter = Snap.m_aCharacters[ClientId].m_Cur;
		int Distance = distance(CurPosition, vec2(MaybeClosestCharacter.m_X, MaybeClosestCharacter.m_Y));
		if(NewSpectatorId == -1 || Distance < ClosestDistance)
		{
			NewSpectatorId = ClientId;
			ClosestDistance = Distance;
		}
	}
	if(NewSpectatorId > -1)
		Spectate(NewSpectatorId);
}
