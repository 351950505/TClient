/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "scoreboard.h"

#include <base/dbg.h>
#include <base/time.h>

#include <engine/console.h>
#include <engine/demo.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <generated/client_data7.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/countryflags.h>
#include <game/client/components/motd.h>
#include <game/client/components/statboard.h>
#include <game/client/components/tclient/gradient.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>

// Horizontal spacing of the scoreboard contents, both to its edges and between columns
static constexpr float MARGIN = 10.0f;

CScoreboard::CScoreboard()
{
	CScoreboard::OnReset();
}

void CScoreboard::SetUiMousePos(vec2 Pos)
{
	const vec2 WindowSize = vec2(Graphics()->WindowWidth(), Graphics()->WindowHeight());
	const CUIRect *pScreen = Ui()->Screen();

	const vec2 UpdatedMousePos = Ui()->UpdatedMousePos();
	Pos = Pos / vec2(pScreen->w, pScreen->h) * WindowSize;
	Ui()->OnCursorMove(Pos.x - UpdatedMousePos.x, Pos.y - UpdatedMousePos.y);
}

void CScoreboard::LockMouse()
{
	Ui()->ClosePopupMenus();
	m_MouseUnlocked = false;
	SetUiMousePos(m_LastMousePos.value());
	m_LastMousePos = Ui()->MousePos();
}

void CScoreboard::ConKeyScoreboard(IConsole::IResult *pResult, void *pUserData)
{
	CScoreboard *pSelf = static_cast<CScoreboard *>(pUserData);

	pSelf->GameClient()->m_Spectator.OnRelease();
	pSelf->GameClient()->m_Emoticon.OnRelease();

	pSelf->m_Active = pResult->GetInteger(0) != 0;

	if(!pSelf->IsActive() && pSelf->m_MouseUnlocked)
	{
		pSelf->LockMouse();
	}
}

void CScoreboard::ConToggleScoreboardCursor(IConsole::IResult *pResult, void *pUserData)
{
	CScoreboard *pSelf = static_cast<CScoreboard *>(pUserData);

	if(!pSelf->IsActive() ||
		pSelf->GameClient()->m_Menus.IsActive() ||
		pSelf->GameClient()->m_Chat.IsActive() ||
		pSelf->Client()->State() == IClient::STATE_DEMOPLAYBACK)
	{
		return;
	}

	pSelf->m_MouseUnlocked = !pSelf->m_MouseUnlocked;

	if(!pSelf->m_MouseUnlocked)
	{
		pSelf->Ui()->ClosePopupMenus();
	}

	vec2 OldMousePos = pSelf->Ui()->MousePos();

	if(pSelf->m_LastMousePos == std::nullopt)
	{
		pSelf->SetUiMousePos(pSelf->Ui()->Screen()->Center());
	}
	else
	{
		pSelf->SetUiMousePos(pSelf->m_LastMousePos.value());
	}

	// save pos, so moving the mouse in esc menu doesn't change the position
	pSelf->m_LastMousePos = OldMousePos;
}

void CScoreboard::OnConsoleInit()
{
	Console()->Register("+scoreboard", "", CFGFLAG_CLIENT, ConKeyScoreboard, this, "Show scoreboard");
	Console()->Register("toggle_scoreboard_cursor", "", CFGFLAG_CLIENT, ConToggleScoreboardCursor, this, "Toggle scoreboard cursor");
}

void CScoreboard::OnInit()
{
	m_DeadTeeTexture = Graphics()->LoadTexture("deadtee.png", IStorage::TYPE_ALL);
}

void CScoreboard::OnReset()
{
	m_Active = false;
	m_MouseUnlocked = false;
	m_LastMousePos = std::nullopt;
	m_FriendsScrollRegion.Reset();
	m_MainScrollRegion.Reset();
	m_RedScrollRegion.Reset();
	m_BlueScrollRegion.Reset();
}

void CScoreboard::ResetTexts()
{
	for(CPlayerElement &Player : m_aPlayers)
	{
		Player.m_Score.Reset(TextRender());
		Player.m_ScoreMillis.Reset(TextRender());
		Player.m_Name.Reset(TextRender());
		Player.m_FriendName.Reset(TextRender());
		Player.m_MuteMark.Reset(TextRender());
		Player.m_VoteMark.Reset(TextRender());
		Player.m_ReadyMark.Reset(TextRender());
		Player.m_Clan.Reset(TextRender());
		Player.m_Ping.Reset(TextRender());
	}
	m_TitleScore.Reset(TextRender());
	m_TitleScoreMillis.Reset(TextRender());
	m_HeadlineScore.Reset(TextRender());
	m_HeadlineName.Reset(TextRender());
	m_HeadlineClan.Reset(TextRender());
	m_HeadlinePing.Reset(TextRender());
}

void CScoreboard::OnShutdown()
{
	ResetTexts();
}

void CScoreboard::OnWindowResize()
{
	ResetTexts();
}

void CScoreboard::OnRelease()
{
	m_Active = false;

	if(m_MouseUnlocked)
	{
		LockMouse();
	}
}

bool CScoreboard::OnCursorMove(float x, float y, IInput::ECursorType CursorType)
{
	if(!IsActive() || !m_MouseUnlocked)
		return false;

	Ui()->ConvertMouseMove(&x, &y, CursorType);
	Ui()->OnCursorMove(x, y);

	return true;
}

bool CScoreboard::OnInput(const IInput::CEvent &Event)
{
	if(m_MouseUnlocked && Event.m_Key == KEY_ESCAPE && (Event.m_Flags & IInput::FLAG_PRESS))
	{
		LockMouse();
		return true;
	}

	// 音乐快捷键：计分板打开时（不管光标有没有解锁）都能用，
	// 这样按 Tab 就能直接切歌/调音量，不必先去解锁光标。
	if(IsActive() && g_Config.m_TcScoreboardMedia && (Event.m_Flags & IInput::FLAG_PRESS))
	{
		CIslandMusic &Music = GameClient()->m_IslandMusic;
		switch(Event.m_Key)
		{
		case KEY_AUDIOPLAY:
			Music.TogglePlayPause();
			return true;
		case KEY_AUDIONEXT:
			Music.NextTrack();
			return true;
		case KEY_AUDIOPREV:
			Music.PrevTrack();
			return true;
		default:
			break;
		}
	}

	return IsActive() && m_MouseUnlocked;
}

void CScoreboard::RenderTitle(CUIRect TitleLabel, int Team, const char *pTitle, float TitleFontSize)
{
	const bool IsMapTitle = !GameClient()->IsTeamPlay();
	if(IsMapTitle && m_MouseUnlocked && GameClient()->m_aMapDescription[0] != '\0')
	{
		const int ButtonResult = Ui()->DoButtonLogic(&m_MapTitleButtonId, 0, &TitleLabel, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);
		if(ButtonResult != 0)
		{
			m_MapTitlePopupContext.m_pScoreboard = this;

			m_MapTitlePopupContext.m_FontSize = 12.0f;
			const float MaxWidth = 300.0f;
			const float Margin = 5.0f;
			const char *pDescription = GameClient()->m_aMapDescription;
			const float TextWidth = std::min(std::ceil(TextRender()->TextWidth(m_MapTitlePopupContext.m_FontSize, pDescription) + 0.5f), MaxWidth);
			float TextHeight = 0.0f;
			STextSizeProperties TextSizeProps{};
			TextSizeProps.m_pHeight = &TextHeight;
			TextRender()->TextWidth(m_MapTitlePopupContext.m_FontSize, pDescription, -1, TextWidth, 0, TextSizeProps);

			Ui()->DoPopupMenu(&m_MapTitlePopupContext, Ui()->MouseX(), Ui()->MouseY(), TextWidth + Margin * 2, TextHeight + Margin * 2, &m_MapTitlePopupContext, CMapTitlePopupContext::Render);
		}
		if(Ui()->HotItem() == &m_MapTitleButtonId)
		{
			const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
			TitleLabel.Draw(IngameGlass ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f) : ColorRGBA(0.7f, 0.7f, 0.7f, 0.3f), IGraphics::CORNER_ALL, IngameGlass ? TClientLiquidGlass::Px(8.0f) : 5.0f);
		}
	}

	SLabelProperties Props;
	Props.m_MaxWidth = TitleLabel.w;
	Props.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&TitleLabel, pTitle, TitleFontSize, Team == TEAM_RED ? TEXTALIGN_ML : TEXTALIGN_MR, Props);
}

void CScoreboard::RenderTitleScore(CUIRect ScoreLabel, int Team, float TitleFontSize)
{
	// map best
	char aScore[128] = "";
	const CNetObj_GameInfo *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	const bool TimeScore = GameClient()->m_GameInfo.m_TimeScore;
	const bool Race7 = Client()->IsSixup() && pGameInfoObj && pGameInfoObj->m_GameFlags & protocol7::GAMEFLAG_RACE;
	if(GameClient()->m_ReceivedDDNetPlayerFinishTimes || TimeScore || Race7)
	{
		if(GameClient()->m_MapBestTimeSeconds != FinishTime::UNSET)
		{
			Ui()->RenderTime(ScoreLabel,
				TitleFontSize,
				GameClient()->m_MapBestTimeSeconds,
				GameClient()->m_MapBestTimeSeconds == FinishTime::NOT_FINISHED_MILLIS,
				GameClient()->m_MapBestTimeMillis,
				GameClient()->m_ReceivedDDNetPlayerFinishTimesMillis,
				m_TitleScore, m_TitleScoreMillis, TextRender()->DefaultTextColor());
			return;
		}
	}
	else if(GameClient()->IsTeamPlay()) // normal score
	{
		const CNetObj_GameData *pGameDataObj = GameClient()->m_Snap.m_pGameDataObj;
		if(pGameDataObj)
		{
			str_format(aScore, sizeof(aScore), "%d", Team == TEAM_RED ? pGameDataObj->m_TeamscoreRed : pGameDataObj->m_TeamscoreBlue);
		}
	}
	else
	{
		if(GameClient()->m_Snap.m_SpecInfo.m_Active &&
			GameClient()->m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW &&
			GameClient()->m_Snap.m_apPlayerInfos[GameClient()->m_Snap.m_SpecInfo.m_SpectatorId])
		{
			str_format(aScore, sizeof(aScore), "%d", GameClient()->m_Snap.m_apPlayerInfos[GameClient()->m_Snap.m_SpecInfo.m_SpectatorId]->m_Score);
		}
		else if(GameClient()->m_Snap.m_pLocalInfo)
		{
			str_format(aScore, sizeof(aScore), "%d", GameClient()->m_Snap.m_pLocalInfo->m_Score);
		}
	}

	const float ScoreTextWidth = aScore[0] != '\0' ? TextRender()->TextWidth(TitleFontSize, aScore, -1, -1.0f, 0) : 0.0f;
	if(ScoreTextWidth != 0.0f)
	{
		Ui()->DoLabel(&ScoreLabel, aScore, TitleFontSize, Team == TEAM_RED ? TEXTALIGN_MR : TEXTALIGN_ML);
	}
}

void CScoreboard::RenderTitleBar(CUIRect TitleBar, int Team, const char *pTitle)
{
	dbg_assert(Team == TEAM_RED || Team == TEAM_BLUE, "Team invalid");

	const float TitleFontSize = 20.0f;
	const float ScoreTextWidth = TextRender()->TextWidth(TitleFontSize, "00:00:00");
	const float TitleTextWidth = TextRender()->TextWidth(TitleFontSize, pTitle);

	TitleBar.VMargin(MARGIN, &TitleBar);
	CUIRect TitleLabel, ScoreLabel;
	if(Team == TEAM_RED)
	{
		TitleBar.VSplitRight(ScoreTextWidth, &TitleLabel, &ScoreLabel);
		TitleLabel.VSplitRight(5.0f, &TitleLabel, nullptr);
		TitleLabel.VSplitLeft(std::min(TitleTextWidth + 2.0f, TitleLabel.w), &TitleLabel, nullptr);
	}
	else
	{
		TitleBar.VSplitLeft(ScoreTextWidth, &ScoreLabel, &TitleLabel);
		TitleLabel.VSplitLeft(5.0f, nullptr, &TitleLabel);
		TitleLabel.VSplitRight(std::min(TitleTextWidth + 2.0f, TitleLabel.w), nullptr, &TitleLabel);
	}

	RenderTitle(TitleLabel, Team, pTitle, TitleFontSize);
	RenderTitleScore(ScoreLabel, Team, TitleFontSize);
}

void CScoreboard::RenderGoals(CUIRect Goals)
{
	if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		TClientLiquidGlass::DrawIngameSurface(Graphics(), Goals, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, Goals.h * 0.5f);
		Goals.VMargin(10.0f, &Goals);
	}
	else
	{
		Goals.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 7.5f);
		Goals.VMargin(5.0f, &Goals);
	}

	const float FontSize = 10.0f;
	const CNetObj_GameInfo *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	char aBuf[64];

	if(pGameInfoObj->m_ScoreLimit)
	{
		str_format(aBuf, sizeof(aBuf), "%s: %d", Localize("Score limit"), pGameInfoObj->m_ScoreLimit);
		Ui()->DoLabel(&Goals, aBuf, FontSize, TEXTALIGN_ML);
	}

	if(pGameInfoObj->m_TimeLimit)
	{
		str_format(aBuf, sizeof(aBuf), Localize("Time limit: %d min"), pGameInfoObj->m_TimeLimit);
		Ui()->DoLabel(&Goals, aBuf, FontSize, TEXTALIGN_MC);
	}

	if(pGameInfoObj->m_RoundNum && pGameInfoObj->m_RoundCurrent)
	{
		str_format(aBuf, sizeof(aBuf), Localize("Round %d/%d"), pGameInfoObj->m_RoundCurrent, pGameInfoObj->m_RoundNum);
		Ui()->DoLabel(&Goals, aBuf, FontSize, TEXTALIGN_MR);
	}
}

