/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/countryflags.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

void CMenus::RenderLanguageSettings(CUIRect MainView)
{
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float CreditsFontSize = LiquidGlass ? TClientLiquidGlass::Px(12.5f) : 14.0f;
	const float CreditsMargin = LiquidGlass ? TClientLiquidGlass::Px(12.0f) : 10.0f;

	CUIRect List, CreditsScroll;
	MainView.HSplitBottom(4.0f * CreditsFontSize + 2.0f * CreditsMargin, &List, &CreditsScroll);
	List.HSplitBottom(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 5.0f, &List, nullptr);

	RenderLanguageSelection(List);

	if(LiquidGlass)
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), CreditsScroll);
	else
		CreditsScroll.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f), IGraphics::CORNER_ALL, 5.0f);

	static CScrollRegion s_CreditsScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = CreditsFontSize;
	s_CreditsScrollRegion.Begin(&CreditsScroll, &ScrollParams);

	CTextCursor Cursor;
	Cursor.m_FontSize = CreditsFontSize;
	Cursor.m_LineWidth = CreditsScroll.w - 2.0f * CreditsMargin;

	const unsigned OldRenderFlags = TextRender()->GetRenderFlags();
	TextRender()->SetRenderFlags(OldRenderFlags | TEXT_RENDER_FLAG_ONE_TIME_USE);
	STextContainerIndex CreditsTextContainer;
	TextRender()->CreateTextContainer(CreditsTextContainer, &Cursor, Localize("English translation by the DDNet Team", "Translation credits: Add your own name here when you update translations"));
	TextRender()->SetRenderFlags(OldRenderFlags);
	if(CreditsTextContainer.Valid())
	{
		CUIRect CreditsLabel;
		CreditsScroll.HSplitTop(TextRender()->GetBoundingBoxTextContainer(CreditsTextContainer).m_H + 2.0f * CreditsMargin, &CreditsLabel, &CreditsScroll);
		s_CreditsScrollRegion.AddRect(CreditsLabel);
		CreditsLabel.Margin(CreditsMargin, &CreditsLabel);
		TextRender()->RenderTextContainer(CreditsTextContainer,
			LiquidGlass ? ColorRGBA(0.886f, 0.910f, 0.949f, 0.78f) : TextRender()->DefaultTextColor(),
			LiquidGlass ? ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f) : TextRender()->DefaultTextOutlineColor(),
			CreditsLabel.x, CreditsLabel.y);
		TextRender()->DeleteTextContainer(CreditsTextContainer);
	}

	s_CreditsScrollRegion.End();
}

bool CMenus::RenderLanguageSelection(CUIRect MainView)
{
	static int s_SelectedLanguage = -2; // -2 = unloaded, -1 = unset
	static CListBox s_ListBox;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);

	if(s_SelectedLanguage == -2)
	{
		s_SelectedLanguage = -1;
		for(size_t i = 0; i < g_Localization.Languages().size(); i++)
		{
			if(str_comp(g_Localization.Languages()[i].m_Filename.c_str(), g_Config.m_ClLanguagefile) == 0)
			{
				s_SelectedLanguage = i;
				s_ListBox.ScrollToSelected();
				break;
			}
		}
	}

	const int OldSelected = s_SelectedLanguage;

	if(LiquidGlass)
	{
		using TClientLiquidGlass::Px;
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), MainView);
		MainView.HMargin(Px(4.0f), &MainView);
		MainView.VMargin(Px(6.0f), &MainView);
		s_ListBox.SetDrawDefaultHighlight(false);
		s_ListBox.DoStart(Px(34.0f), g_Localization.Languages().size(), 1, 3, s_SelectedLanguage, &MainView, false);
		const ColorRGBA AccentCol = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass);
		const size_t TotalLangs = g_Localization.Languages().size();

		for(size_t Idx = 0; Idx < TotalLangs; ++Idx)
		{
			const auto &Language = g_Localization.Languages()[Idx];
			const bool IsSelected = s_SelectedLanguage != -1 && !str_comp(g_Localization.Languages()[s_SelectedLanguage].m_Name.c_str(), Language.m_Name.c_str());
			const CListboxItem Item = s_ListBox.DoNextItem(&Language.m_Name, IsSelected);
			if(!Item.m_Visible)
				continue;

			CUIRect Row = Item.m_Rect;
			if(Item.m_Selected)
			{
				CUIRect Bg = Row;
				Bg.HMargin(Px(1.5f), &Bg);
				TClientLiquidGlass::DrawOutlinedPill(Graphics(), Bg, AccentCol.WithAlpha(0.20f), AccentCol.WithAlpha(0.50f), IGraphics::CORNER_ALL, Px(9.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			}
			else if(!Ui()->IsPopupOpen() && Ui()->MouseInside(&Row))
			{
				CUIRect Bg = Row;
				Bg.HMargin(Px(1.5f), &Bg);
				Bg.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.06f), IGraphics::CORNER_ALL, Px(9.0f));
			}
			if(Idx + 1 < TotalLangs)
				TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);

			CUIRect Inner = Row;
			Inner.VMargin(Px(10.0f), &Inner);
			CUIRect FlagRect, Label;
			Inner.VSplitLeft(Px(34.0f), &FlagRect, &Label);
			Label.VSplitLeft(Px(8.0f), nullptr, &Label);
			const float FlagH = Px(16.0f);
			const float FlagW = FlagH * 2.0f;
			GameClient()->m_CountryFlags.Render(Language.m_CountryCode, ColorRGBA(1.0f, 1.0f, 1.0f, 0.95f),
				FlagRect.x + (FlagRect.w - FlagW) * 0.5f, FlagRect.y + (FlagRect.h - FlagH) * 0.5f, FlagW, FlagH);

			TextRender()->TextColor(Item.m_Selected ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f) : ColorRGBA(0.94f, 0.96f, 0.99f, 0.88f));
			Ui()->DoLabel(&Label, Language.m_Name.c_str(), Px(13.0f), TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		s_SelectedLanguage = s_ListBox.DoEnd();
	}
	else
	{
		s_ListBox.SetDrawDefaultHighlight(true);
		s_ListBox.DoStart(24.0f, g_Localization.Languages().size(), 1, 3, s_SelectedLanguage, &MainView);

		for(const auto &Language : g_Localization.Languages())
		{
			const CListboxItem Item = s_ListBox.DoNextItem(&Language.m_Name, s_SelectedLanguage != -1 && !str_comp(g_Localization.Languages()[s_SelectedLanguage].m_Name.c_str(), Language.m_Name.c_str()));
			if(!Item.m_Visible)
				continue;

			CUIRect FlagRect, Label;
			Item.m_Rect.VSplitLeft(Item.m_Rect.h * 2.0f, &FlagRect, &Label);
			FlagRect.VMargin(6.0f, &FlagRect);
			FlagRect.HMargin(3.0f, &FlagRect);
			GameClient()->m_CountryFlags.Render(Language.m_CountryCode, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), FlagRect.x, FlagRect.y, FlagRect.w, FlagRect.h);

			Ui()->DoLabel(&Label, Language.m_Name.c_str(), 16.0f, TEXTALIGN_ML);
		}

		s_SelectedLanguage = s_ListBox.DoEnd();
	}

	if(OldSelected != s_SelectedLanguage)
	{
		str_copy(g_Config.m_ClLanguagefile, g_Localization.Languages()[s_SelectedLanguage].m_Filename.c_str());
		GameClient()->OnLanguageChange();
	}

	return s_ListBox.WasItemActivated();
}
