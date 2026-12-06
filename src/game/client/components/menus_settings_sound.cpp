/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <engine/font_icons.h>
#include <engine/shared/config.h>
#include <engine/sound.h>

#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/localization.h>

void CMenus::RenderSettingsSound(CUIRect MainView)
{
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		using TClientLiquidGlass::Px;
		static CScrollRegion s_SoundScroll;
		CScrollRegionParams ScrollParams;
		ScrollParams.m_ScrollUnit = Px(72.0f);
		ScrollParams.m_ScrollbarMargin = Px(4.0f);
		s_SoundScroll.Begin(&MainView, &ScrollParams);

		const float Gap = Px(12.0f);
		CUIRect LeftCol, RightCol;
		MainView.VSplitMid(&LeftCol, &RightCol, Gap);

		const float RowH = Px(34.0f);
		const float PadY = Px(4.0f);
		m_InIosGroupCard = true;

		auto BeginGroup = [&](CUIRect &Col, const char *pTitle, int Rows) -> CUIRect {
			CUIRect Head;
			Col.HSplitTop(Px(22.0f), &Head, &Col);
			if(s_SoundScroll.AddRect(Head))
			{
				Head.VSplitLeft(Px(4.0f), nullptr, &Head);
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
				Ui()->DoLabel(&Head, pTitle, Px(11.0f), TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
			CUIRect Card;
			Col.HSplitTop(Rows * RowH + 2.0f * PadY, &Card, &Col);
			Col.HSplitTop(Px(10.0f), nullptr, &Col);
			if(s_SoundScroll.AddRect(Card))
				TClientLiquidGlass::DrawIosGroupCard(Graphics(), Card);
			Card.HMargin(PadY, &Card);
			return Card;
		};

		auto DoToggle = [&](CUIRect &Card, int *pVar, const char *pText, bool Sep, bool UpdateMusic = false) {
			CUIRect RowR;
			Card.HSplitTop(RowH, &RowR, &Card);
			if(s_SoundScroll.RectClipped(RowR))
				return;
			DrawIosSettingsRowFrame(pVar, RowR, nullptr, nullptr, Sep);
			CUIRect Inner = RowR;
			Inner.VMargin(Px(14.0f), &Inner);
			if(DoButton_CheckBox_Common(pVar, pText, *pVar ? "X" : "", &Inner, BUTTONFLAG_LEFT))
			{
				*pVar ^= 1;
				if(UpdateMusic)
					UpdateMusicState();
			}
		};

		auto DoVolSlider = [&](CUIRect &Card, int *pVar, const char *pText, bool Sep) {
			CUIRect RowR;
			Card.HSplitTop(RowH, &RowR, &Card);
			if(s_SoundScroll.RectClipped(RowR))
				return;
			DrawIosSettingsRowFrame(pVar, RowR, nullptr, nullptr, Sep);
			CUIRect Inner = RowR;
			Inner.VMargin(Px(14.0f), &Inner);
			Ui()->DoScrollbarOption(pVar, pVar, &Inner, pText, 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
		};

		CUIRect SwitchCard = BeginGroup(LeftCol, Localize("Sound"), g_Config.m_SndEnable ? 9 : 1);
		DoToggle(SwitchCard, &g_Config.m_SndEnable, Localize("Use sounds"), g_Config.m_SndEnable != 0, true);
		m_NeedRestartSound = g_Config.m_SndEnable && !Sound()->IsSoundEnabled();

		if(g_Config.m_SndEnable)
		{
			DoToggle(SwitchCard, &g_Config.m_SndMusic, Localize("Play background music"), true, true);
			DoToggle(SwitchCard, &g_Config.m_SndNonactiveMute, Localize("Mute when not active"), true);
			DoToggle(SwitchCard, &g_Config.m_SndGame, Localize("Enable game sounds"), true);
			DoToggle(SwitchCard, &g_Config.m_SndGun, Localize("Enable gun sound"), true);
			DoToggle(SwitchCard, &g_Config.m_SndLongPain, Localize("Enable long pain sound (used when shooting in freeze)"), true);
			DoToggle(SwitchCard, &g_Config.m_SndServerMessage, Localize("Enable server message sound"), true);
			DoToggle(SwitchCard, &g_Config.m_SndChat, Localize("Enable regular chat sound"), true);
			DoToggle(SwitchCard, &g_Config.m_SndTeamChat, Localize("Enable team chat sound"), false);

			CUIRect AlertCard = BeginGroup(RightCol, TCLocalize("Chat & Alerts"), 1);
			DoToggle(AlertCard, &g_Config.m_SndHighlight, Localize("Enable highlighted chat sound"), false);

			CUIRect VolCard = BeginGroup(RightCol, TCLocalize("Volume Mixer"), 5);
			DoVolSlider(VolCard, &g_Config.m_SndVolume, Localize("Sound volume"), true);
			DoVolSlider(VolCard, &g_Config.m_SndGameVolume, Localize("Game sound volume"), true);
			DoVolSlider(VolCard, &g_Config.m_SndChatVolume, Localize("Chat sound volume"), true);
			DoVolSlider(VolCard, &g_Config.m_SndMapVolume, Localize("Map sound volume"), true);
			DoVolSlider(VolCard, &g_Config.m_SndBackgroundMusicVolume, Localize("Background music volume"), false);
		}

		m_InIosGroupCard = false;
		s_SoundScroll.End();
		return;
	}

	CUIRect Button;
	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndEnable, Localize("Use sounds"), g_Config.m_SndEnable, &Button))
	{
		g_Config.m_SndEnable ^= 1;
		UpdateMusicState();
	}

	m_NeedRestartSound = g_Config.m_SndEnable && !Sound()->IsSoundEnabled();

	if(!g_Config.m_SndEnable)
		return;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndMusic, Localize("Play background music"), g_Config.m_SndMusic, &Button))
	{
		g_Config.m_SndMusic ^= 1;
		UpdateMusicState();
	}

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndNonactiveMute, Localize("Mute when not active"), g_Config.m_SndNonactiveMute, &Button))
		g_Config.m_SndNonactiveMute ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndGame, Localize("Enable game sounds"), g_Config.m_SndGame, &Button))
		g_Config.m_SndGame ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndGun, Localize("Enable gun sound"), g_Config.m_SndGun, &Button))
		g_Config.m_SndGun ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndLongPain, Localize("Enable long pain sound (used when shooting in freeze)"), g_Config.m_SndLongPain, &Button))
		g_Config.m_SndLongPain ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndServerMessage, Localize("Enable server message sound"), g_Config.m_SndServerMessage, &Button))
		g_Config.m_SndServerMessage ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndChat, Localize("Enable regular chat sound"), g_Config.m_SndChat, &Button))
		g_Config.m_SndChat ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndTeamChat, Localize("Enable team chat sound"), g_Config.m_SndTeamChat, &Button))
		g_Config.m_SndTeamChat ^= 1;

	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndHighlight, Localize("Enable highlighted chat sound"), g_Config.m_SndHighlight, &Button))
		g_Config.m_SndHighlight ^= 1;

	// volume slider
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SndVolume, &g_Config.m_SndVolume, &Button, Localize("Sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
	}

	// volume slider game sounds
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SndGameVolume, &g_Config.m_SndGameVolume, &Button, Localize("Game sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
	}

	// volume slider gui sounds
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SndChatVolume, &g_Config.m_SndChatVolume, &Button, Localize("Chat sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
	}

	// volume slider map sounds
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SndMapVolume, &g_Config.m_SndMapVolume, &Button, Localize("Map sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
	}

	// volume slider background music
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SndBackgroundMusicVolume, &g_Config.m_SndBackgroundMusicVolume, &Button, Localize("Background music volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
	}
}