void CScoreboard::RenderSpectators(CUIRect Spectators)
{
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const ColorRGBA PrevOutlineColor = TextRender()->GetTextOutlineColor();
	const ColorRGBA SpecBaseTextColor = IngameGlass ? ColorRGBA(0.95f, 0.96f, 0.99f, 0.92f) : TextRender()->DefaultTextColor();
	if(IngameGlass)
	{
		TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.0f);
		TextRender()->TextColor(SpecBaseTextColor);
		TClientLiquidGlass::DrawIngameSurface(Graphics(), Spectators, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(18.0f));
	}
	else
		Spectators.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 7.5f);
	const float SpectatorCut = IngameGlass ? 8.0f : 5.0f;
	Spectators.Margin(SpectatorCut, &Spectators);

	CTextCursor Cursor;
	Cursor.SetPosition(Spectators.TopLeft());
	Cursor.m_FontSize = 11.0f;
	Cursor.m_LineWidth = Spectators.w;
	Cursor.m_MaxLines = round_truncate(Spectators.h / Cursor.m_FontSize);

	int RemainingSpectators = 0;
	for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apInfoByName)
	{
		if(!pInfo || pInfo->m_Team != TEAM_SPECTATORS)
			continue;
		if(IngameGlass && pInfo->m_ClientId >= 0 && pInfo->m_ClientId < MAX_CLIENTS && GameClient()->m_aClients[pInfo->m_ClientId].m_Friend)
			continue;
		++RemainingSpectators;
	}

	TextRender()->TextEx(&Cursor, Localize("Spectators"));

	if(RemainingSpectators > 0)
	{
		TextRender()->TextEx(&Cursor, ": ");
	}

	bool CommaNeeded = false;
	for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apInfoByName)
	{
		if(!pInfo || pInfo->m_Team != TEAM_SPECTATORS)
			continue;
		if(IngameGlass && pInfo->m_ClientId >= 0 && pInfo->m_ClientId < MAX_CLIENTS && GameClient()->m_aClients[pInfo->m_ClientId].m_Friend)
			continue;

		if(CommaNeeded)
		{
			TextRender()->TextEx(&Cursor, ", ");
		}

		if(Cursor.m_LineCount == Cursor.m_MaxLines && RemainingSpectators >= 2)
		{
			// This is less expensive than checking with a separate invisible
			// text cursor though we waste some space at the end of the line.
			char aRemaining[64];
			str_format(aRemaining, sizeof(aRemaining), Localize("%d others…", "Spectators"), RemainingSpectators);
			TextRender()->TextEx(&Cursor, aRemaining);
			break;
		}

		CUIRect SpectatorRect, SpectatorRectLineBreak;
		float Margin = 1.0f;
		SpectatorRect.x = Cursor.m_X - Margin;
		SpectatorRect.y = Cursor.m_Y;

		if(g_Config.m_ClShowIds)
		{
			char aClientId[16];
			GameClient()->FormatClientId(pInfo->m_ClientId, aClientId, EClientIdFormat::NO_INDENT);
			TextRender()->TextEx(&Cursor, aClientId);
		}

		const CGameClient::CClientData &ClientData = GameClient()->m_aClients[pInfo->m_ClientId];
		{
			char aClanBuf[MAX_CLAN_LENGTH];
			GameClient()->StreamerClan(pInfo->m_ClientId, aClanBuf, sizeof(aClanBuf));
			const char *pClanName = aClanBuf;
			if(pClanName[0] != '\0')
			{
				if(GameClient()->m_aLocalIds[g_Config.m_ClDummy] >= 0 && str_comp(pClanName, GameClient()->m_aClients[GameClient()->m_aLocalIds[g_Config.m_ClDummy]].m_aClan) == 0)
				{
					TextRender()->TextColor(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClSameClanColor)));
				}
				else
				{
					TextRender()->TextColor(IngameGlass ? ColorRGBA(0.84f, 0.87f, 0.93f, 0.72f) : ColorRGBA(0.7f, 0.7f, 0.7f));
				}

				TextRender()->TextEx(&Cursor, pClanName);
				TextRender()->TextEx(&Cursor, " ");

				TextRender()->TextColor(SpecBaseTextColor);
			}
		}

		if(GameClient()->m_aClients[pInfo->m_ClientId].m_AuthLevel)
		{
			TextRender()->TextColor(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClAuthedPlayerColor)));
		}

		char aNameBuf[MAX_NAME_LENGTH];
		GameClient()->StreamerName(pInfo->m_ClientId, aNameBuf, sizeof(aNameBuf));
		TextRender()->TextEx(&Cursor, aNameBuf);
		TextRender()->TextColor(SpecBaseTextColor);

		CommaNeeded = true;
		--RemainingSpectators;

		bool LineBreakDetected = false;
		SpectatorRect.h = Cursor.m_FontSize;

		// detect line breaks
		if(Cursor.m_Y != SpectatorRect.y)
		{
			LineBreakDetected = true;
			SpectatorRectLineBreak.x = Spectators.x - SpectatorCut;
			SpectatorRectLineBreak.y = Cursor.m_Y;
			SpectatorRectLineBreak.h = Cursor.m_FontSize;
			SpectatorRectLineBreak.w = Cursor.m_X - Spectators.x + SpectatorCut + 2 * Margin;

			SpectatorRect.w = Spectators.x + Spectators.w + SpectatorCut - SpectatorRect.x;
		}
		else
		{
			SpectatorRect.w = Cursor.m_X - SpectatorRect.x + 2 * Margin;
		}

		if(m_MouseUnlocked)
		{
			int ButtonResult = Ui()->DoButtonLogic(&m_aPlayers[pInfo->m_ClientId].m_PlayerButtonId, 0, &SpectatorRect, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);

			if(LineBreakDetected && ButtonResult == 0)
			{
				ButtonResult = Ui()->DoButtonLogic(&m_aPlayers[pInfo->m_ClientId].m_SpectatorSecondLineButtonId, 0, &SpectatorRectLineBreak, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);
			}
			if(ButtonResult != 0)
			{
				m_ScoreboardPopupContext.m_pScoreboard = this;
				m_ScoreboardPopupContext.m_ClientId = pInfo->m_ClientId;
				m_ScoreboardPopupContext.m_IsLocal = GameClient()->m_aLocalIds[0] == pInfo->m_ClientId ||
								     (Client()->DummyConnected() && GameClient()->m_aLocalIds[1] == pInfo->m_ClientId);
				m_ScoreboardPopupContext.m_IsSpectating = true;

					Ui()->DoPopupMenu(&m_ScoreboardPopupContext, Ui()->MouseX(), Ui()->MouseY(), 110.0f,
						m_ScoreboardPopupContext.m_IsLocal ? 30.0f : 116.5f, &m_ScoreboardPopupContext, CScoreboardPopupContext::Render);
			}

			if(Ui()->HotItem() == &m_aPlayers[pInfo->m_ClientId].m_PlayerButtonId ||
				Ui()->HotItem() == &m_aPlayers[pInfo->m_ClientId].m_SpectatorSecondLineButtonId ||
				(Ui()->IsPopupOpen(&m_ScoreboardPopupContext) && m_ScoreboardPopupContext.m_ClientId == pInfo->m_ClientId))
			{
				if(!LineBreakDetected)
				{
					SpectatorRect.Draw(TextRender()->DefaultTextSelectionColor(), IGraphics::CORNER_ALL, 2.5f);
				}
				else
				{
					SpectatorRect.Draw(TextRender()->DefaultTextSelectionColor(), IGraphics::CORNER_L, 2.5f);
					SpectatorRectLineBreak.Draw(TextRender()->DefaultTextSelectionColor(), IGraphics::CORNER_R, 2.5f);
				}
			}
		}
	}
	if(IngameGlass)
	{
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->TextOutlineColor(PrevOutlineColor);
	}
}

