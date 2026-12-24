/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <game/client/components/console.h>
#include <game/client/components/countryflags.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/localization.h>

#include <vector>

void CMenus::RenderSettingsPlayer(CUIRect MainView)
{
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	CUIRect TabBar, PlayerTab, DummyTab, ChangeInfo, QuickSearch;
	MainView.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(32.0f) : 20.0f, &TabBar, &MainView);
	TabBar.VSplitMid(&TabBar, &ChangeInfo, 20.f);
	if(LiquidGlass)
	{
		CUIRect SegPill = TabBar;
		SegPill.w = std::min(SegPill.w, TClientLiquidGlass::Px(220.0f));
		TClientLiquidGlass::DrawSegPill(Graphics(), SegPill);
		CUIRect Inner = SegPill;
		Inner.Margin(TClientLiquidGlass::Px(3.0f), &Inner);
		Inner.VSplitMid(&PlayerTab, &DummyTab);
		static TClientLiquidGlass::SLensAnimator s_PlayerDummyLens;
		bool Stretching = false;
		CUIRect TargetLens = m_Dummy ? DummyTab : PlayerTab;
		TargetLens.Margin(TClientLiquidGlass::Px(1.0f), &TargetLens);
		TClientLiquidGlass::DrawSegLens(Graphics(), s_PlayerDummyLens.Sample(m_Dummy ? 1 : 0, TargetLens, &Stretching), Stretching);

		static CButtonContainer s_PlayerTabButton, s_DummyTabButton;
		if(Ui()->DoButtonLogic(&s_PlayerTabButton, !m_Dummy, &PlayerTab, BUTTONFLAG_LEFT))
			m_Dummy = false;
		if(Ui()->DoButtonLogic(&s_DummyTabButton, m_Dummy, &DummyTab, BUTTONFLAG_LEFT))
			m_Dummy = true;
		TextRender()->TextColor(!m_Dummy ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
		Ui()->DoLabel(&PlayerTab, Localize("Player"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
		TextRender()->TextColor(m_Dummy ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
		Ui()->DoLabel(&DummyTab, Localize("Dummy"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		TabBar.VSplitMid(&PlayerTab, &DummyTab);

		static CButtonContainer s_PlayerTabButton;
		if(DoButton_MenuTab(&s_PlayerTabButton, Localize("Player"), !m_Dummy, &PlayerTab, IGraphics::CORNER_L, nullptr, nullptr, nullptr, nullptr, 4.0f))
		{
			m_Dummy = false;
		}

		static CButtonContainer s_DummyTabButton;
		if(DoButton_MenuTab(&s_DummyTabButton, Localize("Dummy"), m_Dummy, &DummyTab, IGraphics::CORNER_R, nullptr, nullptr, nullptr, nullptr, 4.0f))
		{
			m_Dummy = true;
		}
	}
		MainView.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f, nullptr, &MainView);

		if(Client()->State() == IClient::STATE_ONLINE &&
			GameClient()->m_aNextChangeInfo[m_Dummy] > Client()->GameTick(m_Dummy))
		{
			char aChangeInfo[128], aTimeLeft[32];
			str_format(aTimeLeft, sizeof(aTimeLeft), Localize("%ds left"), (GameClient()->m_aNextChangeInfo[m_Dummy] - Client()->GameTick(m_Dummy) + Client()->GameTickSpeed() - 1) / Client()->GameTickSpeed());
			str_format(aChangeInfo, sizeof(aChangeInfo), "%s: %s", Localize("Player info change cooldown"), aTimeLeft);
			Ui()->DoLabel(&ChangeInfo, aChangeInfo, LiquidGlass ? TClientLiquidGlass::Px(11.0f) : 10.f, TEXTALIGN_ML);
		}

		static CLineInput s_NameInput;
		static CLineInput s_ClanInput;

		int *pCountry;
		if(!m_Dummy)
		{
			pCountry = &g_Config.m_PlayerCountry;
			s_NameInput.SetBuffer(g_Config.m_PlayerName, sizeof(g_Config.m_PlayerName));
			s_NameInput.SetEmptyText(Client()->PlayerName());
			s_ClanInput.SetBuffer(g_Config.m_PlayerClan, sizeof(g_Config.m_PlayerClan));
		}
		else
		{
			pCountry = &g_Config.m_ClDummyCountry;
			s_NameInput.SetBuffer(g_Config.m_ClDummyName, sizeof(g_Config.m_ClDummyName));
			s_NameInput.SetEmptyText(Client()->DummyName());
			s_ClanInput.SetBuffer(g_Config.m_ClDummyClan, sizeof(g_Config.m_ClDummyClan));
		}

		// player name & clan
		const float FieldRowH = LiquidGlass ? TClientLiquidGlass::Px(28.0f) : 20.0f;
		const float FieldLabelW = LiquidGlass ? TClientLiquidGlass::Px(84.0f) : 80.0f;
		const float FieldBoxW = LiquidGlass ? TClientLiquidGlass::Px(220.0f) : 150.0f;
		const float FieldFont = LiquidGlass ? TClientLiquidGlass::Px(12.5f) : 14.0f;
		CUIRect Button, Label, ProfileArea;
		if(LiquidGlass)
		{
			const float PadX = TClientLiquidGlass::Px(12.0f);
			const float PadY = TClientLiquidGlass::Px(10.0f);
			MainView.HSplitTop(2.0f * FieldRowH + TClientLiquidGlass::Px(8.0f) + 2.0f * PadY, &ProfileArea, &MainView);
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), ProfileArea);
			ProfileArea.VMargin(PadX, &ProfileArea);
			ProfileArea.HMargin(PadY, &ProfileArea);
		}
		else
		{
			ProfileArea = MainView;
		}
		CUIRect &ProfileHost = LiquidGlass ? ProfileArea : MainView;

		ProfileHost.HSplitTop(FieldRowH, &Button, &ProfileHost);
		Button.VSplitLeft(FieldLabelW, &Label, &Button);
		Button.VSplitLeft(std::min(FieldBoxW, Button.w), &Button, nullptr);
		char aBuf[128];
		str_format(aBuf, sizeof(aBuf), "%s:", Localize("Name"));
		Ui()->DoLabel(&Label, aBuf, FieldFont, TEXTALIGN_ML);
		if(Ui()->DoEditBox(&s_NameInput, &Button, FieldFont))
		{
			SetNeedSendInfo();
		}

		// player clan
		ProfileHost.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(8.0f) : 5.0f, nullptr, &ProfileHost);
		ProfileHost.HSplitTop(FieldRowH, &Button, &ProfileHost);
		Button.VSplitLeft(FieldLabelW, &Label, &Button);
		Button.VSplitLeft(std::min(FieldBoxW, Button.w), &Button, nullptr);
		str_format(aBuf, sizeof(aBuf), "%s:", Localize("Clan"));
		Ui()->DoLabel(&Label, aBuf, FieldFont, TEXTALIGN_ML);
		if(Ui()->DoEditBox(&s_ClanInput, &Button, FieldFont))
		{
			SetNeedSendInfo();
		}

	// country flag selector
	static CLineInputBuffered<25> s_FlagFilterInput;

	class CCountryFlagEntry
	{
	public:
		const CCountryFlags::CCountryFlag *m_pFlag;
		std::optional<std::pair<int, int>> m_NameMatch;
	};
	std::vector<CCountryFlagEntry> vFilteredFlags;
	for(size_t i = 0; i < GameClient()->m_CountryFlags.Num(); ++i)
	{
		const CCountryFlags::CCountryFlag &Entry = GameClient()->m_CountryFlags.GetByIndex(i);
		if(!s_FlagFilterInput.IsEmpty())
		{
			const char *pNameMatchEnd;
			const char *pNameMatchStart = str_utf8_find_nocase(Entry.m_aCountryCodeString, s_FlagFilterInput.GetString(), &pNameMatchEnd);
			if(pNameMatchStart != nullptr)
			{
				vFilteredFlags.emplace_back(&Entry, std::make_pair<int, int>(pNameMatchStart - Entry.m_aCountryCodeString, pNameMatchEnd - pNameMatchStart));
			}
		}
		else
		{
			vFilteredFlags.emplace_back(&Entry, std::nullopt);
		}
	}

	MainView.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f, nullptr, &MainView);
	if(LiquidGlass)
	{
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), MainView);
		MainView.Margin(TClientLiquidGlass::Px(10.0f), &MainView);
	}
	MainView.HSplitBottom(LiquidGlass ? TClientLiquidGlass::Px(24.0f) : 20.0f, &MainView, &QuickSearch);
	MainView.HSplitBottom(LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 5.0f, &MainView, nullptr);
	QuickSearch.VSplitLeft(LiquidGlass ? TClientLiquidGlass::Px(220.0f) : 220.0f, &QuickSearch, nullptr);

	int OldSelected = -1;
	static CListBox s_ListBox;
	const float FlagCellH = LiquidGlass ? TClientLiquidGlass::Px(48.0f) : 48.0f;
	const int FlagsPerRow = LiquidGlass ? std::max(1, (int)(MainView.w / TClientLiquidGlass::Px(54.0f))) : std::max(1, (int)(MainView.w / 54.0f));
	s_ListBox.DoStart(FlagCellH, vFilteredFlags.size(), FlagsPerRow, 3, OldSelected, &MainView);

	for(size_t i = 0; i < vFilteredFlags.size(); i++)
	{
		const CCountryFlagEntry &Entry = vFilteredFlags[i];

		if(Entry.m_pFlag->m_CountryCode == *pCountry)
			OldSelected = i;

		const CListboxItem Item = s_ListBox.DoNextItem(&Entry.m_pFlag->m_CountryCode, OldSelected >= 0 && (size_t)OldSelected == i);
		if(!Item.m_Visible)
			continue;

		CUIRect FlagRect;
		Item.m_Rect.Margin(5.0f, &FlagRect);
		FlagRect.HSplitBottom(12.0f, &FlagRect, &Label);
		Label.HSplitTop(2.0f, nullptr, &Label);
		const float OldWidth = FlagRect.w;
		FlagRect.w = FlagRect.h * 2;
		FlagRect.x += (OldWidth - FlagRect.w) / 2.0f;
		GameClient()->m_CountryFlags.Render(Entry.m_pFlag->m_CountryCode, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), FlagRect.x, FlagRect.y, FlagRect.w, FlagRect.h);

		if(Entry.m_pFlag->m_Texture.IsValid() || Entry.m_pFlag->m_CountryCode == CountryCode::DEFAULT)
		{
			SLabelProperties Props;
			Props.m_MaxWidth = Label.w - 5.0f;
			if(Entry.m_NameMatch.has_value())
			{
				const auto [MatchStart, MatchLength] = Entry.m_NameMatch.value();
				Props.m_vColorSplits.emplace_back(MatchStart, MatchLength, ColorRGBA(0.4f, 0.4f, 1.0f, 1.0f));
			}
			Ui()->DoLabel(&Label, Entry.m_pFlag->m_aCountryCodeString, 10.0f, TEXTALIGN_MC, Props);
		}
	}

	const int NewSelected = s_ListBox.DoEnd();
	if(OldSelected != NewSelected)
	{
		*pCountry = vFilteredFlags[NewSelected].m_pFlag->m_CountryCode;
		SetNeedSendInfo();
	}

	if(GameClient()->m_CountryFlags.Num() > 0 && vFilteredFlags.empty())
	{
		CUIRect FilterLabel, ResetButton;
		MainView.HMargin((MainView.h - (16.0f + 18.0f + 8.0f)) / 2.0f, &FilterLabel);
		FilterLabel.HSplitTop(16.0f, &FilterLabel, &ResetButton);
		ResetButton.HSplitTop(8.0f, nullptr, &ResetButton);
		ResetButton.VMargin((ResetButton.w - 200.0f) / 2.0f, &ResetButton);
		Ui()->DoLabel(&FilterLabel, Localize("No country flags match your filter criteria"), 16.0f, TEXTALIGN_MC);
		static CButtonContainer s_ResetButton;
		if(DoButton_Menu(&s_ResetButton, Localize("Reset filter"), 0, &ResetButton))
		{
			s_FlagFilterInput.Clear();
		}
	}

	Ui()->DoEditBox_Search(&s_FlagFilterInput, &QuickSearch, 14.0f, !Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive());
}