void CScoreboard::RenderScoreboard(CUIRect Scoreboard, int Team, int CountStart, int CountEnd, CScoreboardRenderState &State, int NumPlayersForSize, CScrollRegion *pScrollRegion, bool RenderHeadlineOnly, bool ExternalScroll)
{
	dbg_assert(Team == TEAM_RED || Team == TEAM_BLUE, "Team invalid");

	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const bool UseScroll = IngameGlass && pScrollRegion != nullptr;
	const CNetObj_GameInfo *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	const CNetObj_GameData *pGameDataObj = GameClient()->m_Snap.m_pGameDataObj;
	const bool TimeScore = GameClient()->m_GameInfo.m_TimeScore;
	const bool MillisecondScore = GameClient()->m_ReceivedDDNetPlayerFinishTimes;
	const bool TrueMilliseconds = GameClient()->m_ReceivedDDNetPlayerFinishTimesMillis;
	const int NumPlayers = NumPlayersForSize >= 0 ? NumPlayersForSize : (CountEnd - CountStart);
	const bool LowScoreboardWidth = Scoreboard.w < 350.0f;

	bool Race7 = Client()->IsSixup() && pGameInfoObj && pGameInfoObj->m_GameFlags & protocol7::GAMEFLAG_RACE;

	const bool UseTime = Race7 || TimeScore || MillisecondScore;

	// calculate measurements
	float LineHeight;
	float TeeSizeMod;
	float Spacing;
	float RoundRadius;
	float FontSize;
	if(NumPlayers <= 8)
	{
		LineHeight = 30.0f;
		TeeSizeMod = 0.5f;
		Spacing = IngameGlass ? 6.0f : 8.0f;
		RoundRadius = IngameGlass ? 6.0f : 5.0f;
		FontSize = 12.0f;
	}
	else if(NumPlayers <= 12)
	{
		LineHeight = 25.0f;
		TeeSizeMod = 0.45f;
		Spacing = 2.5f;
		RoundRadius = IngameGlass ? 6.0f : 5.0f;
		FontSize = 12.0f;
	}
	else if(NumPlayers <= 16)
	{
		LineHeight = 20.0f;
		TeeSizeMod = 0.4f;
		Spacing = IngameGlass ? 1.0f : 0.0f;
		RoundRadius = IngameGlass ? 5.0f : 2.5f;
		FontSize = IngameGlass ? 11.5f : 12.0f;
	}
	else if(UseScroll)
	{
		// 人多场景（如 40 人满房）保持可读行高并走独立滚动，不再压缩成极小字号。
		LineHeight = 19.5f;
		TeeSizeMod = 0.36f;
		Spacing = 1.5f;
		RoundRadius = 5.0f;
		FontSize = 10.5f;
	}
	else if(NumPlayers <= 24)
	{
		LineHeight = 13.5f;
		TeeSizeMod = 0.3f;
		Spacing = 0.0f;
		RoundRadius = 2.5f;
		FontSize = 10.0f;
	}
	else if(NumPlayers <= 32)
	{
		LineHeight = 10.0f;
		TeeSizeMod = 0.2f;
		Spacing = 0.0f;
		RoundRadius = 2.5f;
		FontSize = 8.0f;
	}
	else if(LowScoreboardWidth && NumPlayers <= 48)
	{
		LineHeight = 7.5f;
		TeeSizeMod = 0.125f;
		Spacing = 0.0f;
		RoundRadius = 1.0f;
		FontSize = 7.0f;
	}
	else
	{
		LineHeight = 5.0f;
		TeeSizeMod = 0.1f;
		Spacing = 0.0f;
		RoundRadius = 1.0f;
		FontSize = 5.0f;
	}

	const float HeadlineFontsize = 11.0f;
	CUIRect Headline = Scoreboard;
	if(!ExternalScroll)
	{
		Scoreboard.HSplitTop(HeadlineFontsize * 2.0f, &Headline, &Scoreboard);
	}

	CUIRect LayoutRect = ExternalScroll ? Scoreboard : Headline;
	if(UseScroll && !ExternalScroll && !RenderHeadlineOnly && pScrollRegion->ScrollbarShown())
	{
		LayoutRect.VSplitRight(10.0f, &LayoutRect, nullptr);
	}

	// Reserve the enlarged badge before the full score/time column; dense rows cap its size.
	const float BadgeSize = std::min(FontSize * 1.75f, LineHeight);
	const float TeamColReserve = (g_Config.m_MeClientBadge && NumPlayers > 8) ? (FontSize / 1.5f) * 2.3f : 0.0f;
	const float ScoreMargin = g_Config.m_MeClientBadge ? std::max(MARGIN, TeamColReserve + BadgeSize + 4.0f) : MARGIN;
	const float ScoreOffset = LayoutRect.x + ScoreMargin;
	const float ScoreLength = TextRender()->TextWidth(FontSize, UseTime ? "00:00:00" : "99999");
	const float TeeOffset = ScoreOffset + ScoreLength + MARGIN;
	const float TeeLength = 60.0f * TeeSizeMod;
	const float NameOffset = TeeOffset + TeeLength;
	// Liquid Glass 计分板不显示地区国旗列，把横向空间留给名字与战队。
	const float CountryLength = IngameGlass ? 0.0f : (LineHeight - Spacing - TeeSizeMod * 5.0f) * 2.0f;
	const float PingLength = 27.5f;
	const float PingOffset = LayoutRect.x + LayoutRect.w - PingLength - MARGIN;
	const float CountryOffset = IngameGlass ? (PingOffset - 4.0f) : (PingOffset - CountryLength);

	float NameLength = (LowScoreboardWidth ? 90.0f : 150.0f) - TeeLength;
	const float MinMiddleGap = 5.0f; // 2.5 before and after clan
	const float AvailableMiddle = CountryOffset - NameOffset;
	if(NameLength + MinMiddleGap > AvailableMiddle)
	{
		const float Shrinkable = AvailableMiddle - MinMiddleGap;
		NameLength = std::max(0.0f, Shrinkable * 0.7f);
	}

	const float ClanOffset = NameOffset + NameLength + 2.5f;
	const float ClanLength = std::max(0.0f, CountryOffset - ClanOffset - 2.5f);

	// render headlines
	if(!ExternalScroll)
	{
		const float HeadlineY = Headline.y + Headline.h / 2.0f - HeadlineFontsize / 2.0f;
		const ColorRGBA HeadlineColor = IngameGlass ? ColorRGBA(0.84f, 0.86f, 0.90f, 0.78f) : TextRender()->DefaultTextColor();
		m_HeadlineScore.Update(TextRender(), UseTime ? Localize("Time") : Localize("Score"), HeadlineFontsize);
		m_HeadlineName.Update(TextRender(), Localize("Name"), HeadlineFontsize);
		m_HeadlineClan.Update(TextRender(), Localize("Clan"), HeadlineFontsize);
		m_HeadlinePing.Update(TextRender(), Localize("Ping"), HeadlineFontsize);
		m_HeadlineScore.Render(TextRender(), vec2(ScoreOffset + ScoreLength - m_HeadlineScore.Width(), HeadlineY), HeadlineColor);
		m_HeadlineName.Render(TextRender(), vec2(NameOffset, HeadlineY), HeadlineColor);
		m_HeadlineClan.Render(TextRender(), vec2(ClanOffset + (ClanLength - m_HeadlineClan.Width()) / 2.0f, HeadlineY), HeadlineColor);
		m_HeadlinePing.Render(TextRender(), vec2(PingOffset + PingLength - m_HeadlinePing.Width(), HeadlineY), HeadlineColor);
		if(IngameGlass && !RenderHeadlineOnly)
		{
			TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Headline);
		}
	}

	if(RenderHeadlineOnly)
		return;

	if(UseScroll && !ExternalScroll)
	{
		CScrollRegionParams ScrollParams;
		ScrollParams.m_ScrollbarThickness = 8.0f;
		ScrollParams.m_ScrollbarMargin = 2.0f;
		ScrollParams.m_ScrollbarNoOuterMargin = true;
		ScrollParams.m_ScrollUnit = (LineHeight + Spacing) * 3.0f;
		pScrollRegion->Begin(&Scoreboard, &ScrollParams);
	}

	// render player entries
	int CountRendered = 0;
	int PrevDDTeam = -1;
	int &CurrentDDTeamSize = State.m_CurrentDDTeamSize;

	char aBuf[64];
	int MaxTeamSize = GameClient()->MaxTeamSize();

	const auto IsSeparatedFriend = [&](const CNetObj_PlayerInfo *pCandidate) {
		return IngameGlass && pCandidate && pCandidate->m_ClientId >= 0 && pCandidate->m_ClientId < MAX_CLIENTS && GameClient()->m_aClients[pCandidate->m_ClientId].m_Friend;
	};

	for(int RenderDead = 0; RenderDead < 2; RenderDead++)
	{
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			// make sure that we render the correct team
			const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apInfoByDDTeamScore[i];
			if(!pInfo || pInfo->m_Team != Team || IsSeparatedFriend(pInfo))
				continue;
			bool IsDead = Client()->m_TranslationContext.m_aClients[pInfo->m_ClientId].m_PlayerFlags7 & protocol7::PLAYERFLAG_DEAD;
			if(!RenderDead && IsDead)
				continue;
			if(RenderDead && !IsDead)
				continue;
			if(CountRendered++ < CountStart)
				continue;

			int DDTeam = GameClient()->m_Teams.Team(pInfo->m_ClientId);
			int NextDDTeam = 0;

			ColorRGBA TextColor = TextRender()->DefaultTextColor();
			TextColor.a = RenderDead ? 0.5f : 1.0f;
			TextRender()->TextColor(TextColor);

			for(int j = i + 1; j < MAX_CLIENTS; j++)
			{
				const CNetObj_PlayerInfo *pInfoNext = GameClient()->m_Snap.m_apInfoByDDTeamScore[j];
				if(!pInfoNext || pInfoNext->m_Team != Team || IsSeparatedFriend(pInfoNext))
					continue;

				NextDDTeam = GameClient()->m_Teams.Team(pInfoNext->m_ClientId);
				break;
			}

			if(PrevDDTeam == -1)
			{
				for(int j = i - 1; j >= 0; j--)
				{
					const CNetObj_PlayerInfo *pInfoPrev = GameClient()->m_Snap.m_apInfoByDDTeamScore[j];
					if(!pInfoPrev || pInfoPrev->m_Team != Team || IsSeparatedFriend(pInfoPrev))
						continue;

					PrevDDTeam = GameClient()->m_Teams.Team(pInfoPrev->m_ClientId);
					break;
				}
			}

			CUIRect RowAndSpacing, Row;
			Scoreboard.HSplitTop(LineHeight + Spacing, &RowAndSpacing, &Scoreboard);
			RowAndSpacing.HSplitTop(LineHeight, &Row, nullptr);
			const bool RowVisible = !UseScroll || pScrollRegion->AddRect(RowAndSpacing);

			// team background
			if(DDTeam != TEAM_FLOCK)
			{
				const ColorRGBA Color = GameClient()->GetDDTeamColor(DDTeam).WithAlpha(IngameGlass ? 0.30f : 0.5f);
				int TeamRectCorners = 0;
				if(PrevDDTeam != DDTeam)
				{
					TeamRectCorners |= IGraphics::CORNER_T;
					State.m_TeamStartX = Row.x;
					State.m_TeamStartY = Row.y;
				}
				if(NextDDTeam != DDTeam)
					TeamRectCorners |= IGraphics::CORNER_B;
				if(RowVisible)
					RowAndSpacing.Draw(Color, TeamRectCorners, RoundRadius);

				CurrentDDTeamSize++;

				if(NextDDTeam != DDTeam)
				{
					const float TeamFontSize = FontSize / 1.5f;
					const ColorRGBA PrevOut = TextRender()->GetTextOutlineColor();
					if(IngameGlass)
					{
						TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.0f);
						TextRender()->TextColor(0.95f, 0.96f, 0.99f, 0.92f);
					}

					if(NumPlayers > 8)
					{
						if(DDTeam == GameClient()->m_Teams.TeamSuper())
							str_copy(aBuf, Localize("Super"));
						else if(CurrentDDTeamSize <= 1)
							str_format(aBuf, sizeof(aBuf), "%d", DDTeam);
						else
							str_format(aBuf, sizeof(aBuf), Localize("%d\n(%d/%d)", "Team and size"), DDTeam, CurrentDDTeamSize, MaxTeamSize);
						TextRender()->Text(State.m_TeamStartX, std::max(State.m_TeamStartY + Row.h / 2.0f - TeamFontSize, State.m_TeamStartY + 1.5f /* padding top */), TeamFontSize, aBuf);
					}
					else
					{
						if(DDTeam == GameClient()->m_Teams.TeamSuper())
							str_copy(aBuf, Localize("Super"));
						else if(CurrentDDTeamSize > 1)
							str_format(aBuf, sizeof(aBuf), Localize("Team %d (%d/%d)"), DDTeam, CurrentDDTeamSize, MaxTeamSize);
						else
							str_format(aBuf, sizeof(aBuf), Localize("Team %d"), DDTeam);
						TextRender()->Text(Row.x + Row.w / 2.0f - TextRender()->TextWidth(TeamFontSize, aBuf) / 2.0f + 5.0f, Row.y + Row.h, TeamFontSize, aBuf);
					}

					if(IngameGlass)
						TextRender()->TextOutlineColor(PrevOut);
					CurrentDDTeamSize = 0;
				}
			}
			PrevDDTeam = DDTeam;

			if(!RowVisible)
			{
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(CountRendered == CountEnd)
					break;
				continue;
			}

			// background so it's easy to find the local player or the followed one in spectator mode
			if((!GameClient()->m_Snap.m_SpecInfo.m_Active && pInfo->m_Local) ||
				(GameClient()->m_Snap.m_SpecInfo.m_SpectatorId == SPEC_FREEVIEW && pInfo->m_Local) ||
				(GameClient()->m_Snap.m_SpecInfo.m_Active && pInfo->m_ClientId == GameClient()->m_Snap.m_SpecInfo.m_SpectatorId))
			{
				if(IngameGlass)
				{
					const ColorRGBA AccentCol = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, Row.x, Row.y);
					TClientLiquidGlass::DrawOutlinedPill(Graphics(), Row, AccentCol.WithAlpha(0.20f), AccentCol.WithAlpha(0.48f), IGraphics::CORNER_ALL, RoundRadius, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				}
				else
				{
					Row.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_ALL, RoundRadius);
				}
			}

			const CGameClient::CClientData &ClientData = GameClient()->m_aClients[pInfo->m_ClientId];
			CPlayerElement &Player = m_aPlayers[pInfo->m_ClientId];

			if(m_MouseUnlocked)
			{
				const int ButtonResult = Ui()->DoButtonLogic(&Player.m_PlayerButtonId, 0, &Row, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);
				if(ButtonResult != 0)
				{
					m_ScoreboardPopupContext.m_pScoreboard = this;
					m_ScoreboardPopupContext.m_ClientId = pInfo->m_ClientId;
					m_ScoreboardPopupContext.m_IsLocal = GameClient()->m_aLocalIds[0] == pInfo->m_ClientId ||
									     (Client()->DummyConnected() && GameClient()->m_aLocalIds[1] == pInfo->m_ClientId);
					m_ScoreboardPopupContext.m_IsSpectating = false;

					Ui()->DoPopupMenu(&m_ScoreboardPopupContext, Ui()->MouseX(), Ui()->MouseY(), 110.0f,
						m_ScoreboardPopupContext.m_IsLocal ? (m_ScoreboardPopupContext.m_IsSpectating ? 30.0f : 58.5f) : 116.5f, &m_ScoreboardPopupContext, CScoreboardPopupContext::Render);
				}

				if(Ui()->HotItem() == &Player.m_PlayerButtonId ||
					(Ui()->IsPopupOpen(&m_ScoreboardPopupContext) && m_ScoreboardPopupContext.m_ClientId == pInfo->m_ClientId))
				{
					Row.Draw(IngameGlass ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f) : ColorRGBA(0.7f, 0.7f, 0.7f, 0.7f), IGraphics::CORNER_ALL, RoundRadius);
				}
			}

			// score
			CUIRect ScorePosition;
			ScorePosition.x = ScoreOffset;
			ScorePosition.w = ScoreLength;
			ScorePosition.y = Row.y;
			ScorePosition.h = Row.h;

			if(Race7)
			{
				Ui()->RenderTime(ScorePosition, FontSize, pInfo->m_Score / 1000, pInfo->m_Score == protocol7::FinishTime::NOT_FINISHED, pInfo->m_Score % 1000, true,
					Player.m_Score, Player.m_ScoreMillis, TextColor);
			}
			else if(MillisecondScore)
			{
				Ui()->RenderTime(ScorePosition, FontSize, ClientData.m_FinishTimeSeconds, ClientData.m_FinishTimeSeconds == FinishTime::NOT_FINISHED_MILLIS, ClientData.m_FinishTimeMillis, TrueMilliseconds,
					Player.m_Score, Player.m_ScoreMillis, TextColor);
			}
			else if(TimeScore)
			{
				Ui()->RenderTime(ScorePosition, FontSize, pInfo->m_Score, pInfo->m_Score == FinishTime::NOT_FINISHED_TIMESCORE, -1, false,
					Player.m_Score, Player.m_ScoreMillis, TextColor);
			}
			else
			{
				str_format(aBuf, sizeof(aBuf), "%d", std::clamp(pInfo->m_Score, -999, 99999));
				Player.m_Score.Update(TextRender(), aBuf, FontSize);
				Player.m_Score.Render(TextRender(), vec2(ScoreOffset + ScoreLength - Player.m_Score.Width(), ScorePosition.y + (Row.h - FontSize) / 2.0f), TextColor);
			}

			// TClient: keep the badge inside its reserved margin and the current row.
			if(g_Config.m_MeClientBadge && pInfo->m_ClientId >= 0 && GameClient()->m_ClientBadge.IsTClientUser(pInfo->m_ClientId))
			{
				const float BadgeX = LayoutRect.x + TeamColReserve + (ScoreMargin - TeamColReserve - BadgeSize) / 2.0f;
				GameClient()->m_ClientBadge.RenderBadge(vec2(BadgeX, Row.y + (Row.h - BadgeSize) / 2.0f), BadgeSize, TextColor.a);
			}

			// CTF flag
			if(pGameInfoObj && (pGameInfoObj->m_GameFlags & GAMEFLAG_FLAGS) &&
				pGameDataObj && (pGameDataObj->m_FlagCarrierRed == pInfo->m_ClientId || pGameDataObj->m_FlagCarrierBlue == pInfo->m_ClientId))
			{
				Graphics()->TextureSet(pGameDataObj->m_FlagCarrierBlue == pInfo->m_ClientId ? GameClient()->m_GameSkin.m_SpriteFlagBlue : GameClient()->m_GameSkin.m_SpriteFlagRed);
				Graphics()->QuadsBegin();
				Graphics()->QuadsSetSubset(1.0f, 0.0f, 0.0f, 1.0f);
				IGraphics::CQuadItem QuadItem(TeeOffset, Row.y - 2.5f - Spacing / 2.0f, Row.h / 2.0f, Row.h);
				Graphics()->QuadsDrawTL(&QuadItem, 1);
				Graphics()->QuadsEnd();
			}

			// skin
			if(RenderDead)
			{
				Graphics()->TextureSet(m_DeadTeeTexture);
				Graphics()->QuadsBegin();
				if(GameClient()->IsTeamPlay())
				{
					Graphics()->SetColor(GameClient()->m_Skins7.GetTeamColor(true, 0, GameClient()->m_aClients[pInfo->m_ClientId].m_Team, protocol7::SKINPART_BODY));
				}
				CTeeRenderInfo TeeInfo = GameClient()->m_aClients[pInfo->m_ClientId].m_RenderInfo;
				TeeInfo.m_Size *= TeeSizeMod;
				IGraphics::CQuadItem QuadItem(TeeOffset, Row.y, TeeInfo.m_Size, TeeInfo.m_Size);
				Graphics()->QuadsDrawTL(&QuadItem, 1);
				Graphics()->QuadsEnd();
			}
			else
			{
				CTeeRenderInfo TeeInfo = ClientData.m_RenderInfo;
				TeeInfo.m_Size *= TeeSizeMod;
				vec2 OffsetToMid;
				CRenderTools::GetRenderTeeOffsetToRenderedTee(CAnimState::GetIdle(), &TeeInfo, OffsetToMid);
				const vec2 TeeRenderPos = vec2(TeeOffset + TeeLength / 2, Row.y + Row.h / 2.0f + OffsetToMid.y);
				RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);

				if(m_MouseUnlocked)
				{
					const CUIRect SkinRect = {TeeOffset, Row.y, TeeLength, Row.h};
					GameClient()->m_Tooltips.DoToolTip(&m_aPlayers[pInfo->m_ClientId].m_PlayerButtonId, &SkinRect, ClientData.m_aSkinName);
				}
			}

			const float TextY = Row.y + (Row.h - FontSize) / 2.0f;

			// name
			{
				char aNameBuf[MAX_NAME_LENGTH];
				GameClient()->StreamerName(pInfo->m_ClientId, aNameBuf, sizeof(aNameBuf));
				if(g_Config.m_ClShowIds)
				{
					char aClientId[16];
					GameClient()->FormatClientId(pInfo->m_ClientId, aClientId, EClientIdFormat::INDENT_AUTO);
					str_copy(aBuf, aClientId);
					str_append(aBuf, aNameBuf);
				}
				else
				{
					str_copy(aBuf, aNameBuf);
				}
				ColorRGBA NameColor = TextColor;
				if(ClientData.m_AuthLevel)
				{
					NameColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClAuthedPlayerColor));
				}
				// TClient
				const bool HasWarNameColor = pInfo->m_ClientId >= 0 && g_Config.m_TcWarList && g_Config.m_TcWarListScoreboard && GameClient()->m_WarList.GetAnyWar(pInfo->m_ClientId);
				if(HasWarNameColor)
				{
					NameColor = GameClient()->m_WarList.GetNameplateColor(pInfo->m_ClientId);
				}

				float NameTextOffset = NameOffset;
				const bool Muted = pInfo->m_ClientId >= 0 && (GameClient()->m_aClients[pInfo->m_ClientId].m_Foe || GameClient()->m_aClients[pInfo->m_ClientId].m_ChatIgnore);
				if(Muted)
				{
					TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
					Player.m_MuteMark.Update(TextRender(), FontIcon::COMMENT_SLASH, FontSize);
					TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
					Player.m_MuteMark.Render(TextRender(), vec2(NameTextOffset, TextY), NameColor);
					NameTextOffset += Player.m_MuteMark.Width();
				}
				if(pInfo->m_Local && GameClient()->m_Voting.IsVoting() && GameClient()->m_Voting.TakenChoice() != 0)
				{
					Player.m_VoteMark.Update(TextRender(), "✓", FontSize);
					const float MarkSpacing = FontSize * 0.2f;
					if(NameTextOffset - NameOffset + Player.m_VoteMark.Width() + MarkSpacing <= NameLength)
					{
						Player.m_VoteMark.Render(TextRender(), vec2(NameTextOffset, TextY), ColorRGBA(0.1f, 1.0f, 0.1f, TextColor.a));
						NameTextOffset += Player.m_VoteMark.Width() + MarkSpacing;
					}
				}
				const float NameLineWidth = std::max(NameLength - (NameTextOffset - NameOffset), 0.0f);
				if(!HasWarNameColor && pInfo->m_ClientId >= 0 && g_Config.m_TcGradientName && CTClientGradient::AppliesTo(pInfo->m_ClientId, GameClient()))
				{
					// 计分板打开时冻结渐变相位：每帧相位桶变化会重建文本容器，
					// 在 144Hz 下表现为名字持续闪烁。关闭计分板后恢复动画。
					const float Phase = CTClientGradient::AnimatePhase(IsActive() ? 0.0 : Client()->GlobalTime());
					std::vector<STextColorSplit> vGradientSplits;
					if(ClientData.m_AuthLevel)
					{
						const ColorRGBA AuthColor = NameColor.WithAlpha(1.0f);
						const ColorRGBA DimColor(AuthColor.r * 0.4f, AuthColor.g * 0.4f, AuthColor.b * 0.4f, AuthColor.a);
						vGradientSplits = CTClientGradient::BuildAnimatedColorSplits(aBuf, DimColor, AuthColor, Phase);
					}
					else
					{
						vGradientSplits = CTClientGradient::BuildAnimatedTextSplits(aBuf, pInfo->m_ClientId, GameClient(), Phase);
					}
					Player.m_Name.UpdateColored(TextRender(), aBuf, FontSize, vGradientSplits, CTClientGradient::PhaseBucket(Phase), NameLineWidth, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
					Player.m_Name.Render(TextRender(), vec2(NameTextOffset, TextY), ColorRGBA(1.0f, 1.0f, 1.0f, NameColor.a));
				}
				else
				{
					Player.m_Name.Update(TextRender(), aBuf, FontSize, NameLineWidth, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
					Player.m_Name.Render(TextRender(), vec2(NameTextOffset, TextY), NameColor);
				}

				// ready / watching
				if(Client()->IsSixup() && Client()->m_TranslationContext.m_aClients[pInfo->m_ClientId].m_PlayerFlags7 & protocol7::PLAYERFLAG_READY)
				{
					Player.m_ReadyMark.Update(TextRender(), "✓", FontSize);
					Player.m_ReadyMark.Render(TextRender(), vec2(NameTextOffset + Player.m_Name.Width(), TextY), ColorRGBA(0.1f, 1.0f, 0.1f, TextColor.a));
				}
			}

			// clan
			{
				char aClanBuf[MAX_CLAN_LENGTH];
				GameClient()->StreamerClan(pInfo->m_ClientId, aClanBuf, sizeof(aClanBuf));
				char aLocalClanBuf[MAX_CLAN_LENGTH] = "";
				if(GameClient()->m_aLocalIds[g_Config.m_ClDummy] >= 0)
					GameClient()->StreamerClan(GameClient()->m_aLocalIds[g_Config.m_ClDummy], aLocalClanBuf, sizeof(aLocalClanBuf));
				ColorRGBA ClanColor = TextColor;
				const bool SameClanColor = aClanBuf[0] != '\0' && GameClient()->m_aLocalIds[g_Config.m_ClDummy] >= 0 && str_comp(aClanBuf, aLocalClanBuf) == 0;
				if(SameClanColor)
				{
					ClanColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClSameClanColor));
				}
				// TClient
				const bool HasWarClanColor = pInfo->m_ClientId >= 0 && g_Config.m_TcWarList && g_Config.m_TcWarListScoreboard && GameClient()->m_WarList.GetAnyWar(pInfo->m_ClientId);
				if(HasWarClanColor)
				{
					ClanColor = GameClient()->m_WarList.GetClanColor(pInfo->m_ClientId);
				}
				if(!HasWarClanColor && pInfo->m_ClientId >= 0 && g_Config.m_TcGradientClan && CTClientGradient::AppliesTo(pInfo->m_ClientId, GameClient()))
				{
					// 计分板打开时冻结渐变相位：每帧相位桶变化会重建文本容器，
					// 在 144Hz 下表现为名字持续闪烁。关闭计分板后恢复动画。
					const float Phase = CTClientGradient::AnimatePhase(IsActive() ? 0.0 : Client()->GlobalTime());
					std::vector<STextColorSplit> vGradientSplits;
					if(SameClanColor)
					{
						const ColorRGBA Highlight = ClanColor.WithAlpha(1.0f);
						const ColorRGBA DimColor(Highlight.r * 0.4f, Highlight.g * 0.4f, Highlight.b * 0.4f, Highlight.a);
						vGradientSplits = CTClientGradient::BuildAnimatedColorSplits(aClanBuf, DimColor, Highlight, Phase);
					}
					else
					{
						vGradientSplits = CTClientGradient::BuildAnimatedTextSplits(aClanBuf, pInfo->m_ClientId, GameClient(), Phase);
					}
					Player.m_Clan.UpdateColored(TextRender(), aClanBuf, FontSize, vGradientSplits, CTClientGradient::PhaseBucket(Phase), ClanLength, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
					Player.m_Clan.Render(TextRender(), vec2(ClanOffset + (ClanLength - std::min(Player.m_Clan.Width(), ClanLength)) / 2.0f, TextY), ColorRGBA(1.0f, 1.0f, 1.0f, ClanColor.a));
				}
				else
				{
					Player.m_Clan.Update(TextRender(), aClanBuf, FontSize, ClanLength, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
					Player.m_Clan.Render(TextRender(), vec2(ClanOffset + (ClanLength - std::min(Player.m_Clan.Width(), ClanLength)) / 2.0f, TextY), ClanColor);
				}
			}

			// country flag（Liquid Glass 下不显示地区列；经典模式主播下同样不画）
			if(!IngameGlass && !GameClient()->StreamerDefaultFlags())
				GameClient()->m_CountryFlags.Render(ClientData.m_Country, ColorRGBA(1.0f, 1.0f, 1.0f, 0.5f),
					CountryOffset, Row.y + (Spacing + TeeSizeMod * 5.0f) / 2.0f, CountryLength, Row.h - Spacing - TeeSizeMod * 5.0f);

			// ping
			ColorRGBA PingColor = TextRender()->DefaultTextColor();
			if(g_Config.m_ClEnablePingColor)
			{
				PingColor = color_cast<ColorRGBA>(ColorHSLA((300.0f - std::clamp(pInfo->m_Latency, 0, 300)) / 1000.0f, 1.0f, 0.5f));
			}
			str_format(aBuf, sizeof(aBuf), "%d", std::clamp(pInfo->m_Latency, 0, 999));
			Player.m_Ping.Update(TextRender(), aBuf, FontSize);
			Player.m_Ping.Render(TextRender(), vec2(PingOffset + PingLength - Player.m_Ping.Width(), TextY), PingColor);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			if(CountRendered == CountEnd)
				break;
		}
		if(CountRendered == CountEnd)
			break;
	}

	if(UseScroll && !ExternalScroll)
	{
		pScrollRegion->End();
	}
}

void CScoreboard::RenderRecordingNotification(float x)
{
	char aBuf[512] = "";

	const auto &&AppendRecorderInfo = [&](int Recorder, const char *pName) {
		if(GameClient()->DemoRecorder(Recorder)->IsRecording())
		{
			char aTime[32];
			str_time((int64_t)GameClient()->DemoRecorder(Recorder)->Length() * 100, ETimeFormat::HOURS, aTime, sizeof(aTime));
			str_append(aBuf, pName);
			str_append(aBuf, " ");
			str_append(aBuf, aTime);
			str_append(aBuf, "  ");
		}
	};

	AppendRecorderInfo(RECORDER_MANUAL, Localize("Manual"));
	AppendRecorderInfo(RECORDER_RACE, Localize("Race"));
	AppendRecorderInfo(RECORDER_AUTO, Localize("Auto"));
	AppendRecorderInfo(RECORDER_REPLAYS, Localize("Replay"));

	if(aBuf[0] == '\0')
		return;

	const float FontSize = 10.0f;
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);

	CUIRect Rect = {x, IngameGlass ? 4.0f : 0.0f, TextRender()->TextWidth(FontSize, aBuf) + 30.0f, IngameGlass ? 23.0f : 25.0f};
	if(IngameGlass)
		TClientLiquidGlass::DrawHudGlass(Graphics(), Rect, IGraphics::CORNER_ALL, Rect.h * 0.5f);
	else
		Rect.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.4f), IGraphics::CORNER_B, 7.5f);
	Rect.VSplitLeft(10.0f, nullptr, &Rect);
	Rect.VSplitRight(5.0f, &Rect, nullptr);

	CUIRect Circle;
	Rect.VSplitLeft(IngameGlass ? 8.5f : 10.0f, &Circle, &Rect);
	Circle.HMargin((Circle.h - Circle.w) / 2.0f, &Circle);
	Circle.Draw(IngameGlass ? ColorRGBA(1.0f, 0.27f, 0.23f, 1.0f) : ColorRGBA(1.0f, 0.0f, 0.0f, 1.0f), IGraphics::CORNER_ALL, Circle.h / 2.0f);

	Rect.VSplitLeft(5.0f, nullptr, &Rect);
	Ui()->DoLabel(&Rect, aBuf, FontSize, TEXTALIGN_ML);
}

void CScoreboard::RenderMediaPanel(CUIRect Panel)
{
	CIslandMusic &Music = GameClient()->m_IslandMusic;
	if(!Music.HasSession())
		return;

	const bool Playing = Music.IsPlaying();
	const float BtnSize = 20.0f;
	const float Gap = 3.0f;
	const float Pad = 7.0f;

	if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
		TClientLiquidGlass::DrawIngameSurface(Graphics(), Panel, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, Panel.w * 0.5f);
	else
		Panel.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.55f), IGraphics::CORNER_ALL, 6.0f);

	CUIRect Inner = Panel;
	Inner.Margin(Pad, &Inner);
	CUIRect Btn;

	// 三个按钮竖着一排，水平居中（上一首/播放/下一首；音量加减已按用户要求移除，
	// 用系统音量键即可）。
	// Enabled 一律传 true：DoButton_FontIcon 在 Enabled=false 时会画一条红色斜线，
	// 光标未解锁只是暂时不能点，不该画成禁用态。
		const int MediaBtnFlags = m_MouseUnlocked ? BUTTONFLAG_LEFT : BUTTONFLAG_NONE;
		for(int i = 0; i < 3; i++)
		{
			Inner.HSplitTop(BtnSize, &Btn, &Inner);
			Btn.VSplitLeft((Btn.w - BtnSize) * 0.5f, nullptr, &Btn);
			Btn.w = BtnSize;
			switch(i)
			{
			case 0:
				if(Ui()->DoButton_FontIcon(&m_MediaPrevButton, FontIcon::BACKWARD_STEP, 0, &Btn, MediaBtnFlags, IGraphics::CORNER_ALL, true) && m_MouseUnlocked)
					Music.PrevTrack();
				break;
			case 1:
				if(Ui()->DoButton_FontIcon(&m_MediaPlayButton, Playing ? FontIcon::PAUSE : FontIcon::PLAY, 1, &Btn, MediaBtnFlags, IGraphics::CORNER_ALL, true) && m_MouseUnlocked)
					Music.TogglePlayPause();
				break;
			case 2:
				if(Ui()->DoButton_FontIcon(&m_MediaNextButton, FontIcon::FORWARD_STEP, 0, &Btn, MediaBtnFlags, IGraphics::CORNER_ALL, true) && m_MouseUnlocked)
					Music.NextTrack();
				break;
			}
			if(i < 2)
				Inner.HSplitTop(Gap, nullptr, &Inner);
		}
		if(!m_MouseUnlocked && (Ui()->NextHotItem() == &m_MediaPrevButton || Ui()->NextHotItem() == &m_MediaPlayButton || Ui()->NextHotItem() == &m_MediaNextButton))
			Ui()->SetHotItem(nullptr);
}

void CScoreboard::RenderFriendsPanel(CUIRect Panel)
{
	TClientLiquidGlass::DrawIngameSurface(Graphics(), Panel, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(22.0f));

	const CNetObj_PlayerInfo *apFriends[MAX_CLIENTS];
	bool aAdded[MAX_CLIENTS] = {};
	int NumFriends = 0;

	// 按存活 -> 阵亡 -> 观战顺序收集在线好友，保留 DDTeam 连续分组顺序，与主榜一致。
	for(int RenderDead = 0; RenderDead < 2; ++RenderDead)
	{
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apInfoByDDTeamScore[i];
			if(!pInfo || pInfo->m_Team == TEAM_SPECTATORS || pInfo->m_ClientId < 0 || pInfo->m_ClientId >= MAX_CLIENTS)
				continue;
			if(aAdded[pInfo->m_ClientId] || !GameClient()->m_aClients[pInfo->m_ClientId].m_Friend)
				continue;
			const bool IsDead = (Client()->m_TranslationContext.m_aClients[pInfo->m_ClientId].m_PlayerFlags7 & protocol7::PLAYERFLAG_DEAD) != 0;
			if((RenderDead != 0) != IsDead)
				continue;
			aAdded[pInfo->m_ClientId] = true;
			apFriends[NumFriends++] = pInfo;
		}
	}
	for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apInfoByName)
	{
		if(!pInfo || pInfo->m_Team != TEAM_SPECTATORS || pInfo->m_ClientId < 0 || pInfo->m_ClientId >= MAX_CLIENTS)
			continue;
		if(aAdded[pInfo->m_ClientId] || !GameClient()->m_aClients[pInfo->m_ClientId].m_Friend)
			continue;
		aAdded[pInfo->m_ClientId] = true;
		apFriends[NumFriends++] = pInfo;
	}

	// 顶部标题栏高度 30.0f、字号 20.0f，与右侧主计分板标题栏像素级对齐
	CUIRect Header, Body;
	Panel.HSplitTop(30.0f, &Header, &Body);
	TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Header);

	CUIRect HeaderInner = Header;
	HeaderInner.VMargin(MARGIN, &HeaderInner);
	char aCount[16];
	str_format(aCount, sizeof(aCount), "%d", NumFriends);
	const float CountFontSize = 12.0f;
	const float BadgeW = std::max(24.0f, TextRender()->TextWidth(CountFontSize, aCount) + 12.0f);
	CUIRect TitleRect, BadgeRect;
	HeaderInner.VSplitRight(BadgeW, &TitleRect, &BadgeRect);
	BadgeRect.HMargin((BadgeRect.h - 20.0f) * 0.5f, &BadgeRect);
	const ColorRGBA AccentCol = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, BadgeRect.x, BadgeRect.y);
	if(NumFriends > 0)
		TClientLiquidGlass::DrawOutlinedPill(Graphics(), BadgeRect, AccentCol.WithAlpha(0.24f), AccentCol.WithAlpha(0.50f), IGraphics::CORNER_ALL, BadgeRect.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
	else
		BadgeRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, BadgeRect.h * 0.5f);

	TextRender()->TextColor(TextRender()->DefaultTextColor());
	Ui()->DoLabel(&TitleRect, Localize("Friends"), 20.0f, TEXTALIGN_ML);
	TextRender()->TextColor(NumFriends > 0 ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.80f, 0.84f, 0.90f, 0.60f));
	Ui()->DoLabel(&BadgeRect, aCount, CountFontSize, TEXTALIGN_MC);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	if(NumFriends == 0)
		return;

	const CNetObj_GameInfo *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	const CNetObj_GameData *pGameDataObj = GameClient()->m_Snap.m_pGameDataObj;
	const bool Race7 = Client()->IsSixup() && pGameInfoObj && (pGameInfoObj->m_GameFlags & protocol7::GAMEFLAG_RACE);
	const bool TimeScore = GameClient()->m_GameInfo.m_TimeScore;
	const bool MillisecondScore = GameClient()->m_ReceivedDDNetPlayerFinishTimes;
	const bool TrueMilliseconds = GameClient()->m_ReceivedDDNetPlayerFinishTimesMillis;
	const bool UseTime = Race7 || TimeScore || MillisecondScore;
	const bool LowScoreboardWidth = Body.w < 350.0f;

	// 行高、Tee 尺寸、字号完全对齐 RenderScoreboard
	float LineHeight;
	float TeeSizeMod;
	float Spacing;
	float RoundRadius;
	float FontSize;
	if(NumFriends <= 8)
	{
		LineHeight = 30.0f;
		TeeSizeMod = 0.5f;
		Spacing = 6.0f;
		RoundRadius = 6.0f;
		FontSize = 12.0f;
	}
	else if(NumFriends <= 12)
	{
		LineHeight = 25.0f;
		TeeSizeMod = 0.45f;
		Spacing = 2.5f;
		RoundRadius = 6.0f;
		FontSize = 12.0f;
	}
	else if(NumFriends <= 16)
	{
		LineHeight = 20.0f;
		TeeSizeMod = 0.4f;
		Spacing = 1.0f;
		RoundRadius = 5.0f;
		FontSize = 11.5f;
	}
	else
	{
		LineHeight = 19.5f;
		TeeSizeMod = 0.36f;
		Spacing = 1.5f;
		RoundRadius = 5.0f;
		FontSize = 10.5f;
	}

	// 表头高度 22.0f 及四列偏移完全对齐 RenderScoreboard
	const float HeadlineFontsize = 11.0f;
	CUIRect Headline;
	Body.HSplitTop(HeadlineFontsize * 2.0f, &Headline, &Body);
	CUIRect LayoutRect = Headline;
	if(m_FriendsScrollRegion.ScrollbarShown())
		LayoutRect.VSplitRight(10.0f, &LayoutRect, nullptr);

	const float BadgeSize = std::min(FontSize * 1.75f, LineHeight);
	const float FriendTeamColReserve = (g_Config.m_MeClientBadge && NumFriends > 8) ? (FontSize / 1.5f) * 2.3f : 0.0f;
	const float ScoreMargin = g_Config.m_MeClientBadge ? std::max(MARGIN, FriendTeamColReserve + BadgeSize + 4.0f) : MARGIN;
	const float ScoreOffset = LayoutRect.x + ScoreMargin;
	const float ScoreLength = TextRender()->TextWidth(FontSize, UseTime ? "00:00:00" : "99999");
	const float TeeOffset = ScoreOffset + ScoreLength + MARGIN;
	const float TeeLength = 60.0f * TeeSizeMod;
	const float NameOffset = TeeOffset + TeeLength;
	const float PingLength = 27.5f;
	const float PingOffset = LayoutRect.x + LayoutRect.w - PingLength - MARGIN;
	const float CountryOffset = PingOffset - 4.0f;

	float NameLength = (LowScoreboardWidth ? 90.0f : 150.0f) - TeeLength;
	const float MinMiddleGap = 5.0f;
	const float AvailableMiddle = CountryOffset - NameOffset;
	if(NameLength + MinMiddleGap > AvailableMiddle)
	{
		const float Shrinkable = AvailableMiddle - MinMiddleGap;
		NameLength = std::max(0.0f, Shrinkable * 0.7f);
	}
	const float ClanOffset = NameOffset + NameLength + 2.5f;
	const float ClanLength = std::max(0.0f, CountryOffset - ClanOffset - 2.5f);

	{
		const ColorRGBA HeadlineColor(0.84f, 0.86f, 0.90f, 0.78f);
		TextRender()->TextColor(HeadlineColor);
		CUIRect HScore = {ScoreOffset, Headline.y, ScoreLength, Headline.h};
		CUIRect HName = {NameOffset, Headline.y, NameLength, Headline.h};
		CUIRect HClan = {ClanOffset, Headline.y, ClanLength, Headline.h};
		CUIRect HPing = {PingOffset, Headline.y, PingLength, Headline.h};
		Ui()->DoLabel(&HScore, UseTime ? Localize("Time") : Localize("Score"), HeadlineFontsize, TEXTALIGN_MR);
		Ui()->DoLabel(&HName, Localize("Name"), HeadlineFontsize, TEXTALIGN_ML);
		Ui()->DoLabel(&HClan, Localize("Clan"), HeadlineFontsize, TEXTALIGN_MC);
		Ui()->DoLabel(&HPing, Localize("Ping"), HeadlineFontsize, TEXTALIGN_MR);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Headline);
	}

	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollbarThickness = 8.0f;
	ScrollParams.m_ScrollbarMargin = 2.0f;
	ScrollParams.m_ScrollbarNoOuterMargin = true;
	ScrollParams.m_ScrollUnit = (LineHeight + Spacing) * 3.0f;
	m_FriendsScrollRegion.Begin(&Body, &ScrollParams);

	int PrevDDTeam = -1;
	int CurrentDDTeamSize = 0;
	float TeamStartX = Body.x;
	float TeamStartY = Body.y;
	const int MaxTeamSize = GameClient()->MaxTeamSize();
	char aBuf[64];

	for(int i = 0; i < NumFriends; ++i)
	{
		const CNetObj_PlayerInfo *pInfo = apFriends[i];
		const CGameClient::CClientData &ClientData = GameClient()->m_aClients[pInfo->m_ClientId];
		CPlayerElement &Player = m_aPlayers[pInfo->m_ClientId];

		const bool IsSpec = pInfo->m_Team == TEAM_SPECTATORS;
		const bool IsDead = !IsSpec && (Client()->m_TranslationContext.m_aClients[pInfo->m_ClientId].m_PlayerFlags7 & protocol7::PLAYERFLAG_DEAD);
		const int DDTeam = IsSpec ? TEAM_FLOCK : GameClient()->m_Teams.Team(pInfo->m_ClientId);
		int NextDDTeam = TEAM_FLOCK;
		if(i + 1 < NumFriends && apFriends[i + 1]->m_Team != TEAM_SPECTATORS)
			NextDDTeam = GameClient()->m_Teams.Team(apFriends[i + 1]->m_ClientId);

		CUIRect RowAndSpacing, Row;
		Body.HSplitTop(LineHeight + Spacing, &RowAndSpacing, &Body);
		RowAndSpacing.HSplitTop(LineHeight, &Row, nullptr);
		const bool RowVisible = m_FriendsScrollRegion.AddRect(RowAndSpacing);

		// DDTeam 队伍底色分组框与队伍标签（与主计分板完全一致）
		if(DDTeam != TEAM_FLOCK)
		{
			const ColorRGBA TeamColor = GameClient()->GetDDTeamColor(DDTeam).WithAlpha(0.30f);
			int TeamRectCorners = 0;
			if(PrevDDTeam != DDTeam)
			{
				TeamRectCorners |= IGraphics::CORNER_T;
				TeamStartX = Row.x;
				TeamStartY = Row.y;
			}
			if(NextDDTeam != DDTeam)
				TeamRectCorners |= IGraphics::CORNER_B;
			if(RowVisible)
				RowAndSpacing.Draw(TeamColor, TeamRectCorners, RoundRadius);

			++CurrentDDTeamSize;
			if(NextDDTeam != DDTeam)
			{
				if(RowVisible)
				{
					const float TeamFontSize = FontSize / 1.5f;
					const bool FriendGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
					const ColorRGBA PrevOut = TextRender()->GetTextOutlineColor();
					if(FriendGlass)
					{
						TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.0f);
						TextRender()->TextColor(0.95f, 0.96f, 0.99f, 0.92f);
					}
					if(NumFriends > 8)
					{
						if(DDTeam == GameClient()->m_Teams.TeamSuper())
							str_copy(aBuf, Localize("Super"));
						else if(CurrentDDTeamSize <= 1)
							str_format(aBuf, sizeof(aBuf), "%d", DDTeam);
						else
							str_format(aBuf, sizeof(aBuf), Localize("%d\n(%d/%d)", "Team and size"), DDTeam, CurrentDDTeamSize, MaxTeamSize);
						TextRender()->Text(TeamStartX, std::max(TeamStartY + Row.h / 2.0f - TeamFontSize, TeamStartY + 1.5f), TeamFontSize, aBuf);
					}
					else
					{
						if(DDTeam == GameClient()->m_Teams.TeamSuper())
							str_copy(aBuf, Localize("Super"));
						else if(CurrentDDTeamSize > 1)
							str_format(aBuf, sizeof(aBuf), Localize("Team %d (%d/%d)"), DDTeam, CurrentDDTeamSize, MaxTeamSize);
						else
							str_format(aBuf, sizeof(aBuf), Localize("Team %d"), DDTeam);
						TextRender()->Text(Row.x + Row.w / 2.0f - TextRender()->TextWidth(TeamFontSize, aBuf) / 2.0f + 5.0f, Row.y + Row.h, TeamFontSize, aBuf);
					}
					TextRender()->TextOutlineColor(PrevOut);
				}
				CurrentDDTeamSize = 0;
			}
		}
		PrevDDTeam = DDTeam;

		if(!RowVisible)
		{
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			continue;
		}

		ColorRGBA TextColor = TextRender()->DefaultTextColor();
		TextColor.a = (IsSpec || IsDead) ? 0.56f : 1.0f;
		TextRender()->TextColor(TextColor);

		const bool IsLocal = GameClient()->m_aLocalIds[0] == pInfo->m_ClientId ||
				     (Client()->DummyConnected() && GameClient()->m_aLocalIds[1] == pInfo->m_ClientId);
		const bool Highlighted = (!GameClient()->m_Snap.m_SpecInfo.m_Active && pInfo->m_Local) ||
					 (GameClient()->m_Snap.m_SpecInfo.m_SpectatorId == SPEC_FREEVIEW && pInfo->m_Local) ||
					 (GameClient()->m_Snap.m_SpecInfo.m_Active && pInfo->m_ClientId == GameClient()->m_Snap.m_SpecInfo.m_SpectatorId);
		if(Highlighted)
		{
			const ColorRGBA RowAccent = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass, Row.x, Row.y);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), Row, RowAccent.WithAlpha(0.20f), RowAccent.WithAlpha(0.48f), IGraphics::CORNER_ALL, RoundRadius, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
		}

		if(m_MouseUnlocked)
		{
			const int ButtonResult = Ui()->DoButtonLogic(&Player.m_FriendButtonId, 0, &Row, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);
			if(ButtonResult != 0)
			{
				m_ScoreboardPopupContext.m_pScoreboard = this;
				m_ScoreboardPopupContext.m_ClientId = pInfo->m_ClientId;
				m_ScoreboardPopupContext.m_IsLocal = IsLocal;
				m_ScoreboardPopupContext.m_IsSpectating = IsSpec;

				Ui()->DoPopupMenu(&m_ScoreboardPopupContext, Ui()->MouseX(), Ui()->MouseY(), 110.0f,
					m_ScoreboardPopupContext.m_IsLocal ? 58.5f : 116.5f, &m_ScoreboardPopupContext, CScoreboardPopupContext::Render);
			}

			if(Ui()->HotItem() == &Player.m_FriendButtonId ||
				(Ui()->IsPopupOpen(&m_ScoreboardPopupContext) && m_ScoreboardPopupContext.m_ClientId == pInfo->m_ClientId))
			{
				Row.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f), IGraphics::CORNER_ALL, RoundRadius);
			}
		}

		// 1. 分数 / 过图时间（观战态显示眼睛与观战提示）
		CUIRect ScorePosition = {ScoreOffset, Row.y, ScoreLength, Row.h};
		if(IsSpec)
		{
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->TextColor(ColorRGBA(0.80f, 0.84f, 0.90f, 0.72f));
			Ui()->DoLabel(&ScorePosition, FontIcon::EYE, FontSize * 0.92f, TEXTALIGN_MR);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			TextRender()->TextColor(TextColor);
		}
		else if(Race7)
		{
			Ui()->RenderTime(ScorePosition, FontSize, pInfo->m_Score / 1000, pInfo->m_Score == protocol7::FinishTime::NOT_FINISHED, pInfo->m_Score % 1000, true,
				Player.m_Score, Player.m_ScoreMillis, TextColor);
		}
		else if(MillisecondScore)
		{
			Ui()->RenderTime(ScorePosition, FontSize, ClientData.m_FinishTimeSeconds, ClientData.m_FinishTimeSeconds == FinishTime::NOT_FINISHED_MILLIS, ClientData.m_FinishTimeMillis, TrueMilliseconds,
				Player.m_Score, Player.m_ScoreMillis, TextColor);
		}
		else if(TimeScore)
		{
			Ui()->RenderTime(ScorePosition, FontSize, pInfo->m_Score, pInfo->m_Score == FinishTime::NOT_FINISHED_TIMESCORE, -1, false,
				Player.m_Score, Player.m_ScoreMillis, TextColor);
		}
		else
		{
			str_format(aBuf, sizeof(aBuf), "%d", std::clamp(pInfo->m_Score, -999, 99999));
			Player.m_Score.Update(TextRender(), aBuf, FontSize);
			Player.m_Score.Render(TextRender(), vec2(ScoreOffset + ScoreLength - Player.m_Score.Width(), ScorePosition.y + (Row.h - FontSize) / 2.0f), TextColor);
		}

		// 2. TClient 企鹅客户端标识
		if(g_Config.m_MeClientBadge && pInfo->m_ClientId >= 0 && GameClient()->m_ClientBadge.IsTClientUser(pInfo->m_ClientId))
		{
			const float BadgeX = LayoutRect.x + FriendTeamColReserve + (ScoreMargin - FriendTeamColReserve - BadgeSize) / 2.0f;
			GameClient()->m_ClientBadge.RenderBadge(vec2(BadgeX, Row.y + (Row.h - BadgeSize) / 2.0f), BadgeSize, TextColor.a);
		}

		// 3. CTF 旗帜 + Tee 皮肤
		if(!IsSpec && pGameInfoObj && (pGameInfoObj->m_GameFlags & GAMEFLAG_FLAGS) &&
			pGameDataObj && (pGameDataObj->m_FlagCarrierRed == pInfo->m_ClientId || pGameDataObj->m_FlagCarrierBlue == pInfo->m_ClientId))
		{
			Graphics()->TextureSet(pGameDataObj->m_FlagCarrierBlue == pInfo->m_ClientId ? GameClient()->m_GameSkin.m_SpriteFlagBlue : GameClient()->m_GameSkin.m_SpriteFlagRed);
			Graphics()->QuadsBegin();
			Graphics()->QuadsSetSubset(1.0f, 0.0f, 0.0f, 1.0f);
			IGraphics::CQuadItem QuadItem(TeeOffset, Row.y - 2.5f - Spacing / 2.0f, Row.h / 2.0f, Row.h);
			Graphics()->QuadsDrawTL(&QuadItem, 1);
			Graphics()->QuadsEnd();
		}

		if(IsDead)
		{
			Graphics()->TextureSet(m_DeadTeeTexture);
			Graphics()->QuadsBegin();
			if(GameClient()->IsTeamPlay())
				Graphics()->SetColor(GameClient()->m_Skins7.GetTeamColor(true, 0, ClientData.m_Team, protocol7::SKINPART_BODY));
			CTeeRenderInfo TeeInfo = ClientData.m_RenderInfo;
			TeeInfo.m_Size *= TeeSizeMod;
			IGraphics::CQuadItem QuadItem(TeeOffset, Row.y, TeeInfo.m_Size, TeeInfo.m_Size);
			Graphics()->QuadsDrawTL(&QuadItem, 1);
			Graphics()->QuadsEnd();
		}
		else
		{
			CTeeRenderInfo TeeInfo = ClientData.m_RenderInfo;
			TeeInfo.m_Size *= TeeSizeMod;
			vec2 OffsetToMid;
			CRenderTools::GetRenderTeeOffsetToRenderedTee(CAnimState::GetIdle(), &TeeInfo, OffsetToMid);
			const vec2 TeeRenderPos = vec2(TeeOffset + TeeLength / 2.0f, Row.y + Row.h / 2.0f + OffsetToMid.y);
			RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos, TextColor.a);

			if(m_MouseUnlocked)
			{
				const CUIRect SkinRect = {TeeOffset, Row.y, TeeLength, Row.h};
				GameClient()->m_Tooltips.DoToolTip(&Player.m_FriendButtonId, &SkinRect, ClientData.m_aSkinName);
			}
		}

		const float TextY = Row.y + (Row.h - FontSize) / 2.0f;

		// 4. 完整姓名（含 ID、屏蔽图标、投票钩、管理员色、仇人色、渐变色）
		{
			char aNameBuf[MAX_NAME_LENGTH];
			GameClient()->StreamerName(pInfo->m_ClientId, aNameBuf, sizeof(aNameBuf));
			if(g_Config.m_ClShowIds)
			{
				char aClientId[16];
				GameClient()->FormatClientId(pInfo->m_ClientId, aClientId, EClientIdFormat::INDENT_AUTO);
				str_copy(aBuf, aClientId);
				str_append(aBuf, aNameBuf);
			}
			else
			{
				str_copy(aBuf, aNameBuf);
			}

			ColorRGBA NameColor = TextColor;
			if(ClientData.m_AuthLevel)
				NameColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClAuthedPlayerColor)).WithMultipliedAlpha(TextColor.a);
			const bool HasWarNameColor = pInfo->m_ClientId >= 0 && g_Config.m_TcWarList && g_Config.m_TcWarListScoreboard && GameClient()->m_WarList.GetAnyWar(pInfo->m_ClientId);
			if(HasWarNameColor)
				NameColor = GameClient()->m_WarList.GetNameplateColor(pInfo->m_ClientId).WithMultipliedAlpha(TextColor.a);

			float NameTextOffset = NameOffset;
			const bool Muted = pInfo->m_ClientId >= 0 && (ClientData.m_Foe || ClientData.m_ChatIgnore);
			if(Muted)
			{
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				Player.m_MuteMark.Update(TextRender(), FontIcon::COMMENT_SLASH, FontSize);
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
				Player.m_MuteMark.Render(TextRender(), vec2(NameTextOffset, TextY), NameColor);
				NameTextOffset += Player.m_MuteMark.Width();
			}
			if(pInfo->m_Local && GameClient()->m_Voting.IsVoting() && GameClient()->m_Voting.TakenChoice() != 0)
			{
				Player.m_VoteMark.Update(TextRender(), "✓", FontSize);
				const float MarkSpacing = FontSize * 0.2f;
				if(NameTextOffset - NameOffset + Player.m_VoteMark.Width() + MarkSpacing <= NameLength)
				{
					Player.m_VoteMark.Render(TextRender(), vec2(NameTextOffset, TextY), ColorRGBA(0.1f, 1.0f, 0.1f, TextColor.a));
					NameTextOffset += Player.m_VoteMark.Width() + MarkSpacing;
				}
			}

			const float NameLineWidth = std::max(NameLength - (NameTextOffset - NameOffset), 0.0f);
			if(!HasWarNameColor && pInfo->m_ClientId >= 0 && g_Config.m_TcGradientName && CTClientGradient::AppliesTo(pInfo->m_ClientId, GameClient()))
			{
				const float Phase = CTClientGradient::AnimatePhase(IsActive() ? 0.0 : Client()->GlobalTime());
				std::vector<STextColorSplit> vGradientSplits;
				if(ClientData.m_AuthLevel)
				{
					const ColorRGBA AuthColor = NameColor.WithAlpha(1.0f);
					const ColorRGBA DimColor(AuthColor.r * 0.4f, AuthColor.g * 0.4f, AuthColor.b * 0.4f, AuthColor.a);
					vGradientSplits = CTClientGradient::BuildAnimatedColorSplits(aBuf, DimColor, AuthColor, Phase);
				}
				else
				{
					vGradientSplits = CTClientGradient::BuildAnimatedTextSplits(aBuf, pInfo->m_ClientId, GameClient(), Phase);
				}
				Player.m_Name.UpdateColored(TextRender(), aBuf, FontSize, vGradientSplits, CTClientGradient::PhaseBucket(Phase), NameLineWidth, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
				Player.m_Name.Render(TextRender(), vec2(NameTextOffset, TextY), ColorRGBA(1.0f, 1.0f, 1.0f, NameColor.a));
			}
			else
			{
				Player.m_Name.Update(TextRender(), aBuf, FontSize, NameLineWidth, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
				Player.m_Name.Render(TextRender(), vec2(NameTextOffset, TextY), NameColor);
			}

			if(Client()->IsSixup() && (Client()->m_TranslationContext.m_aClients[pInfo->m_ClientId].m_PlayerFlags7 & protocol7::PLAYERFLAG_READY))
			{
				Player.m_ReadyMark.Update(TextRender(), "✓", FontSize);
				Player.m_ReadyMark.Render(TextRender(), vec2(NameTextOffset + Player.m_Name.Width(), TextY), ColorRGBA(0.1f, 1.0f, 0.1f, TextColor.a));
			}
		}

		// 5. 完整战队列（含同战队高亮、仇人战队色、渐变色）
		{
			char aFriendClanCheck[MAX_CLAN_LENGTH];
			GameClient()->StreamerClan(pInfo->m_ClientId, aFriendClanCheck, sizeof(aFriendClanCheck));
			char aLocalClanCheck[MAX_CLAN_LENGTH] = "";
			if(GameClient()->m_aLocalIds[g_Config.m_ClDummy] >= 0)
				GameClient()->StreamerClan(GameClient()->m_aLocalIds[g_Config.m_ClDummy], aLocalClanCheck, sizeof(aLocalClanCheck));
			ColorRGBA ClanColor = TextColor;
			const bool SameClanColor = aFriendClanCheck[0] != '\0' && GameClient()->m_aLocalIds[g_Config.m_ClDummy] >= 0 &&
						   str_comp(aFriendClanCheck, aLocalClanCheck) == 0;
			if(SameClanColor)
				ClanColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClSameClanColor)).WithMultipliedAlpha(TextColor.a);
			const bool HasWarClanColor = pInfo->m_ClientId >= 0 && g_Config.m_TcWarList && g_Config.m_TcWarListScoreboard && GameClient()->m_WarList.GetAnyWar(pInfo->m_ClientId);
			if(HasWarClanColor)
				ClanColor = GameClient()->m_WarList.GetClanColor(pInfo->m_ClientId).WithMultipliedAlpha(TextColor.a);

			char aClanBuf[MAX_CLAN_LENGTH];
			GameClient()->StreamerClan(pInfo->m_ClientId, aClanBuf, sizeof(aClanBuf));
			if(!HasWarClanColor && pInfo->m_ClientId >= 0 && g_Config.m_TcGradientClan && CTClientGradient::AppliesTo(pInfo->m_ClientId, GameClient()))
			{
				const float Phase = CTClientGradient::AnimatePhase(IsActive() ? 0.0 : Client()->GlobalTime());
				std::vector<STextColorSplit> vGradientSplits;
				if(SameClanColor)
				{
					const ColorRGBA Highlight = ClanColor.WithAlpha(1.0f);
					const ColorRGBA DimColor(Highlight.r * 0.4f, Highlight.g * 0.4f, Highlight.b * 0.4f, Highlight.a);
					vGradientSplits = CTClientGradient::BuildAnimatedColorSplits(aClanBuf, DimColor, Highlight, Phase);
				}
				else
				{
					vGradientSplits = CTClientGradient::BuildAnimatedTextSplits(aClanBuf, pInfo->m_ClientId, GameClient(), Phase);
				}
				Player.m_Clan.UpdateColored(TextRender(), aClanBuf, FontSize, vGradientSplits, CTClientGradient::PhaseBucket(Phase), ClanLength, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
				Player.m_Clan.Render(TextRender(), vec2(ClanOffset + (ClanLength - std::min(Player.m_Clan.Width(), ClanLength)) / 2.0f, TextY), ColorRGBA(1.0f, 1.0f, 1.0f, ClanColor.a));
			}
			else
			{
				Player.m_Clan.Update(TextRender(), aClanBuf, FontSize, ClanLength, TEXTFLAG_RENDER | TEXTFLAG_ELLIPSIS_AT_END);
				Player.m_Clan.Render(TextRender(), vec2(ClanOffset + (ClanLength - std::min(Player.m_Clan.Width(), ClanLength)) / 2.0f, TextY), ClanColor);
			}
		}

		// 6. 完整延迟列
		{
			ColorRGBA PingColor = TextRender()->DefaultTextColor();
			if(g_Config.m_ClEnablePingColor)
				PingColor = color_cast<ColorRGBA>(ColorHSLA((300.0f - std::clamp(pInfo->m_Latency, 0, 300)) / 1000.0f, 1.0f, 0.5f));
			PingColor.a *= TextColor.a;
			str_format(aBuf, sizeof(aBuf), "%d", std::clamp(pInfo->m_Latency, 0, 999));
			Player.m_Ping.Update(TextRender(), aBuf, FontSize);
			Player.m_Ping.Render(TextRender(), vec2(PingOffset + PingLength - Player.m_Ping.Width(), TextY), PingColor);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}

	m_FriendsScrollRegion.End();
}

void CScoreboard::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	if(!IsActive())
	{
		// lock mouse if scoreboard was opened by being dead or game pause
		if(m_MouseUnlocked)
		{
			LockMouse();
		}
		return;
	}

	if(!GameClient()->m_Menus.IsActive() && !GameClient()->m_Chat.IsActive())
	{
		Ui()->StartCheck();
		Ui()->Update();
		if(!m_MouseUnlocked)
		{
			// 未解锁鼠标时滚轮用于切武器，消费掉 UI 滚动热键避免计分板跟着跳动。
			Ui()->ConsumeHotkey(CUi::HOTKEY_SCROLL_UP);
			Ui()->ConsumeHotkey(CUi::HOTKEY_SCROLL_DOWN);
		}
	}

	// if the score board is active, then we should clear the motd message as well
	if(GameClient()->m_Motd.IsActive())
		GameClient()->m_Motd.Clear();

	const CUIRect Screen = *Ui()->Screen();
	Ui()->MapScreen();

	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	TClientLiquidGlass::CFrameScope GlassScope(IngameGlass);
	const CNetObj_GameInfo *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	const bool Teams = GameClient()->IsTeamPlay();
	const auto &aTeamSize = GameClient()->m_Snap.m_aTeamSize;
	int aMainTeamSize[2] = {aTeamSize[TEAM_RED], aTeamSize[TEAM_BLUE]};
	bool HasOnlineFriends = false;
	if(IngameGlass)
	{
		aMainTeamSize[TEAM_RED] = 0;
		aMainTeamSize[TEAM_BLUE] = 0;
		for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apInfoByDDTeamScore)
		{
			if(!pInfo || pInfo->m_ClientId < 0 || pInfo->m_ClientId >= MAX_CLIENTS)
				continue;
			if(GameClient()->m_aClients[pInfo->m_ClientId].m_Friend)
			{
				HasOnlineFriends = true;
				continue;
			}
			if(pInfo->m_Team == TEAM_RED || pInfo->m_Team == TEAM_BLUE)
				++aMainTeamSize[pInfo->m_Team];
		}
		if(!HasOnlineFriends)
		{
			for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apInfoByName)
			{
				if(pInfo && pInfo->m_ClientId >= 0 && pInfo->m_ClientId < MAX_CLIENTS && GameClient()->m_aClients[pInfo->m_ClientId].m_Friend)
				{
					HasOnlineFriends = true;
					break;
				}
			}
		}
	}
	const int NumPlayers = Teams ? std::max(aMainTeamSize[TEAM_RED], aMainTeamSize[TEAM_BLUE]) : aMainTeamSize[TEAM_RED];

	const float ScoreboardSmallWidth = 375.0f + 10.0f;
	float ScoreboardWidth = !Teams && NumPlayers <= 16 ? ScoreboardSmallWidth : 750.0f;
	const float TitleHeight = 30.0f;
	const float BoardHeight = 355.0f + TitleHeight;

	CUIRect FriendsPanel = {0.0f, 75.0f, 0.0f, BoardHeight};
	CUIRect Scoreboard = {(Screen.w - ScoreboardWidth) / 2.0f, 75.0f, ScoreboardWidth, BoardHeight};
	bool ForceSingleColumnMain = false;
	if(IngameGlass && HasOnlineFriends)
	{
		// 好友栏与标准单列主计分板同宽（385.0f），保留完整列宽不压缩。
		float FriendsWidth = ScoreboardSmallWidth;
		const float FriendsGap = 10.0f;
		const float MaxTotalWidth = std::max(385.0f, Screen.w - 20.0f);
		if(FriendsWidth + FriendsGap + ScoreboardWidth > MaxTotalWidth)
		{
			if(!Teams)
			{
				// 屏幕不足以同时放下「完整好友栏 + 双列主榜」时，右侧主榜自动收为同宽不压缩单列滚动。
				ScoreboardWidth = ScoreboardSmallWidth;
				ForceSingleColumnMain = true;
				if(FriendsWidth + FriendsGap + ScoreboardWidth > MaxTotalWidth)
				{
					FriendsWidth = (MaxTotalWidth - FriendsGap) * 0.5f;
					ScoreboardWidth = FriendsWidth;
				}
			}
			else
			{
				FriendsWidth = std::max(350.0f, (MaxTotalWidth - FriendsGap) / 3.0f);
				ScoreboardWidth = std::max(350.0f, MaxTotalWidth - FriendsWidth - FriendsGap);
			}
		}
		const float TotalWidth = FriendsWidth + FriendsGap + ScoreboardWidth;
		const float StartX = (Screen.w - TotalWidth) * 0.5f;
		FriendsPanel = {StartX, 75.0f, FriendsWidth, BoardHeight};
		Scoreboard = {StartX + FriendsWidth + FriendsGap, 75.0f, ScoreboardWidth, BoardHeight};
		RenderFriendsPanel(FriendsPanel);
	}
	const CUIRect ScoreboardOuter = Scoreboard;
	CScoreboardRenderState RenderState{};

	if(Teams)
	{
		const char *pRedTeamName = GetTeamName(TEAM_RED);
		const char *pBlueTeamName = GetTeamName(TEAM_BLUE);

		// Game over title
		const CNetObj_GameData *pGameDataObj = GameClient()->m_Snap.m_pGameDataObj;
		if((pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_GAMEOVER) && pGameDataObj)
		{
			char aTitle[256];
			if(pGameDataObj->m_TeamscoreRed > pGameDataObj->m_TeamscoreBlue)
			{
				TextRender()->TextColor(ColorRGBA(0.975f, 0.17f, 0.17f, 1.0f));
				if(pRedTeamName == nullptr)
				{
					str_copy(aTitle, Localize("Red team wins!"));
				}
				else
				{
					str_format(aTitle, sizeof(aTitle), Localize("%s wins!"), pRedTeamName);
				}
			}
			else if(pGameDataObj->m_TeamscoreBlue > pGameDataObj->m_TeamscoreRed)
			{
				TextRender()->TextColor(ColorRGBA(0.17f, 0.46f, 0.975f, 1.0f));
				if(pBlueTeamName == nullptr)
				{
					str_copy(aTitle, Localize("Blue team wins!"));
				}
				else
				{
					str_format(aTitle, sizeof(aTitle), Localize("%s wins!"), pBlueTeamName);
				}
			}
			else
			{
				TextRender()->TextColor(ColorRGBA(0.91f, 0.78f, 0.33f, 1.0f));
				str_copy(aTitle, Localize("Draw!"));
			}

			const float TitleFontSize = 36.0f;
			CUIRect GameOverTitle = {Scoreboard.x, Scoreboard.y - TitleFontSize - 6.0f, Scoreboard.w, TitleFontSize};
			Ui()->DoLabel(&GameOverTitle, aTitle, TitleFontSize, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		CUIRect RedScoreboard, BlueScoreboard, RedTitle, BlueTitle;
		Scoreboard.VSplitMid(&RedScoreboard, &BlueScoreboard, IngameGlass ? 10.0f : 7.5f);
		const CUIRect RedFull = RedScoreboard;
		const CUIRect BlueFull = BlueScoreboard;
		RedScoreboard.HSplitTop(TitleHeight, &RedTitle, &RedScoreboard);
		BlueScoreboard.HSplitTop(TitleHeight, &BlueTitle, &BlueScoreboard);

		if(IngameGlass)
		{
			const float CardR = TClientLiquidGlass::Px(22.0f);
			TClientLiquidGlass::DrawIngameSurface(Graphics(), RedFull, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, CardR);
			TClientLiquidGlass::DrawIngameSurface(Graphics(), BlueFull, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, CardR);
			const ColorRGBA RedTop(0.95f, 0.22f, 0.24f, 0.42f), RedBot(0.95f, 0.22f, 0.24f, 0.16f);
			const ColorRGBA BlueTop(0.20f, 0.48f, 0.98f, 0.42f), BlueBot(0.20f, 0.48f, 0.98f, 0.16f);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), RedTitle, RedTop, RedTop, RedBot, RedBot, IGraphics::CORNER_T, CardR);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), BlueTitle, BlueTop, BlueTop, BlueBot, BlueBot, IGraphics::CORNER_T, CardR);
			TClientLiquidGlass::DrawIosRowSeparator(Graphics(), RedTitle);
			TClientLiquidGlass::DrawIosRowSeparator(Graphics(), BlueTitle);
		}
		else
		{
			RedTitle.Draw(ColorRGBA(0.975f, 0.17f, 0.17f, 0.5f), IGraphics::CORNER_T, 7.5f);
			BlueTitle.Draw(ColorRGBA(0.17f, 0.46f, 0.975f, 0.5f), IGraphics::CORNER_T, 7.5f);
			RedScoreboard.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_B, 7.5f);
			BlueScoreboard.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_B, 7.5f);
		}

		RenderTitleBar(RedTitle, TEAM_RED, pRedTeamName == nullptr ? Localize("Red team") : pRedTeamName);
		RenderTitleBar(BlueTitle, TEAM_BLUE, pBlueTeamName == nullptr ? Localize("Blue team") : pBlueTeamName);

		auto RenderTeamScoreboard = [&](CUIRect TeamScoreboard, int Team, int TeamSize, CScrollRegion *pTeamScroll) {
			if(IngameGlass || TeamSize <= 64)
			{
				RenderScoreboard(TeamScoreboard, Team, 0, TeamSize, RenderState, -1, pTeamScroll);
			}
			else
			{
				const int FirstColumnSize = 64;
				CUIRect LeftColumn, RightColumn;
				TeamScoreboard.VSplitMid(&LeftColumn, &RightColumn, 2.5f);

				RenderScoreboard(LeftColumn, Team, 0, FirstColumnSize, RenderState, FirstColumnSize);
				RenderScoreboard(RightColumn, Team, FirstColumnSize, TeamSize, RenderState, FirstColumnSize);
			}
		};

		RenderTeamScoreboard(RedScoreboard, TEAM_RED, aMainTeamSize[TEAM_RED], IngameGlass ? &m_RedScrollRegion : nullptr);
		RenderTeamScoreboard(BlueScoreboard, TEAM_BLUE, aMainTeamSize[TEAM_BLUE], IngameGlass ? &m_BlueScrollRegion : nullptr);
	}
	else
	{
		if(IngameGlass)
			TClientLiquidGlass::DrawIngameSurface(Graphics(), Scoreboard, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(22.0f));
		else
			Scoreboard.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 7.5f);

		const char *pTitle;
		if(pGameInfoObj && (pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_GAMEOVER))
		{
			pTitle = Localize("Game over");
		}
		else
		{
			pTitle = GameClient()->Map()->BaseName();
		}

		CUIRect Title;
		Scoreboard.HSplitTop(TitleHeight, &Title, &Scoreboard);
		if(IngameGlass)
			TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Title);
		RenderTitleBar(Title, TEAM_GAME, pTitle);

		if(NumPlayers <= 16 || ForceSingleColumnMain)
		{
			RenderScoreboard(Scoreboard, TEAM_GAME, 0, NumPlayers, RenderState, -1, IngameGlass ? &m_MainScrollRegion : nullptr);
		}
		else if(NumPlayers <= 64)
		{
			if(IngameGlass)
			{
				const int PlayersPerSide = (NumPlayers + 1) / 2;
				CUIRect HeadlineRow;
				Scoreboard.HSplitTop(22.0f, &HeadlineRow, &Scoreboard);
				CUIRect HeadlineContent = HeadlineRow;
				if(m_MainScrollRegion.ScrollbarShown())
					HeadlineContent.VSplitRight(10.0f, &HeadlineContent, nullptr);
				CUIRect LeftHead, RightHead;
				HeadlineContent.VSplitMid(&LeftHead, &RightHead);
				RenderScoreboard(LeftHead, TEAM_GAME, 0, PlayersPerSide, RenderState, PlayersPerSide, &m_MainScrollRegion, true, false);
				RenderScoreboard(RightHead, TEAM_GAME, PlayersPerSide, NumPlayers, RenderState, PlayersPerSide, &m_MainScrollRegion, true, false);
				TClientLiquidGlass::DrawIosRowSeparator(Graphics(), HeadlineRow);

				CScrollRegionParams ScrollParams;
				ScrollParams.m_ScrollbarThickness = 8.0f;
				ScrollParams.m_ScrollbarMargin = 2.0f;
				ScrollParams.m_ScrollbarNoOuterMargin = true;
				ScrollParams.m_ScrollUnit = (19.5f + 1.5f) * 3.0f;
				m_MainScrollRegion.Begin(&Scoreboard, &ScrollParams);
				CUIRect LeftScoreboard, RightScoreboard;
				Scoreboard.VSplitMid(&LeftScoreboard, &RightScoreboard);
				RenderScoreboard(LeftScoreboard, TEAM_GAME, 0, PlayersPerSide, RenderState, PlayersPerSide, &m_MainScrollRegion, false, true);
				RenderScoreboard(RightScoreboard, TEAM_GAME, PlayersPerSide, NumPlayers, RenderState, PlayersPerSide, &m_MainScrollRegion, false, true);
				m_MainScrollRegion.End();
			}
			else
			{
				int PlayersPerSide;
				if(NumPlayers <= 24)
					PlayersPerSide = 12;
				else if(NumPlayers <= 32)
					PlayersPerSide = 16;
				else if(NumPlayers <= 48)
					PlayersPerSide = 24;
				else
					PlayersPerSide = 32;

				CUIRect LeftScoreboard, RightScoreboard;
				Scoreboard.VSplitMid(&LeftScoreboard, &RightScoreboard);
				RenderScoreboard(LeftScoreboard, TEAM_GAME, 0, PlayersPerSide, RenderState);
				RenderScoreboard(RightScoreboard, TEAM_GAME, PlayersPerSide, 2 * PlayersPerSide, RenderState);
			}
		}
		else
		{
			const int NumColumns = 3;
			const int PlayersPerColumn = (NumPlayers + NumColumns - 1) / NumColumns;
			if(IngameGlass)
			{
				CUIRect HeadlineRow;
				Scoreboard.HSplitTop(22.0f, &HeadlineRow, &Scoreboard);
				CUIRect HeadlineContent = HeadlineRow;
				if(m_MainScrollRegion.ScrollbarShown())
					HeadlineContent.VSplitRight(10.0f, &HeadlineContent, nullptr);
				CUIRect RemHead = HeadlineContent;
				const float ColW = HeadlineContent.w / NumColumns;
				for(int i = 0; i < NumColumns; ++i)
				{
					CUIRect HeadCol;
					RemHead.VSplitLeft(ColW, &HeadCol, &RemHead);
					RenderScoreboard(HeadCol, TEAM_GAME, i * PlayersPerColumn, (i + 1) * PlayersPerColumn, RenderState, PlayersPerColumn, &m_MainScrollRegion, true, false);
				}
				TClientLiquidGlass::DrawIosRowSeparator(Graphics(), HeadlineRow);

				CScrollRegionParams ScrollParams;
				ScrollParams.m_ScrollbarThickness = 8.0f;
				ScrollParams.m_ScrollbarMargin = 2.0f;
				ScrollParams.m_ScrollbarNoOuterMargin = true;
				ScrollParams.m_ScrollUnit = (19.5f + 1.5f) * 3.0f;
				m_MainScrollRegion.Begin(&Scoreboard, &ScrollParams);
				CUIRect RemainingScoreboard = Scoreboard;
				const float BodyColW = Scoreboard.w / NumColumns;
				for(int i = 0; i < NumColumns; ++i)
				{
					CUIRect Column;
					RemainingScoreboard.VSplitLeft(BodyColW, &Column, &RemainingScoreboard);
					RenderScoreboard(Column, TEAM_GAME, i * PlayersPerColumn, (i + 1) * PlayersPerColumn, RenderState, PlayersPerColumn, &m_MainScrollRegion, false, true);
				}
				m_MainScrollRegion.End();
			}
			else
			{
				const int ClassicPlayersPerColumn = std::ceil(128.0f / NumColumns);
				CUIRect RemainingScoreboard = Scoreboard;
				for(int i = 0; i < NumColumns; ++i)
				{
					CUIRect Column;
					RemainingScoreboard.VSplitLeft(Scoreboard.w / NumColumns, &Column, &RemainingScoreboard);
					RenderScoreboard(Column, TEAM_GAME, i * ClassicPlayersPerColumn, (i + 1) * ClassicPlayersPerColumn, RenderState);
				}
			}
		}
	}

	// 左侧音乐控制面板：Tab 打开计分板就显示（不需要先解锁光标）。
	// 未解锁光标时按钮点不了，但曲目和状态仍可看，解锁后即可点。
	if(g_Config.m_TcScoreboardMedia)
	{
		// 高 80 = 内边距7 + 3×按钮20 + 2×间距3 + 内边距7
		const float PanelW = 34.0f;
		const float PanelH = 80.0f;
		const float LeftAnchorX = IngameGlass ? FriendsPanel.x : ScoreboardOuter.x;
		const float PanelX = LeftAnchorX - PanelW - 10.0f;
		// 窄窗口或高 UI 缩放时 Scoreboard.x 可能小于面板宽度；以前 clamp 到
		// x=10，结果面板压进计分板左列。空间不足时宁可不画，也不覆盖名单。
		if(PanelX >= 10.0f)
		{
			CUIRect MediaPanel;
			MediaPanel.x = PanelX;
			MediaPanel.y = ScoreboardOuter.y;
			MediaPanel.w = PanelW;
			MediaPanel.h = PanelH;
			RenderMediaPanel(MediaPanel);
		}
	}

	const float SpecWidth = std::min(ScoreboardSmallWidth, ScoreboardOuter.w);
	const float SpecX = IngameGlass ? (ScoreboardOuter.x + (ScoreboardOuter.w - SpecWidth) * 0.5f) : ((Screen.w - ScoreboardSmallWidth) / 2.0f);
	CUIRect Spectators = {SpecX, ScoreboardOuter.y + ScoreboardOuter.h + 5.0f, IngameGlass ? SpecWidth : ScoreboardSmallWidth, 100.0f};
	if(pGameInfoObj && (pGameInfoObj->m_ScoreLimit || pGameInfoObj->m_TimeLimit || (pGameInfoObj->m_RoundNum && pGameInfoObj->m_RoundCurrent)))
	{
		CUIRect Goals;
		Spectators.HSplitTop(25.0f, &Goals, &Spectators);
		Spectators.HSplitTop(5.0f, nullptr, &Spectators);
		RenderGoals(Goals);
	}
	RenderSpectators(Spectators);

	RenderRecordingNotification((Screen.w / 7) * 4 + 10);

	if(!GameClient()->m_Menus.IsActive() && !GameClient()->m_Chat.IsActive())
	{
		Ui()->RenderPopupMenus();

		if(m_MouseUnlocked)
			RenderTools()->RenderCursor(Ui()->MousePos(), 24.0f);

		Ui()->FinishCheck();
	}
}

bool CScoreboard::IsActive() const
{
	// if statboard is active don't show scoreboard
	if(GameClient()->m_Statboard.IsActive())
		return false;

	if(m_Active)
		return true;

	const CNetObj_GameInfo *pGameInfoObj = GameClient()->m_Snap.m_pGameInfoObj;
	if(GameClient()->m_Snap.m_pLocalInfo && !GameClient()->m_Snap.m_SpecInfo.m_Active)
	{
		// we are not a spectator, check if we are dead and the game isn't paused
		if(!GameClient()->m_Snap.m_pLocalCharacter && g_Config.m_ClScoreboardOnDeath &&
			!(pGameInfoObj && pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_PAUSED))
			return true;
	}

	// if the game is over
	if(pGameInfoObj && pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_GAMEOVER)
		return true;

	return false;
}

const char *CScoreboard::GetTeamName(int Team)
{
	dbg_assert(Team == TEAM_RED || Team == TEAM_BLUE, "Team invalid");

	int ClanPlayers = 0;
	const char *pClanName = nullptr;
	for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apInfoByScore)
	{
		if(!pInfo || pInfo->m_Team != Team)
			continue;

		if(!pClanName)
		{
			// [TClient] 审计修复：缓冲改为成员，原实现返回循环内局部数组的悬垂指针
			GameClient()->StreamerClan(pInfo->m_ClientId, m_aTeamName[Team], sizeof(m_aTeamName[Team]));
			pClanName = m_aTeamName[Team];
			ClanPlayers++;
		}
		else
		{
			char aClan[MAX_CLAN_LENGTH];
			GameClient()->StreamerClan(pInfo->m_ClientId, aClan, sizeof(aClan));
			if(str_comp(aClan, pClanName) == 0)
				ClanPlayers++;
			else
				return nullptr;
		}
	}

	if(ClanPlayers > 1 && pClanName[0] != '\0')
		return pClanName;
	else
		return nullptr;
}

CUi::EPopupMenuFunctionResult CScoreboard::CScoreboardPopupContext::Render(void *pContext, CUIRect View, bool Active)
{
	CScoreboardPopupContext *pPopupContext = static_cast<CScoreboardPopupContext *>(pContext);
	CScoreboard *pScoreboard = pPopupContext->m_pScoreboard;
	CUi *pUi = pPopupContext->m_pScoreboard->Ui();

	CGameClient::CClientData &Client = pScoreboard->GameClient()->m_aClients[pPopupContext->m_ClientId];

	if(!Client.m_Active)
		return CUi::POPUP_CLOSE_CURRENT;

	const float Margin = 5.0f;
	View.Margin(Margin, &View);

	CUIRect Label, Container, Action;
	const float ItemSpacing = 2.0f;
	const float FontSize = 12.0f;

	View.HSplitTop(FontSize, &Label, &View);
	char aNameBuf[MAX_NAME_LENGTH];
	pScoreboard->GameClient()->StreamerName(pPopupContext->m_ClientId, aNameBuf, sizeof(aNameBuf));
	pUi->DoLabel(&Label, aNameBuf, FontSize, TEXTALIGN_ML);

	if(!pPopupContext->m_IsLocal)
	{
		const int ActionsNum = 3;
		const float ActionSize = 25.0f;
		const float ActionSpacing = (View.w - (ActionsNum * ActionSize)) / 2;
		int ActionCorners = IGraphics::CORNER_ALL;

		View.HSplitTop(ItemSpacing * 2, nullptr, &View);
		View.HSplitTop(ActionSize, &Container, &View);

		Container.VSplitLeft(ActionSize, &Action, &Container);

		ColorRGBA FriendActionColor = Client.m_Friend ? ColorRGBA(0.95f, 0.3f, 0.3f, 0.85f * pUi->ButtonColorMul(&pPopupContext->m_FriendAction)) :
								ColorRGBA(1.0f, 1.0f, 1.0f, 0.5f * pUi->ButtonColorMul(&pPopupContext->m_FriendAction));
		const char *pFriendActionIcon = pUi->HotItem() == &pPopupContext->m_FriendAction && Client.m_Friend ? FontIcon::HEART_CRACK : FontIcon::HEART;
		if(pUi->DoButton_FontIcon(&pPopupContext->m_FriendAction, pFriendActionIcon, Client.m_Friend, &Action, BUTTONFLAG_LEFT, ActionCorners, true, FriendActionColor))
		{
			if(Client.m_Friend)
			{
				pScoreboard->GameClient()->Friends()->RemoveFriend(Client.m_aName, Client.m_aClan);
			}
			else
			{
				pScoreboard->GameClient()->Friends()->AddFriend(Client.m_aName, Client.m_aClan);
			}
		}

		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&pPopupContext->m_FriendAction, &Action, Client.m_Friend ? Localize("Remove friend") : Localize("Add friend"));

		Container.VSplitLeft(ActionSpacing, nullptr, &Container);
		Container.VSplitLeft(ActionSize, &Action, &Container);

		if(pUi->DoButton_FontIcon(&pPopupContext->m_MuteAction, FontIcon::BAN, Client.m_ChatIgnore, &Action, BUTTONFLAG_LEFT, ActionCorners))
		{
			Client.m_ChatIgnore ^= 1;
		}
		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&pPopupContext->m_MuteAction, &Action, Client.m_ChatIgnore ? Localize("Unmute") : Localize("Mute"));

		Container.VSplitLeft(ActionSpacing, nullptr, &Container);
		Container.VSplitLeft(ActionSize, &Action, &Container);

		const char *EmoticonActionIcon = Client.m_EmoticonIgnore ? FontIcon::COMMENT_SLASH : FontIcon::COMMENT;
		if(pUi->DoButton_FontIcon(&pPopupContext->m_EmoticonAction, EmoticonActionIcon, Client.m_EmoticonIgnore, &Action, BUTTONFLAG_LEFT, ActionCorners))
		{
			Client.m_EmoticonIgnore ^= 1;
		}
		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&pPopupContext->m_EmoticonAction, &Action, Client.m_EmoticonIgnore ? Localize("Unmute emoticons") : Localize("Mute emoticons"));

		// TClient(2026-11-01):第二行动作 —— 偷取皮肤 / 加入队伍
		View.HSplitTop(ItemSpacing * 2, nullptr, &View);
		View.HSplitTop(ActionSize, &Container, &View);
		Container.VSplitLeft(ActionSize, &Action, &Container);
		if(pUi->DoButton_FontIcon(&pPopupContext->m_StealSkinAction, FontIcon::BRUSH, false, &Action, BUTTONFLAG_LEFT, ActionCorners))
		{
			// 皮肤名走控制台(触发皮肤链刷新),自定义颜色直接写配置
			char aSkinCmd[MAX_SKIN_LENGTH + 32];
			str_format(aSkinCmd, sizeof(aSkinCmd), "player_skin \"%s\"", Client.m_aSkinName);
			pScoreboard->Console()->ExecuteLine(aSkinCmd, IConsole::CLIENT_ID_UNSPECIFIED);
			g_Config.m_ClPlayerUseCustomColor = Client.m_UseCustomColor;
			g_Config.m_ClPlayerColorBody = Client.m_ColorBody;
			g_Config.m_ClPlayerColorFeet = Client.m_ColorFeet;
			return CUi::POPUP_CLOSE_CURRENT;
		}
		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&pPopupContext->m_StealSkinAction, &Action, TCLocalize("Steal skin"));

		Container.VSplitLeft(ActionSpacing, nullptr, &Container);
		Container.VSplitLeft(ActionSize, &Action, &Container);
		if(pUi->DoButton_FontIcon(&pPopupContext->m_JoinTeamAction, FontIcon::ICON_USERS, false, &Action, BUTTONFLAG_LEFT, ActionCorners))
		{
			// DDNet 服务端命令:/team <队伍数字>(用户纠正:不是玩家 id,是他队伍数字)
			const int DDTeam = pScoreboard->GameClient()->m_Teams.Team(pPopupContext->m_ClientId);
			if(DDTeam > 0)
			{
				char aTeamCmd[32];
				str_format(aTeamCmd, sizeof(aTeamCmd), "say \"/team %d\"", DDTeam);
				pScoreboard->Console()->ExecuteLine(aTeamCmd, IConsole::CLIENT_ID_UNSPECIFIED);
				return CUi::POPUP_CLOSE_CURRENT;
			}
			// 对方没进队(0):发不出去,菜单留着让用户知道没生效
		}
		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&pPopupContext->m_JoinTeamAction, &Action, TCLocalize("Join team"));

		Container.VSplitLeft(ActionSpacing, nullptr, &Container);
		Container.VSplitLeft(ActionSize, &Action, &Container);
		const int InviterId = pScoreboard->GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		const int InviterTeam = pScoreboard->GameClient()->m_Teams.Team(InviterId);
		const bool CanInvite = pScoreboard->Client()->State() == IClient::STATE_ONLINE &&
				       InviterTeam > TEAM_FLOCK && InviterTeam < pScoreboard->GameClient()->m_Teams.TeamSuper();
		if(pUi->DoButton_FontIcon(&pPopupContext->m_InviteToTeamAction, FontIcon::USER, 0, &Action, BUTTONFLAG_LEFT, ActionCorners, CanInvite) && CanInvite)
		{
			char aInviteCommand[2 * MAX_NAME_LENGTH + 32];
			str_copy(aInviteCommand, "say /invite \"", sizeof(aInviteCommand));
			char *pDst = aInviteCommand + str_length(aInviteCommand);
			str_escape(&pDst, Client.m_aName, aInviteCommand + sizeof(aInviteCommand));
			str_append(aInviteCommand, "\"");
			pScoreboard->Console()->ExecuteLine(aInviteCommand, IConsole::CLIENT_ID_UNSPECIFIED);
			return CUi::POPUP_CLOSE_CURRENT;
		}
		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&pPopupContext->m_InviteToTeamAction, &Action, TCLocalize("Invite to your team"));
	}

	const float ButtonSize = 17.5f;
	View.HSplitTop(ItemSpacing * 2, nullptr, &View);
	View.HSplitTop(ButtonSize, &Container, &View);

	bool IsSpectating = pScoreboard->GameClient()->m_Snap.m_SpecInfo.m_Active && pScoreboard->GameClient()->m_Snap.m_SpecInfo.m_SpectatorId == pPopupContext->m_ClientId;
	ColorRGBA SpectateButtonColor = ColorRGBA(1.0f, 1.0f, 1.0f, (IsSpectating ? 0.25f : 0.5f) * pUi->ButtonColorMul(&pPopupContext->m_SpectateButton));
	CUIRect FoeButtonRect = Container;
	const bool ShowFoeButton = !pPopupContext->m_IsLocal;
	if(!pPopupContext->m_IsSpectating)
	{
		CUIRect SpecButtonRect = Container;
		if(ShowFoeButton)
		{
			SpecButtonRect.VSplitRight(24.0f, &SpecButtonRect, &FoeButtonRect);
			SpecButtonRect.VSplitRight(3.0f, &SpecButtonRect, nullptr);
		}
		if(pUi->DoButton_PopupMenu(&pPopupContext->m_SpectateButton, Localize("Spectate"), &SpecButtonRect, FontSize, TEXTALIGN_MC, 0.0f, false, true, SpectateButtonColor))
		{
			if(IsSpectating)
			{
				pScoreboard->GameClient()->m_Spectator.Spectate(SPEC_FREEVIEW);
				pScoreboard->Console()->ExecuteLine("say /spec", IConsole::CLIENT_ID_UNSPECIFIED);
			}
			else
			{
				if(pScoreboard->GameClient()->m_Snap.m_SpecInfo.m_Active)
				{
					pScoreboard->GameClient()->m_Spectator.Spectate(pPopupContext->m_ClientId);
				}
				else
				{
					// escape the name
					char aEscapedCommand[2 * MAX_NAME_LENGTH + 32];
					str_copy(aEscapedCommand, "say /spec \"");
					char *pDst = aEscapedCommand + str_length(aEscapedCommand);
					str_escape(&pDst, Client.m_aName, aEscapedCommand + sizeof(aEscapedCommand));
					str_append(aEscapedCommand, "\"");

					pScoreboard->Console()->ExecuteLine(aEscapedCommand, IConsole::CLIENT_ID_UNSPECIFIED);
				}
			}
		}
	}
	if(ShowFoeButton)
	{
		static CButtonContainer s_ScoreboardBlacklistAction;
		const ColorRGBA FoeBtnCol = Client.m_Foe ?
			ColorRGBA(0.96f, 0.27f, 0.24f, 0.85f * pUi->ButtonColorMul(&s_ScoreboardBlacklistAction)) :
			ColorRGBA(1.0f, 1.0f, 1.0f, 0.22f * pUi->ButtonColorMul(&s_ScoreboardBlacklistAction));
		if(pUi->DoButton_FontIcon(&s_ScoreboardBlacklistAction, FontIcon::SKULL, Client.m_Foe ? 1 : 0, &FoeButtonRect, BUTTONFLAG_LEFT, IGraphics::CORNER_ALL, true, FoeBtnCol))
		{
			if(Client.m_Foe)
				pScoreboard->GameClient()->Foes()->RemoveFriend(Client.m_aName, Client.m_aClan);
			else
				pScoreboard->GameClient()->Foes()->AddFriend(Client.m_aName, Client.m_aClan);
			Client.m_Foe = !Client.m_Foe;
		}
		pScoreboard->GameClient()->m_Tooltips.DoToolTip(&s_ScoreboardBlacklistAction, &FoeButtonRect,
			Client.m_Foe ? TCLocalize("Remove from blacklist") : TCLocalize("Add to blacklist (skull & mute chat)"));
	}

	return CUi::POPUP_KEEP_OPEN;
}

CUi::EPopupMenuFunctionResult CScoreboard::CMapTitlePopupContext::Render(void *pContext, CUIRect View, bool Active)
{
	CMapTitlePopupContext *pPopupContext = static_cast<CMapTitlePopupContext *>(pContext);
	CScoreboard *pScoreboard = pPopupContext->m_pScoreboard;

	pScoreboard->TextRender()->Text(View.x, View.y, pPopupContext->m_FontSize, pScoreboard->GameClient()->m_aMapDescription, View.w);

	return CUi::POPUP_KEEP_OPEN;
}
