/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/dbg.h>
#include <base/math.h>
#include <base/str.h>

#include <unordered_map>
#include <vector>

#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <game/client/components/menu_background.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tclient/settings_search.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>

bool g_TClientResetIngameQuickSettings = true;

void CMenus::SetNeedSendInfo()
{
	if(m_Dummy)
		m_NeedSendDummyinfo = true;
	else
		m_NeedSendinfo = true;
}

int CMenus::SettingsSearchSubTab() const
{
	switch(g_Config.m_UiSettingsPage)
	{
	case SETTINGS_PLAYER: return m_Dummy ? 1 : 0;
	case SETTINGS_TEE: return (m_Dummy ? 4 : 0) + (Client()->IsSixup() ? (m_CustomSkinMenu ? 3 : 2) : 0);
	case SETTINGS_APPEARANCE: return m_SettingsAppearanceSubTab;
	case SETTINGS_ASSETS: return m_SettingsAssetsSubTab;
	case SETTINGS_TCLIENT: return m_SettingsTClientSubTab;
	case SETTINGS_ME: return m_SettingsMeSubTab;
	default: return -1;
	}
}

void CMenus::StartSettingsSearchReveal(const TClientSettingsSearch::SEntry *pEntry)
{
	m_SettingsSearchReveal.Start(pEntry, Client()->LocalTime());
	m_SettingsSearchRevealSubTab = SettingsSearchSubTab();
}

void CMenus::CancelSettingsSearchReveal()
{
	m_SettingsSearchReveal.Cancel();
	Ui()->SetLabelObserver(nullptr, nullptr);
}

void CMenus::BeginSettingsSearchReveal(const CUIRect &View)
{
	Ui()->SetLabelObserver(nullptr, nullptr);
	m_SettingsSearchContentRect = View;
	m_SettingsSearchLabelSeen = false;
	if(!m_SettingsSearchReveal.Active(Client()->LocalTime()))
		return;
	if(g_Config.m_UiSettingsPage != m_SettingsSearchReveal.m_pEntry->m_Page || SettingsSearchSubTab() != m_SettingsSearchRevealSubTab)
	{
		CancelSettingsSearchReveal();
		return;
	}
	Ui()->SetLabelObserver([](void *pContext, const CUIRect &Rect, const char *pText) {
		static_cast<CMenus *>(pContext)->ObserveSettingsSearchLabel(Rect, pText);
	}, this);
}

void CMenus::EndSettingsSearchReveal()
{
	Ui()->SetLabelObserver(nullptr, nullptr);
	if(m_SettingsSearchReveal.m_pEntry &&
		(g_Config.m_UiSettingsPage != m_SettingsSearchReveal.m_pEntry->m_Page || SettingsSearchSubTab() != m_SettingsSearchRevealSubTab))
		CancelSettingsSearchReveal();
}

void CMenus::ObserveSettingsSearchLabel(const CUIRect &Rect, const char *pText)
{
	const float Now = Client()->LocalTime();
	if(!m_SettingsSearchReveal.Active(Now))
		return;
	if(g_Config.m_UiSettingsPage != m_SettingsSearchReveal.m_pEntry->m_Page || SettingsSearchSubTab() != m_SettingsSearchRevealSubTab)
	{
		CancelSettingsSearchReveal();
		return;
	}
	if(m_SettingsSearchLabelSeen || Rect.w <= 0.0f || Rect.h <= 0.0f || !m_SettingsSearchReveal.Matches(pText, Localize))
		return;
	m_SettingsSearchLabelSeen = true;
	const CUIRect &Clip = Ui()->IsClipped() ? *Ui()->ClipArea() : m_SettingsSearchContentRect;
	const bool Visible = Rect.x >= Clip.x && Rect.x + std::min(Rect.w, Clip.w) <= Clip.x + Clip.w &&
		Rect.y >= Clip.y && Rect.y + std::min(Rect.h, Clip.h) <= Clip.y + Clip.h;
	CUIRect Outline;
	Rect.VMargin(-TClientLiquidGlass::Px(4.0f), &Outline);
	Outline.HMargin(-TClientLiquidGlass::Px(2.0f), &Outline);
	CScrollRegion *pScrollRegion = Ui()->CurrentScrollRegion();
	if(m_SettingsSearchReveal.Observe(Visible, pScrollRegion != nullptr, Now))
		pScrollRegion->ScrollToRect(Outline);
	if(Visible && m_SettingsSearchReveal.m_HighlightStarted >= 0.0f)
	{
		const float Fade = std::clamp((Now - m_SettingsSearchReveal.m_HighlightStarted - 0.9f) / 0.16f, 0.0f, 1.0f);
		const ColorRGBA Color = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(1.0f - TClientLiquidGlass::EvaluateCurve(TClientLiquidGlass::ECurve::SPRING_SMOOTH, Fade));
		// First/last rows can exhaust the scroll range; keep the entire ring inside the clip.
		const float Right = std::min(Outline.x + Outline.w, Clip.x + Clip.w);
		const float Bottom = std::min(Outline.y + Outline.h, Clip.y + Clip.h);
		Outline.x = std::max(Outline.x, Clip.x);
		Outline.y = std::max(Outline.y, Clip.y);
		Outline.w = Right - Outline.x;
		Outline.h = Bottom - Outline.y;
		TClientLiquidGlass::DrawRoundedBorder(Graphics(), Outline, Color, Color, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(6.0f), TClientLiquidGlass::Px(1.0f));
	}
}

void CMenus::DoSettingsGroupTitle(const CUIRect &Rect, const char *pTitle, float IngameFontCss)
{
	const bool OutOfGame = TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	SLabelProperties Props;
	if(OutOfGame)
	{
		Props.m_MaxWidth = Rect.w;
		Props.m_MinimumFontSize = TClientLiquidGlass::Px(13.0f);
		Props.m_EllipsisAtEnd = true;
	}
	TextRender()->TextColor(OutOfGame ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
	Ui()->DoLabel(&Rect, pTitle, TClientLiquidGlass::Px(OutOfGame ? 15.0f : IngameFontCss), TEXTALIGN_ML, Props);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}

void CMenus::RenderSettings(CUIRect MainView)
{
	CUIRect Button, TabBar, RestartBar;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	static bool s_IngameQuickSettingsActive = true;
	static int s_IngameQuickSubTab = 0;
	if(IngameGlass && g_TClientResetIngameQuickSettings)
	{
		s_IngameQuickSettingsActive = true;
		g_TClientResetIngameQuickSettings = false;
	}
	const char *apTabs[SETTINGS_LENGTH] = {
		Localize("Language"),
		Localize("General"),
		Localize("Player"),
		Client()->IsSixup() ? "Tee 0.7" : Localize("Tee"),
		Localize("Appearance"),
		Localize("Controls"),
		Localize("Graphics"),
		Localize("Sound"),
		Localize("DDNet"),
		Localize("Assets"),
		TCLocalize("TClient"), // TClient
		Localize("Profiles"), // TClient
		Localize("Configs"), // TClient
		"ME",
		Localize("Credits")};
	static CButtonContainer s_aTabButtons[SETTINGS_LENGTH];
	static constexpr int s_aTabOrder[SETTINGS_LENGTH] = {
		SETTINGS_LANGUAGE, SETTINGS_GENERAL, SETTINGS_PLAYER, SETTINGS_TEE,
		SETTINGS_APPEARANCE, SETTINGS_CONTROLS, SETTINGS_GRAPHICS, SETTINGS_SOUND,
		SETTINGS_DDNET, SETTINGS_ASSETS, SETTINGS_TCLIENT, SETTINGS_ME,
		SETTINGS_PROFILES, SETTINGS_CONFIGS, SETTINGS_CREDITS};

	if(LiquidGlass)
	{
		// 局外使用实心通透面板，局内使用烟熏半透浮层面板以实时观察背后地图变化。
		if(IngameGlass)
			TClientLiquidGlass::DrawIngameSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(26.0f));
		else
			TClientLiquidGlass::DrawSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(28.0f));
		MainView.Margin(TClientLiquidGlass::Px(12.0f), &MainView);
		CUIRect Sidebar;
		const float SidebarWidth = std::min(TClientLiquidGlass::Px(IngameGlass ? 210.0f : 236.0f), MainView.w * 0.31f);
		MainView.VSplitLeft(SidebarWidth, &Sidebar, &MainView);
		MainView.VSplitLeft(TClientLiquidGlass::Px(12.0f), nullptr, &MainView);
		if(IngameGlass)
			TClientLiquidGlass::DrawIngameSurface(Graphics(), Sidebar, TClientLiquidGlass::ESurface::PANEL_DEEP, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(18.0f));
		else
			TClientLiquidGlass::DrawSurface(Graphics(), Sidebar, TClientLiquidGlass::ESurface::PANEL_DEEP, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(18.0f));
		Sidebar.Margin(TClientLiquidGlass::Px(10.0f), &Sidebar);

		CUIRect SearchBox;
		Sidebar.HSplitTop(TClientLiquidGlass::Px(32.0f), &SearchBox, &Sidebar);
		Sidebar.HSplitTop(TClientLiquidGlass::Px(10.0f), nullptr, &Sidebar);
		Ui()->DoEditBox_Search(&m_SettingsSearchInput, &SearchBox, TClientLiquidGlass::Px(12.5f), !Ui()->IsPopupOpen());

		// 15 个分类放不进一屏，侧栏必须能滚动，否则后几项会画到面板外面。
		CScrollRegionParams TabScrollParams;
		TabScrollParams.m_ScrollUnit = TClientLiquidGlass::Px(90.0f);
		TabScrollParams.m_ScrollbarMargin = TClientLiquidGlass::Px(4.0f);
		m_SettingsTabScrollRegion.Begin(&Sidebar, &TabScrollParams);

			char aSearchQuery[sizeof(m_aSettingsSearchCachedQuery)];
			str_copy(aSearchQuery, str_utf8_skip_whitespaces(m_SettingsSearchInput.GetString()));
			str_utf8_trim_right(aSearchQuery);
			const char *pSearchQuery = aSearchQuery;
			const bool HasSearchQuery = pSearchQuery[0] != '\0';
		const bool Sixup = Client()->IsSixup();
		static bool s_CachedSixup = false;
		if(s_CachedSixup != Sixup || str_comp(m_aSettingsSearchCachedQuery, pSearchQuery) != 0 || str_comp(m_aSettingsSearchCachedLanguage, g_Config.m_ClLanguagefile) != 0)
		{
				CancelSettingsSearchReveal();
				s_CachedSixup = Sixup;

			str_copy(m_aSettingsSearchCachedQuery, pSearchQuery);
			str_copy(m_aSettingsSearchCachedLanguage, g_Config.m_ClLanguagefile);
			for(int SettingsIndex = 0; SettingsIndex < SETTINGS_LENGTH; ++SettingsIndex)
			{
				if(!HasSearchQuery)
				{
					m_aSettingsSearchMatchCounts[SettingsIndex] = 0;
					m_aSettingsSearchBestSubTabs[SettingsIndex] = -1;
				}
				else
				{
					int BestSubTab = -1;
					int MatchCount = TClientSettingsSearch::CountPageMatches(SettingsIndex, pSearchQuery, Localize, &BestSubTab, Sixup);
					if(TClientSettingsSearch::TextMatches(pSearchQuery, apTabs[SettingsIndex]))
						++MatchCount;
					m_aSettingsSearchMatchCounts[SettingsIndex] = MatchCount;
					m_aSettingsSearchBestSubTabs[SettingsIndex] = BestSubTab;
				}
			}
		}

		static constexpr int s_aSettingsOrder[SETTINGS_LENGTH] = {
			SETTINGS_LANGUAGE,
			SETTINGS_GENERAL,
			SETTINGS_PLAYER,
			SETTINGS_TEE,
			SETTINGS_APPEARANCE,
			SETTINGS_CONTROLS,
			SETTINGS_GRAPHICS,
			SETTINGS_SOUND,
			SETTINGS_DDNET,
			SETTINGS_ASSETS,
			SETTINGS_TCLIENT,
			SETTINGS_ME,
			SETTINGS_PROFILES,
			SETTINGS_CONFIGS,
			SETTINGS_CREDITS,
		};

		auto OrderSliceHasVisibleItems = [&](int StartOrder, int EndOrder) {
			if(!HasSearchQuery)
				return true;
			for(int OrderIndex = StartOrder; OrderIndex < EndOrder; ++OrderIndex)
			{
				if(m_aSettingsSearchMatchCounts[s_aSettingsOrder[OrderIndex]] > 0)
					return true;
			}
			return false;
		};

		// 原稿 nav-leaf：每项左侧一枚彩色圆角图标徽标，选中项用强调色淡底。
		static const ColorRGBA s_aNavBadgeColors[SETTINGS_LENGTH] = {
			ColorRGBA(0.290f, 0.565f, 0.886f, 1.0f), // Language
			ColorRGBA(0.204f, 0.780f, 0.349f, 1.0f), // General
			ColorRGBA(0.706f, 0.400f, 0.898f, 1.0f), // Player
			ColorRGBA(0.949f, 0.420f, 0.686f, 1.0f), // Tee
			ColorRGBA(1.000f, 0.584f, 0.196f, 1.0f), // Appearance
			ColorRGBA(0.318f, 0.690f, 0.929f, 1.0f), // Controls
			ColorRGBA(0.365f, 0.478f, 0.898f, 1.0f), // Graphics
			ColorRGBA(0.949f, 0.310f, 0.365f, 1.0f), // Sound
			ColorRGBA(0.204f, 0.780f, 0.520f, 1.0f), // DDNet
			ColorRGBA(0.960f, 0.729f, 0.250f, 1.0f), // Assets
			ColorRGBA(1.000f, 0.420f, 0.341f, 1.0f), // TClient
			ColorRGBA(0.541f, 0.616f, 0.949f, 1.0f), // Profiles
			ColorRGBA(0.541f, 0.616f, 0.949f, 1.0f), // Configs
			ColorRGBA(1.000f, 0.420f, 0.341f, 1.0f), // ME
			ColorRGBA(0.600f, 0.640f, 0.700f, 1.0f), // Credits
		};
		static const char *s_apNavBadgeGlyphs[SETTINGS_LENGTH] = {
			FontIcon::EARTH_AMERICAS, FontIcon::GEAR, FontIcon::USER, FontIcon::PENCIL,
			FontIcon::BRUSH, FontIcon::KEYBOARD, FontIcon::MAP, FontIcon::PLAY,
			FontIcon::NETWORK_WIRED, FontIcon::FOLDER_OPEN, FontIcon::STAR, FontIcon::FOLDER,
			FontIcon::FOLDER_TREE, FontIcon::HEART, FontIcon::INFO,
		};

				// 分组标题也要登记给滚动区域，否则内容总高度算不准。
				bool HasRenderedGroup = false;
				const auto DoGroupTitle = [&](const char *pLabel) {
					if(HasRenderedGroup)
					{
						CUIRect GapRect;
						Sidebar.HSplitTop(TClientLiquidGlass::Px(8.0f), &GapRect, &Sidebar);
						m_SettingsTabScrollRegion.AddRect(GapRect);
					}
					HasRenderedGroup = true;
					Sidebar.HSplitTop(TClientLiquidGlass::Px(18.0f), &Button, &Sidebar);
					if(!m_SettingsTabScrollRegion.AddRect(Button))
						return;
					SLabelProperties Props;
					if(!IngameGlass)
					{
						Props.m_MaxWidth = Button.w;
						Props.m_MinimumFontSize = TClientLiquidGlass::Px(11.0f);
						Props.m_EllipsisAtEnd = true;
					}
					TextRender()->TextColor(IngameGlass ? ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
					Ui()->DoLabel(&Button, pLabel, TClientLiquidGlass::Px(IngameGlass ? 11.0f : 12.5f), TEXTALIGN_ML, Props);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				};

					int VisiblePages = 0;
					if(IngameGlass)
					{
						const char *pQuickLabel = TCLocalize("Quick settings");
						const bool QuickVisible = !HasSearchQuery ||
							TClientSettingsSearch::TextMatches(pSearchQuery, pQuickLabel) ||
							TClientSettingsSearch::TextMatches(pSearchQuery, TCLocalize("In-game quick settings"));
						if(QuickVisible)
						{
							DoGroupTitle(TCLocalize("In-game"));
							++VisiblePages;
							const float RowHeight = TClientLiquidGlass::Px(30.0f);
							CUIRect RowSlot;
							Sidebar.HSplitTop(RowHeight + TClientLiquidGlass::Px(2.0f), &RowSlot, &Sidebar);
							RowSlot.HSplitTop(RowHeight, &Button, nullptr);
							if(m_SettingsTabScrollRegion.AddRect(RowSlot))
							{
								static CButtonContainer s_QuickTabButton;
								const bool RowSelected = s_IngameQuickSettingsActive;
								const bool RowHot = Ui()->HotItem() == &s_QuickTabButton;
								if(Ui()->DoButtonLogic(&s_QuickTabButton, RowSelected, &Button, BUTTONFLAG_LEFT))
									s_IngameQuickSettingsActive = true;

								const float OuterRounding = TClientLiquidGlass::Px(13.0f);
								if(RowSelected)
									Button.Draw(TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.22f), IGraphics::CORNER_ALL, OuterRounding);
								else if(RowHot)
									Button.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f), IGraphics::CORNER_ALL, OuterRounding);

								CUIRect RowInner = Button;
								RowInner.Margin(TClientLiquidGlass::Px(5.0f), &RowInner);
								CUIRect Badge, RowLabel;
								const float BadgeSide = std::min(RowInner.h, TClientLiquidGlass::Px(22.0f));
								RowInner.VSplitLeft(BadgeSide, &Badge, &RowLabel);
								RowLabel.VSplitLeft(TClientLiquidGlass::Px(9.0f), nullptr, &RowLabel);
								Badge.w = BadgeSide;
								Badge.h = BadgeSide;
								Badge.y = Button.y + (Button.h - BadgeSide) / 2.0f;
								TClientLiquidGlass::DrawIosRowBadge(Badge, TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass));
								TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
								TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
								TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
								Ui()->DoLabel(&Badge, FontIcon::LAYER_GROUP, BadgeSide * 0.56f, TEXTALIGN_MC);
								TextRender()->TextColor(TextRender()->DefaultTextColor());
								TextRender()->SetRenderFlags(0);
								TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
								TextRender()->TextColor(RowSelected ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.82f));
								Ui()->DoLabel(&RowLabel, pQuickLabel, TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
								TextRender()->TextColor(TextRender()->DefaultTextColor());
							}
						}
					}

					for(int OrderIndex = 0; OrderIndex < SETTINGS_LENGTH; ++OrderIndex)
					{
						const int SettingsIndex = s_aSettingsOrder[OrderIndex];
						if(OrderIndex == 0 && OrderSliceHasVisibleItems(0, 10))
							DoGroupTitle(TCLocalize("Basic · DDNet"));
						else if(OrderIndex == 10 && OrderSliceHasVisibleItems(10, SETTINGS_LENGTH))
							DoGroupTitle(TCLocalize("Extensions · TClient"));

						if(HasSearchQuery && m_aSettingsSearchMatchCounts[SettingsIndex] <= 0)
							continue;

						++VisiblePages;
						const float RowHeight = TClientLiquidGlass::Px(30.0f);
						CUIRect RowSlot;
						Sidebar.HSplitTop(RowHeight + TClientLiquidGlass::Px(2.0f), &RowSlot, &Sidebar);
						RowSlot.HSplitTop(RowHeight, &Button, nullptr);
						if(!m_SettingsTabScrollRegion.AddRect(RowSlot))
							continue;
				const bool RowSelected = !(IngameGlass && s_IngameQuickSettingsActive) && g_Config.m_UiSettingsPage == SettingsIndex;
				const bool RowHot = Ui()->HotItem() == &s_aTabButtons[SettingsIndex];
				if(Ui()->DoButtonLogic(&s_aTabButtons[SettingsIndex], RowSelected, &Button, BUTTONFLAG_LEFT))
				{
					s_IngameQuickSettingsActive = false;
					g_Config.m_UiSettingsPage = SettingsIndex;
				const int BestSubTab = m_aSettingsSearchBestSubTabs[SettingsIndex];
				if(HasSearchQuery && BestSubTab >= 0)
				{
					if(SettingsIndex == SETTINGS_PLAYER)
						m_Dummy = BestSubTab == 1;
					else if(SettingsIndex == SETTINGS_TEE)
					{
						if(BestSubTab <= 1)
							m_Dummy = BestSubTab == 1;
						else if(Sixup)
							m_CustomSkinMenu = BestSubTab == 3;
					}
					else if(SettingsIndex == SETTINGS_APPEARANCE)
						m_SettingsAppearanceSubTab = BestSubTab;
					else if(SettingsIndex == SETTINGS_ASSETS)
						m_SettingsAssetsSubTab = BestSubTab;
					else if(SettingsIndex == SETTINGS_TCLIENT)
						m_SettingsTClientSubTab = BestSubTab;
					else if(SettingsIndex == SETTINGS_ME)
						m_SettingsMeSubTab = BestSubTab;
				}
				const TClientSettingsSearch::SEntry *pTarget = nullptr;
				if(HasSearchQuery)
					TClientSettingsSearch::CountPageMatches(SettingsIndex, pSearchQuery, Localize, nullptr, Sixup, &pTarget);
				StartSettingsSearchReveal(pTarget);
			}
			const float OuterRounding = TClientLiquidGlass::Px(13.0f);
			if(RowSelected)
				Button.Draw(TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.20f), IGraphics::CORNER_ALL, OuterRounding);
			else if(RowHot)
				Button.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f), IGraphics::CORNER_ALL, OuterRounding);

			CUIRect RowInner = Button;
			RowInner.Margin(TClientLiquidGlass::Px(5.0f), &RowInner);
			// 注意 VSplitLeft 语义：它把 *this 变成左侧那块。所以缩进必须再切 RowLabel 本身，
			// 不能第二次切 RowInner，否则文字会被挤到图标位置上重叠。
			CUIRect Badge, RowLabel;
			const float BadgeSide = std::min(RowInner.h, TClientLiquidGlass::Px(22.0f));
			RowInner.VSplitLeft(BadgeSide, &Badge, &RowLabel);
			RowLabel.VSplitLeft(TClientLiquidGlass::Px(9.0f), nullptr, &RowLabel);
				Badge.w = BadgeSide;
				Badge.h = BadgeSide;
				Badge.y = Button.y + (Button.h - BadgeSide) / 2.0f;
				TClientLiquidGlass::DrawIosRowBadge(Badge, s_aNavBadgeColors[SettingsIndex]);
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&Badge, s_apNavBadgeGlyphs[SettingsIndex], BadgeSide * 0.58f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
				if(HasSearchQuery)
				{
					CUIRect CountRect;
					RowLabel.VSplitRight(TClientLiquidGlass::Px(26.0f), &RowLabel, &CountRect);
					CountRect.VSplitRight(TClientLiquidGlass::Px(4.0f), &CountRect, nullptr);
					char aCount[16];
					str_format(aCount, sizeof(aCount), "%d", m_aSettingsSearchMatchCounts[SettingsIndex]);
					TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
					Ui()->DoLabel(&CountRect, aCount, TClientLiquidGlass::Px(10.0f), TEXTALIGN_MR);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				SLabelProperties RowProps;
				RowProps.m_MaxWidth = RowLabel.w;
				RowProps.m_EllipsisAtEnd = true;
				TextRender()->TextColor(RowSelected ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
				Ui()->DoLabel(&RowLabel, apTabs[SettingsIndex], TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML, RowProps);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		if(HasSearchQuery && VisiblePages == 0)
		{
			Sidebar.HSplitTop(TClientLiquidGlass::Px(28.0f), &Button, &Sidebar);
			m_SettingsTabScrollRegion.AddRect(Button);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
			Ui()->DoLabel(&Button, TCLocalize("No matching settings"), TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

			m_SettingsTabScrollRegion.End();

				// 规范 §5.18 & §7.3：粘性标题头（大标题 24px + 右侧子页签分段胶囊），
				// 并按当前页签渲染对应内容面板。
				CUIRect Header;
				MainView.HSplitTop(TClientLiquidGlass::Px(46.0f), &Header, &MainView);
				{
					CUIRect HeaderTitle = Header;
					if(IngameGlass && s_IngameQuickSettingsActive)
					{
						CUIRect SegRect;
						const float SegW = std::min(TClientLiquidGlass::Px(416.0f), Header.w * 0.56f);
						Header.VSplitRight(SegW, &HeaderTitle, &SegRect);
						HeaderTitle.VSplitRight(TClientLiquidGlass::Px(8.0f), &HeaderTitle, nullptr);
						SegRect.HMargin(TClientLiquidGlass::Px(6.0f), &SegRect);
						TClientLiquidGlass::DrawSegPill(Graphics(), SegRect);
						CUIRect Inner = SegRect;
						Inner.Margin(TClientLiquidGlass::Px(3.0f), &Inner);
						const char *apQuickTabs[4] = {
							TCLocalize("HUD & Display"),
							TCLocalize("Fast Input"),
							TCLocalize("Material & Chat"),
							TCLocalize("Audio & Alerts")};
						static CButtonContainer s_aQuickSubTabs[4];
						CUIRect aTabR[4];
						const float W = Inner.w / 4.0f;
						for(int i = 0; i < 4; ++i)
							Inner.VSplitLeft(W, &aTabR[i], &Inner);
						s_IngameQuickSubTab = std::clamp(s_IngameQuickSubTab, 0, 3);
						{
							CUIRect TargetLens = aTabR[s_IngameQuickSubTab];
							TargetLens.Margin(TClientLiquidGlass::Px(1.0f), &TargetLens);
							static TClientLiquidGlass::SLensAnimator s_QuickSubLens;
							bool Stretching = false;
							const CUIRect Lens = s_QuickSubLens.Sample(s_IngameQuickSubTab, TargetLens, &Stretching);
							TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
						}
						for(int i = 0; i < 4; ++i)
						{
							const bool Sel = s_IngameQuickSubTab == i;
							if(Ui()->DoButtonLogic(&s_aQuickSubTabs[i], Sel, &aTabR[i], BUTTONFLAG_LEFT))
								s_IngameQuickSubTab = i;
							if(!Sel && Ui()->HotItem() == &s_aQuickSubTabs[i])
								aTabR[i].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, aTabR[i].h * 0.5f);
							TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
							Ui()->DoLabel(&aTabR[i], apQuickTabs[i], TClientLiquidGlass::Px(11.0f), TEXTALIGN_MC);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
						}

						const char *pTitle = TCLocalize("In-game quick settings");
						const float TitleSize = TClientLiquidGlass::Px(22.0f);
						TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
						Ui()->DoLabel(&HeaderTitle, pTitle, TitleSize, TEXTALIGN_ML);
						const float TitleW = TextRender()->TextWidth(TitleSize, pTitle);
						const char *pLiveText = TCLocalize("Applies live");
						const float BadgeFont = TClientLiquidGlass::Px(10.5f);
						const float BadgeW = TextRender()->TextWidth(BadgeFont, pLiveText) + TClientLiquidGlass::Px(22.0f);
						if(HeaderTitle.w - TitleW - TClientLiquidGlass::Px(10.0f) >= BadgeW)
						{
							CUIRect LiveBadge;
							LiveBadge.x = HeaderTitle.x + TitleW + TClientLiquidGlass::Px(10.0f);
							LiveBadge.w = BadgeW;
							LiveBadge.h = TClientLiquidGlass::Px(21.0f);
							LiveBadge.y = HeaderTitle.y + (HeaderTitle.h - LiveBadge.h) * 0.5f;
							TClientLiquidGlass::DrawOutlinedPill(Graphics(), LiveBadge,
								ColorRGBA(0.188f, 0.820f, 0.345f, 0.16f),
								ColorRGBA(0.188f, 0.820f, 0.345f, 0.34f),
								IGraphics::CORNER_ALL, LiveBadge.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
							CUIRect Dot;
							Dot.w = TClientLiquidGlass::Px(5.5f);
							Dot.h = Dot.w;
							Dot.x = LiveBadge.x + TClientLiquidGlass::Px(7.5f);
							Dot.y = LiveBadge.y + (LiveBadge.h - Dot.h) * 0.5f;
							Dot.Draw(ColorRGBA(0.188f, 0.820f, 0.345f, 0.95f), IGraphics::CORNER_ALL, Dot.h * 0.5f);
							CUIRect BadgeText = LiveBadge;
							BadgeText.VSplitLeft(TClientLiquidGlass::Px(16.0f), nullptr, &BadgeText);
							BadgeText.VSplitRight(TClientLiquidGlass::Px(6.0f), &BadgeText, nullptr);
							TextRender()->TextColor(ColorRGBA(0.45f, 0.94f, 0.62f, 0.96f));
							Ui()->DoLabel(&BadgeText, pLiveText, BadgeFont, TEXTALIGN_MC);
						}
						TextRender()->TextColor(TextRender()->DefaultTextColor());
					}
					else
					{
							if(g_Config.m_UiSettingsPage == SETTINGS_ME)
							{
								CUIRect SegRect;
								const float SegW = std::min(TClientLiquidGlass::Px(240.0f), Header.w * 0.48f);
								Header.VSplitRight(SegW, &HeaderTitle, &SegRect);
								HeaderTitle.VSplitRight(TClientLiquidGlass::Px(8.0f), &HeaderTitle, nullptr);
							SegRect.HMargin(TClientLiquidGlass::Px(7.0f), &SegRect);
							TClientLiquidGlass::DrawSegPill(Graphics(), SegRect);
							CUIRect Inner = SegRect;
							Inner.Margin(TClientLiquidGlass::Px(3.0f), &Inner);
							const char *apMeTabs[3] = {TCLocalize("Settings"), TCLocalize("Visuals"), TCLocalize("Get assets")};
							static CButtonContainer s_aMeSubTabs[3];
							CUIRect aTabR[3];
							const float W = Inner.w / 3.0f;
							for(int i = 0; i < 3; ++i)
								Inner.VSplitLeft(W, &aTabR[i], &Inner);
							m_SettingsMeSubTab = std::clamp(m_SettingsMeSubTab, 0, 2);
							{
								CUIRect TargetLens = aTabR[m_SettingsMeSubTab];
								TargetLens.Margin(TClientLiquidGlass::Px(1.0f), &TargetLens);
								static TClientLiquidGlass::SLensAnimator s_MeSubLens;
								bool Stretching = false;
								const CUIRect Lens = s_MeSubLens.Sample(m_SettingsMeSubTab, TargetLens, &Stretching);
								TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
							}
							for(int i = 0; i < 3; ++i)
							{
								const bool Sel = m_SettingsMeSubTab == i;
								if(Ui()->DoButtonLogic(&s_aMeSubTabs[i], Sel, &aTabR[i], BUTTONFLAG_LEFT))
									m_SettingsMeSubTab = i;
								if(!Sel && Ui()->HotItem() == &s_aMeSubTabs[i])
									aTabR[i].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, aTabR[i].h * 0.5f);
								TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
								Ui()->DoLabel(&aTabR[i], apMeTabs[i], TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC);
								TextRender()->TextColor(TextRender()->DefaultTextColor());
							}
						}
						char aHeaderTitle[128];
						if(g_Config.m_UiSettingsPage == SETTINGS_ME)
						{
							const char *apMeTabs[3] = {TCLocalize("Settings"), TCLocalize("Visuals"), TCLocalize("Get assets")};
							str_format(aHeaderTitle, sizeof(aHeaderTitle), "ME · %s", apMeTabs[std::clamp(m_SettingsMeSubTab, 0, 2)]);
						}
						else
						{
							str_copy(aHeaderTitle, apTabs[std::clamp(g_Config.m_UiSettingsPage, 0, SETTINGS_LENGTH - 1)]);
						}
							SLabelProperties HeaderProps;
							HeaderProps.m_MaxWidth = HeaderTitle.w;
							HeaderProps.m_EllipsisAtEnd = true;
							TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
							Ui()->DoLabel(&HeaderTitle, aHeaderTitle, TClientLiquidGlass::Px(24.0f), TEXTALIGN_ML, HeaderProps);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
					}
				}
				MainView.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &MainView);
					// 原稿内容区没有第二层深色外壳，分组卡片直接放在主面板上。
					MainView.Margin(TClientLiquidGlass::Px(2.0f), &MainView);
		}
		else
		{
			MainView.VSplitRight(120.0f, &MainView, &TabBar);
			MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
			MainView.Margin(20.0f, &MainView);

			TabBar.HSplitTop(50.0f, &Button, &TabBar);
			Button.Draw(ms_ColorTabbarActive, IGraphics::CORNER_BR, 10.0f);
				for(int i = 0; i < SETTINGS_LENGTH; i++)
				{
					const int Page = s_aTabOrder[i];
					TabBar.HSplitTop(10.0f, nullptr, &TabBar);
					TabBar.HSplitTop(26.0f, &Button, &TabBar);
					if(DoButton_MenuTab(&s_aTabButtons[Page], apTabs[Page], g_Config.m_UiSettingsPage == Page, &Button, IGraphics::CORNER_R, &m_aAnimatorsSettingsTab[Page]))
						g_Config.m_UiSettingsPage = Page;
				}
		}

		const bool NeedRestart = m_NeedRestartGraphics || m_NeedRestartSound || m_NeedRestartUpdate;
		if(NeedRestart)
		{
			MainView.HSplitBottom(20.0f, &MainView, &RestartBar);
			MainView.HSplitBottom(10.0f, &MainView, nullptr);
		}

		if(IngameGlass && s_IngameQuickSettingsActive)
			CancelSettingsSearchReveal();
		else
			BeginSettingsSearchReveal(MainView);

		if(IngameGlass && s_IngameQuickSettingsActive)
		{
			static CScrollRegion s_QuickSettingsScroll;
			CScrollRegionParams ScrollParams;
			ScrollParams.m_ScrollUnit = TClientLiquidGlass::Px(84.0f);
			ScrollParams.m_ScrollbarMargin = TClientLiquidGlass::Px(4.0f);
			CUIRect ScrollView = MainView;
			s_QuickSettingsScroll.Begin(&ScrollView, &ScrollParams);

			const float Gap = TClientLiquidGlass::Px(12.0f);
			const float ColW = std::max(0.0f, (ScrollView.w - Gap) * 0.5f);
			CUIRect LeftCol, RightCol;
			ScrollView.VSplitLeft(ColW, &LeftCol, &RightCol);
			RightCol.VSplitLeft(Gap, nullptr, &RightCol);

			const float ToggleRowH = TClientLiquidGlass::Px(43.0f);
			const float SliderRowH = TClientLiquidGlass::Px(50.0f);
			const float CardPadY = TClientLiquidGlass::Px(4.0f);
			const float GroupHeaderH = TClientLiquidGlass::Px(22.0f);

			auto BeginQuickGroup = [&](CUIRect &Col, const char *pGroupTitle, float BodyHeight, CUIRect &OutCardInner) {
				CUIRect TitleRect;
				Col.HSplitTop(GroupHeaderH, &TitleRect, &Col);
				if(s_QuickSettingsScroll.AddRect(TitleRect))
				{
					CUIRect LabelRect = TitleRect;
					LabelRect.VSplitLeft(TClientLiquidGlass::Px(4.0f), nullptr, &LabelRect);
					TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
					Ui()->DoLabel(&LabelRect, pGroupTitle, TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				CUIRect CardRect;
				Col.HSplitTop(BodyHeight + 2.0f * CardPadY, &CardRect, &Col);
				Col.HSplitTop(TClientLiquidGlass::Px(10.0f), nullptr, &Col);
				if(s_QuickSettingsScroll.AddRect(CardRect))
					TClientLiquidGlass::DrawIosGroupCard(Graphics(), CardRect);
				OutCardInner = CardRect;
				OutCardInner.HMargin(CardPadY, &OutCardInner);
			};

				auto DoQuickToggleRow = [&](CUIRect &CardInner, const void *pId, const char *pTitle, const char *pDesc, int State, bool HasSeparator) -> bool {
					CUIRect Row;
					CardInner.HSplitTop(ToggleRowH, &Row, &CardInner);
					const bool Visible = !s_QuickSettingsScroll.RectClipped(Row);
					if(!Visible)
					{
						ObserveSettingsSearchLabel(Row, pTitle);
						return Ui()->DoButtonLogic(pId, State != 0, &Row, BUTTONFLAG_LEFT) != 0;
					}

				const bool Hot = Ui()->HotItem() == pId;
				const bool Pressed = Ui()->CheckActiveItem(pId);
				if(Hot || Pressed)
				{
					CUIRect HoverBg = Row;
					HoverBg.VMargin(TClientLiquidGlass::Px(6.0f), &HoverBg);
					HoverBg.HMargin(TClientLiquidGlass::Px(2.0f), &HoverBg);
					HoverBg.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, Pressed ? 0.09f : 0.055f), IGraphics::CORNER_ALL, TClientLiquidGlass::Px(10.0f));
				}

				CUIRect Inner = Row;
				Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
				const float SwitchH = TClientLiquidGlass::Px(19.0f);
				const float SwitchW = SwitchH * 1.78f;
				CUIRect TextArea, SwitchSlot;
				Inner.VSplitRight(SwitchW, &TextArea, &SwitchSlot);
				TextArea.VSplitRight(TClientLiquidGlass::Px(10.0f), &TextArea, nullptr);

				CUIRect TitleLine, DescLine;
				TextArea.HMargin(TClientLiquidGlass::Px(5.5f), &TextArea);
				TextArea.HSplitTop(TClientLiquidGlass::Px(16.0f), &TitleLine, &DescLine);

				SLabelProperties Props;
				Props.m_MaxWidth = TitleLine.w;
				Props.m_EllipsisAtEnd = true;
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				Ui()->DoLabel(&TitleLine, pTitle, TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML, Props);
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.60f));
				Ui()->DoLabel(&DescLine, pDesc, TClientLiquidGlass::Px(10.5f), TEXTALIGN_ML, Props);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				CUIRect Control = SwitchSlot;
				Control.HMargin((Control.h - SwitchH) * 0.5f, &Control);
				const float KnobPad = SwitchH * 0.105f;
				const float KnobSize = std::max(TClientLiquidGlass::Px(10.0f), SwitchH - 2.0f * KnobPad);

				static std::unordered_map<const void *, TClientLiquidGlass::SScalarSpring> s_QuickToggleSprings;
				static std::unordered_map<const void *, TClientLiquidGlass::SScalarSpring> s_QuickStretchSprings;
				const float TargetPos = State == 1 ? 1.0f : (State == 2 ? 0.5f : 0.0f);
				const float AnimPos = s_QuickToggleSprings[pId].Sample(TargetPos, 300.0f, TClientLiquidGlass::ECurve::SPRING);
				const float StretchRatio = s_QuickStretchSprings[pId].Sample(Pressed ? 1.28f : 1.0f, 180.0f, TClientLiquidGlass::ECurve::EASE);

				const ColorRGBA OffColor(0.47f, 0.49f, 0.55f, 0.38f);
				const ColorRGBA OnColor(0.2039f, 0.7804f, 0.3490f, 1.0f);
				const ColorRGBA TrackFill = State == 2 ?
					TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.78f) :
					ColorRGBA(
						OffColor.r + (OnColor.r - OffColor.r) * AnimPos,
						OffColor.g + (OnColor.g - OffColor.g) * AnimPos,
						OffColor.b + (OnColor.b - OffColor.b) * AnimPos,
						OffColor.a + (OnColor.a - OffColor.a) * AnimPos);
				TClientLiquidGlass::DrawRoundedGradient(Graphics(), Control, TrackFill, TrackFill, TrackFill, TrackFill, IGraphics::CORNER_ALL, Control.h * 0.5f);

				CUIRect Knob;
				Knob.h = KnobSize;
				Knob.w = std::min(Control.w - 2.0f * KnobPad, KnobSize * StretchRatio);
				Knob.y = Control.y + (Control.h - Knob.h) * 0.5f;
				const float Travel = std::max(0.0f, Control.w - 2.0f * KnobPad - Knob.w);
				Knob.x = Control.x + KnobPad + Travel * std::clamp(AnimPos, 0.0f, 1.0f);
						const float KnobGlass = std::clamp((StretchRatio - 1.0f) / 0.28f, 0.0f, 1.0f);
						TClientLiquidGlass::DrawTransientGlassKnob(Graphics(), Knob, KnobGlass);

					if(HasSeparator)
						TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);

					return Ui()->DoButtonLogic(pId, State != 0, &Row, BUTTONFLAG_LEFT) != 0;
				};

				auto DoQuickSliderRow = [&](CUIRect &CardInner, const void *pId, int *pOption, const char *pTitle, int Min, int Max, const IScrollbarScale *pScale, const char *pSuffix, bool HasSeparator) {
					CUIRect Row;
					CardInner.HSplitTop(SliderRowH, &Row, &CardInner);
					if(s_QuickSettingsScroll.RectClipped(Row))
					{
						ObserveSettingsSearchLabel(Row, pTitle);
						return;
					}

				CUIRect Inner = Row;
				Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(6.0f), &Inner);
				CUIRect TopRow, SliderRect;
				Inner.HSplitTop(TClientLiquidGlass::Px(17.0f), &TopRow, &SliderRect);
				SliderRect.HSplitTop(TClientLiquidGlass::Px(3.0f), nullptr, &SliderRect);

				int Value = std::clamp(*pOption, Min, Max);
				char aValBuf[32];
				str_format(aValBuf, sizeof(aValBuf), "%d%s", Value, pSuffix);

				CUIRect TitlePart, ValPart;
				TopRow.VSplitRight(TClientLiquidGlass::Px(54.0f), &TitlePart, &ValPart);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				Ui()->DoLabel(&TitlePart, pTitle, TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
				TextRender()->TextColor(TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.95f));
				Ui()->DoLabel(&ValPart, aValBuf, TClientLiquidGlass::Px(11.5f), TEXTALIGN_MR);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				const float CtrlStepRel = (Max > Min) ? 1.0f / (float)(Max - Min) : 0.0f;
				const int NewValue = pScale->ToAbsolute(Ui()->DoScrollbarH(pId, &SliderRect, pScale->ToRelative(Value, Min, Max), nullptr, CtrlStepRel), Min, Max);
				if(NewValue != *pOption)
					*pOption = NewValue;

				if(HasSeparator)
					TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);
			};

			if(s_IngameQuickSubTab == 0)
			{
				CUIRect LeftCard, RightCard;
				BeginQuickGroup(LeftCol, TCLocalize("Left HUD & Core Status"), ToggleRowH * 5.0f, LeftCard);
				static CButtonContainer s_QuickBtnHealth, s_QuickBtnNinja, s_QuickBtnFreeze, s_QuickBtnIsland, s_QuickBtnHudMaster;
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnHealth, TCLocalize("Health, shield & ammo"), TCLocalize("Show hearts, armor and ammo count"), g_Config.m_ClShowhudHealthAmmo ? 1 : 0, true))
					g_Config.m_ClShowhudHealthAmmo ^= 1;
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnNinja, TCLocalize("Ninja bar & timer"), TCLocalize("Show ninja duration bar in HUD"), g_Config.m_ClShowNinja ? 1 : 0, true))
					g_Config.m_ClShowNinja ^= 1;
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnFreeze, TCLocalize("Freeze progress bar"), TCLocalize("Show freeze bar under frozen tees"), g_Config.m_ClShowFreezeBars ? 1 : 0, true))
					g_Config.m_ClShowFreezeBars ^= 1;
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnIsland, TCLocalize("Dynamic Island"), TCLocalize("Top capsule bar for time, network and media"), g_Config.m_TcIslandEnable ? 1 : 0, true))
					g_Config.m_TcIslandEnable ^= 1;
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnHudMaster, TCLocalize("Master HUD visibility"), TCLocalize("Show in-game HUD overlays"), g_Config.m_ClShowhud ? 1 : 0, false))
					g_Config.m_ClShowhud ^= 1;

				BeginQuickGroup(RightCol, TCLocalize("Right Overlays (Classic)"), ToggleRowH * 10.0f, RightCard);
				static CButtonContainer s_QuickBtnFps, s_QuickBtnPred, s_QuickBtnKill, s_QuickBtnSpecCnt, s_QuickBtnDummyAct, s_QuickBtnDrown, s_QuickBtnMapProg, s_QuickBtnPosition, s_QuickBtnSpeed, s_QuickBtnScore;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnFps, TCLocalize("Show FPS"), TCLocalize("Top-right real-time frame rate"), g_Config.m_ClShowfps ? 1 : 0, true))
					g_Config.m_ClShowfps ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnPred, TCLocalize("Prediction margin"), TCLocalize("Network prediction timing indicator"), g_Config.m_ClShowpred ? 1 : 0, true))
					g_Config.m_ClShowpred ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnKill, TCLocalize("Kill messages"), TCLocalize("Show weapon & finish feed on the right"), g_Config.m_ClShowKillMessages ? 1 : 0, true))
					g_Config.m_ClShowKillMessages ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnSpecCnt, TCLocalize("Spectator count"), TCLocalize("Show current spectator counter"), g_Config.m_ClShowhudSpectatorCount ? 1 : 0, true))
					g_Config.m_ClShowhudSpectatorCount ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnDummyAct, TCLocalize("Dummy actions"), TCLocalize("Show dummy hammer/hook indicator"), g_Config.m_ClShowhudDummyActions ? 1 : 0, true))
					g_Config.m_ClShowhudDummyActions ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnDrown, TCLocalize("Drown board"), TCLocalize("Freeze/fail statistics board"), g_Config.m_TcDrownBoard ? 1 : 0, true))
					g_Config.m_TcDrownBoard ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnMapProg, TCLocalize("Map progress"), TCLocalize("Estimated race completion percentage"), g_Config.m_TcMapProgress ? 1 : 0, true))
					g_Config.m_TcMapProgress ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnPosition, Localize("Show player position"), "", g_Config.m_ClShowhudPlayerPosition ? 1 : 0, true))
					g_Config.m_ClShowhudPlayerPosition ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnSpeed, Localize("Show player speed"), "", g_Config.m_ClShowhudPlayerSpeed ? 1 : 0, true))
					g_Config.m_ClShowhudPlayerSpeed ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnScore, TCLocalize("Score display"), TCLocalize("Classic score/time box in bottom-right"), g_Config.m_ClShowhudScore ? 1 : 0, false))
					g_Config.m_ClShowhudScore ^= 1;
			}
			else if(s_IngameQuickSubTab == 1)
			{
				const int FastInputMode = g_Config.m_TcFastInputMode;
				const float DropRowH = TClientLiquidGlass::Px(40.0f);
				const float CompactCtrlRowH = TClientLiquidGlass::Px(32.0f);

				float LeftBodyH = ToggleRowH + DropRowH;
				if(g_Config.m_TcFastInput)
				{
					switch(FastInputMode)
					{
					case 2:
					case 12:
						LeftBodyH += CompactCtrlRowH * 2.0f + ToggleRowH;
						break;
					case 5:
					case 8:
						LeftBodyH += CompactCtrlRowH * 3.0f + DropRowH;
						break;
					case 16:
					case 19:
						LeftBodyH += CompactCtrlRowH + ToggleRowH * 3.0f;
						break;
					case 17:
						LeftBodyH += CompactCtrlRowH + TClientLiquidGlass::Px(24.0f);
						break;
					default:
						LeftBodyH += CompactCtrlRowH;
						break;
					}
					LeftBodyH += ToggleRowH;
					if((FastInputMode == 6 && g_Config.m_TcAncientInputOthers) || (FastInputMode == 14 && g_Config.m_TcLightAncientInputOthers))
						LeftBodyH += CompactCtrlRowH;
				}

				auto DoCardSliderRow = [&](CUIRect &CardInner, bool HasSeparator, auto &&RenderFn) {
					CUIRect Row;
					CardInner.HSplitTop(CompactCtrlRowH, &Row, &CardInner);
					if(!s_QuickSettingsScroll.RectClipped(Row))
					{
						CUIRect Inner = Row;
						Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
						Inner.HMargin(TClientLiquidGlass::Px(4.0f), &Inner);
						RenderFn(Inner);
						if(HasSeparator)
							TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Row);
					}
				};

				CUIRect LeftCard, RightCard;
				BeginQuickGroup(LeftCol, TCLocalize("Input"), LeftBodyH, LeftCard);
				static CButtonContainer s_QuickFastInputToggle;
				if(DoQuickToggleRow(LeftCard, &s_QuickFastInputToggle, TCLocalize("Fast Input (reduced visual delay)"), TCLocalize("Client-side prediction to cut visual input lag"), g_Config.m_TcFastInput ? 1 : 0, true))
					g_Config.m_TcFastInput ^= 1;

				{
					static const std::vector<int> s_vQuickModeValues = {0, 6, 3, 1, 2, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
					static std::vector<const char *> s_vQuickModeNames;
					s_vQuickModeNames = {TCLocalize("Tater"), TCLocalize("Ancient"), TCLocalize("Next"), TCLocalize("Meow"), TCLocalize("Snow"), TCLocalize("Salatik"), TCLocalize("F"), TCLocalize("Best"), TCLocalize("Saiko"), TCLocalize("Delta"), TCLocalize("Cloud"), TCLocalize("Light"), TCLocalize("Azure"), TCLocalize("BestClient-Light Ancient"), TCLocalize("Fast (JuKKi)"), TCLocalize("NovaPilot"), TCLocalize("Tater+"), TCLocalize("Meow+"), TCLocalize("NovaPilot+"), TCLocalize("Cloud+")};

					static CUi::SDropDownState s_QuickModeDropDownState;
					static CScrollRegion s_QuickModeDropDownScroll;
					s_QuickModeDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_QuickModeDropDownScroll;

					int ModeSelectedOld = -1;
					for(int i = 0; i < (int)s_vQuickModeValues.size(); ++i)
					{
						if(s_vQuickModeValues[i] == g_Config.m_TcFastInputMode)
						{
							ModeSelectedOld = i;
							break;
						}
					}

					CUIRect ModeRow;
					LeftCard.HSplitTop(DropRowH, &ModeRow, &LeftCard);
					if(!s_QuickSettingsScroll.RectClipped(ModeRow))
					{
						CUIRect Inner = ModeRow;
						Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
						Inner.HMargin(TClientLiquidGlass::Px(6.0f), &Inner);
						CUIRect ModeLabel, ModeDropRect;
						Inner.VSplitLeft(TClientLiquidGlass::Px(130.0f), &ModeLabel, &ModeDropRect);
						Ui()->DoLabel(&ModeLabel, TCLocalize("Fast input mode"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
						const int ModeSelectedNew = Ui()->DoDropDown(&ModeDropRect, ModeSelectedOld, s_vQuickModeNames.data(), s_vQuickModeNames.size(), s_QuickModeDropDownState);
						if(ModeSelectedNew >= 0 && ModeSelectedNew < (int)s_vQuickModeValues.size())
							g_Config.m_TcFastInputMode = s_vQuickModeValues[ModeSelectedNew];
						if(g_Config.m_TcFastInput)
							TClientLiquidGlass::DrawIosRowSeparator(Graphics(), ModeRow);
					}
				}

				if(g_Config.m_TcFastInput)
				{
					static CButtonContainer s_QuickSnowHookBtn, s_QuickLightHookBtn;
					static CButtonContainer s_QuickNovaJitter, s_QuickNovaCurved, s_QuickNovaClamp;
					static CButtonContainer s_QuickNovaPlusJitter, s_QuickNovaPlusCurved, s_QuickNovaPlusClamp;
					switch(FastInputMode)
					{
					case 0:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcFastInputAmount, &g_Config.m_TcFastInputAmount, &R, TCLocalize("Amount"), 1, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						break;
					case 1:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderFloat(&g_Config.m_TcMeowInput, &g_Config.m_TcMeowInput, &R, TCLocalize("Fast Input Amount"), 0.0f, 5.0f, 0.05f, " tick"); });
						break;
					case 18:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderFloat(&g_Config.m_TcMeowPlusInput, &g_Config.m_TcMeowPlusInput, &R, TCLocalize("Fast Input Amount"), 0.0f, 5.0f, 0.05f, " tick"); });
						break;
					case 2:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcSnowInput, &g_Config.m_TcSnowInput, &R, TCLocalize("Fast Input Amount"), 0, 500, 100, ""); });
						if(DoQuickToggleRow(LeftCard, &s_QuickSnowHookBtn, TCLocalize("Hook amount (another hook logic)"), TCLocalize("Separate hook prediction timing"), g_Config.m_TcSnowInputHookAmountEnabled ? 1 : 0, true))
							g_Config.m_TcSnowInputHookAmountEnabled ^= 1;
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcSnowInputHookAmount, &g_Config.m_TcSnowInputHookAmount, &R, TCLocalize("Hook Amount"), 1, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						break;
					case 3:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcNextInput, &g_Config.m_TcNextInput, &R, TCLocalize("Next input"), 0, 500, 100, " ticks"); });
						break;
					case 5:
					{
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcSalatikInputOffset, &g_Config.m_TcSalatikInputOffset, &R, TCLocalize("Prediction offset"), 0, 1000, 100, " ticks"); });
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcSalatikInputSmoothing, &g_Config.m_TcSalatikInputSmoothing, &R, TCLocalize("Smoothing strength"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "%"); });
						static std::vector<const char *> s_vQuickSalatikInterp;
						s_vQuickSalatikInterp = {TCLocalize("Linear"), TCLocalize("Cubic"), TCLocalize("Smooth")};
						static CUi::SDropDownState s_QuickSalatikInterpState;
						static CScrollRegion s_QuickSalatikInterpScroll;
						s_QuickSalatikInterpState.m_SelectionPopupContext.m_pScrollRegion = &s_QuickSalatikInterpScroll;
						CUIRect InterpRow;
						LeftCard.HSplitTop(DropRowH, &InterpRow, &LeftCard);
						if(!s_QuickSettingsScroll.RectClipped(InterpRow))
						{
							CUIRect Inner = InterpRow;
							Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
							Inner.HMargin(TClientLiquidGlass::Px(6.0f), &Inner);
							CUIRect Lbl, Drp;
							Inner.VSplitLeft(TClientLiquidGlass::Px(130.0f), &Lbl, &Drp);
							Ui()->DoLabel(&Lbl, TCLocalize("Interpolation"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
							const int OldIdx = std::clamp(g_Config.m_TcSalatikInputInterpolation, 1, 3) - 1;
							const int NewIdx = Ui()->DoDropDown(&Drp, OldIdx, s_vQuickSalatikInterp.data(), s_vQuickSalatikInterp.size(), s_QuickSalatikInterpState);
							if(NewIdx >= 0 && NewIdx < (int)s_vQuickSalatikInterp.size())
								g_Config.m_TcSalatikInputInterpolation = NewIdx + 1;
							TClientLiquidGlass::DrawIosRowSeparator(Graphics(), InterpRow);
						}
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcSalatikInputLatencyComp, &g_Config.m_TcSalatikInputLatencyComp, &R, TCLocalize("Latency comp"), 0, 50, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, ""); });
						break;
					}
					case 6:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcAncientInput, &g_Config.m_TcAncientInput, &R, TCLocalize("Amount"), 1, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						break;
					case 7:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcFInput, &g_Config.m_TcFInput, &R, TCLocalize("F input"), 0, 5000, 1000, " ticks"); });
						break;
					case 8:
					{
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcBestInput, &g_Config.m_TcBestInput, &R, TCLocalize("Prediction offset"), 0, 1000, 100, " ticks"); });
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcBestInputSmoothing, &g_Config.m_TcBestInputSmoothing, &R, TCLocalize("Smoothing strength"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "%"); });
						static std::vector<const char *> s_vQuickBestInterp;
						s_vQuickBestInterp = {TCLocalize("Linear"), TCLocalize("Cubic"), TCLocalize("Smooth")};
						static CUi::SDropDownState s_QuickBestInterpState;
						static CScrollRegion s_QuickBestInterpScroll;
						s_QuickBestInterpState.m_SelectionPopupContext.m_pScrollRegion = &s_QuickBestInterpScroll;
						CUIRect InterpRow;
						LeftCard.HSplitTop(DropRowH, &InterpRow, &LeftCard);
						if(!s_QuickSettingsScroll.RectClipped(InterpRow))
						{
							CUIRect Inner = InterpRow;
							Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
							Inner.HMargin(TClientLiquidGlass::Px(6.0f), &Inner);
							CUIRect Lbl, Drp;
							Inner.VSplitLeft(TClientLiquidGlass::Px(130.0f), &Lbl, &Drp);
							Ui()->DoLabel(&Lbl, TCLocalize("Interpolation"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
							const int OldIdx = std::clamp(g_Config.m_TcBestInputInterpolation, 1, 3) - 1;
							const int NewIdx = Ui()->DoDropDown(&Drp, OldIdx, s_vQuickBestInterp.data(), s_vQuickBestInterp.size(), s_QuickBestInterpState);
							if(NewIdx >= 0 && NewIdx < (int)s_vQuickBestInterp.size())
								g_Config.m_TcBestInputInterpolation = NewIdx + 1;
							TClientLiquidGlass::DrawIosRowSeparator(Graphics(), InterpRow);
						}
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcBestInputLatencyComp, &g_Config.m_TcBestInputLatencyComp, &R, TCLocalize("Latency comp"), 0, 50, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, ""); });
						break;
					}
					case 9:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcSaikoInput, &g_Config.m_TcSaikoInput, &R, TCLocalize("Saiko input"), 0, 500, 100, " ticks"); });
						break;
					case 10:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcDeltaInput, &g_Config.m_TcDeltaInput, &R, TCLocalize("Delta input"), 0, 500, 100, " ticks"); });
						break;
					case 11:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcCloudInput, &g_Config.m_TcCloudInput, &R, TCLocalize("Cloud input"), 0, 500, 100, " ticks"); });
						break;
					case 20:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcCloudPlusInput, &g_Config.m_TcCloudPlusInput, &R, TCLocalize("Cloud+ input"), 0, 500, 100, " ticks"); });
						break;
					case 12:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcLightInput, &g_Config.m_TcLightInput, &R, TCLocalize("Fast Input Amount"), 0, 500, 100, " ticks"); });
						if(DoQuickToggleRow(LeftCard, &s_QuickLightHookBtn, TCLocalize("Hook amount (another hook logic)"), TCLocalize("Separate hook prediction timing"), g_Config.m_TcLightInputHook ? 1 : 0, true))
							g_Config.m_TcLightInputHook ^= 1;
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcLightInputHookAmount, &g_Config.m_TcLightInputHookAmount, &R, TCLocalize("Hook Amount"), 1, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						break;
					case 13:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcAzureInput, &g_Config.m_TcAzureInput, &R, TCLocalize("Fast Input Amount"), 0, 500, 100, " ticks"); });
						break;
					case 14:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcLightAncientInput, &g_Config.m_TcLightAncientInput, &R, TCLocalize("Amount"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						break;
					case 15:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcJukkiInput, &g_Config.m_TcJukkiInput, &R, TCLocalize("Fast Input Amount"), 0, 5000, 1000, " ticks"); });
						break;
					case 16:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcNovapilotInput, &g_Config.m_TcNovapilotInput, &R, TCLocalize("Fast Input Amount"), 0, 300, 100, " ticks"); });
						if(DoQuickToggleRow(LeftCard, &s_QuickNovaJitter, TCLocalize("Adaptive jitter"), TCLocalize("NovaPilot adaptive jitter pipeline"), g_Config.m_TcNovapilotJitter ? 1 : 0, true))
							g_Config.m_TcNovapilotJitter ^= 1;
						if(DoQuickToggleRow(LeftCard, &s_QuickNovaCurved, TCLocalize("Curved rendering"), TCLocalize("Smooth trajectory curve rendering"), g_Config.m_TcNovapilotCurved ? 1 : 0, true))
							g_Config.m_TcNovapilotCurved ^= 1;
						if(DoQuickToggleRow(LeftCard, &s_QuickNovaClamp, TCLocalize("Reject freeze tiles"), TCLocalize("Clamp visual prediction outside freeze"), g_Config.m_TcNovapilotClamp ? 1 : 0, true))
							g_Config.m_TcNovapilotClamp ^= 1;
						break;
					case 19:
						DoCardSliderRow(LeftCard, true, [&](CUIRect &R) { DoSliderWithDividedValue(&g_Config.m_TcNovapilotPlusInput, &g_Config.m_TcNovapilotPlusInput, &R, TCLocalize("Fast Input Amount"), 0, 300, 100, " ticks"); });
						if(DoQuickToggleRow(LeftCard, &s_QuickNovaPlusJitter, TCLocalize("Adaptive jitter"), TCLocalize("NovaPilot+ adaptive jitter pipeline"), g_Config.m_TcNovapilotPlusJitter ? 1 : 0, true))
							g_Config.m_TcNovapilotPlusJitter ^= 1;
						if(DoQuickToggleRow(LeftCard, &s_QuickNovaPlusCurved, TCLocalize("Curved rendering"), TCLocalize("Smooth trajectory curve rendering"), g_Config.m_TcNovapilotPlusCurved ? 1 : 0, true))
							g_Config.m_TcNovapilotPlusCurved ^= 1;
						if(DoQuickToggleRow(LeftCard, &s_QuickNovaPlusClamp, TCLocalize("Reject freeze tiles"), TCLocalize("Clamp visual prediction outside freeze"), g_Config.m_TcNovapilotPlusClamp ? 1 : 0, true))
							g_Config.m_TcNovapilotPlusClamp ^= 1;
						break;
					case 17:
					{
						DoCardSliderRow(LeftCard, false, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcTaterPlusInput, &g_Config.m_TcTaterPlusInput, &R, TCLocalize("Amount"), 1, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						CUIRect NoteRow;
						LeftCard.HSplitTop(TClientLiquidGlass::Px(24.0f), &NoteRow, &LeftCard);
						if(!s_QuickSettingsScroll.RectClipped(NoteRow))
						{
							CUIRect Inner = NoteRow;
							Inner.VMargin(TClientLiquidGlass::Px(14.0f), &Inner);
							TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
							Ui()->DoLabel(&Inner, TCLocalize("Visual protection does not change server rules."), TClientLiquidGlass::Px(10.5f), TEXTALIGN_ML);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
							TClientLiquidGlass::DrawIosRowSeparator(Graphics(), NoteRow);
						}
						break;
					}
					default:
						break;
					}

					static CButtonContainer s_QuickFastInputOthersBtn;
					int *pOthersVar = nullptr;
					const char *pOthersTitle = TCLocalize("Fast Input others");
					switch(FastInputMode)
					{
					case 0: pOthersVar = &g_Config.m_TcFastInputOthers; pOthersTitle = TCLocalize("Fast Input others"); break;
					case 1: pOthersVar = &g_Config.m_TcMeowInputOthers; pOthersTitle = TCLocalize("Extra tick other tees"); break;
					case 18: pOthersVar = &g_Config.m_TcMeowPlusInputOthers; pOthersTitle = TCLocalize("Extra tick other tees"); break;
					case 2: pOthersVar = &g_Config.m_TcSnowInputOthers; pOthersTitle = TCLocalize("Snow Input others"); break;
					case 3: pOthersVar = &g_Config.m_TcNextInputOthers; pOthersTitle = TCLocalize("Next others"); break;
					case 5: pOthersVar = &g_Config.m_TcSalatikInputOthers; pOthersTitle = TCLocalize("Salatik input others"); break;
					case 6: pOthersVar = &g_Config.m_TcAncientInputOthers; pOthersTitle = TCLocalize("Ancient input others"); break;
					case 7: pOthersVar = &g_Config.m_TcFInputOthers; pOthersTitle = TCLocalize("f input others"); break;
					case 8: pOthersVar = &g_Config.m_TcBestInputOthers; pOthersTitle = TCLocalize("Best input others"); break;
					case 9: pOthersVar = &g_Config.m_TcSaikoInputOthers; pOthersTitle = TCLocalize("Saiko input others"); break;
					case 10: pOthersVar = &g_Config.m_TcDeltaInputOthers; pOthersTitle = TCLocalize("Delta input others"); break;
					case 11: pOthersVar = &g_Config.m_TcCloudInputOthers; pOthersTitle = TCLocalize("Cloud input others"); break;
					case 12: pOthersVar = &g_Config.m_TcLightInputOthers; pOthersTitle = TCLocalize("Light input others"); break;
					case 13: pOthersVar = &g_Config.m_TcAzureInputOthers; pOthersTitle = TCLocalize("Azure input others"); break;
					case 14: pOthersVar = &g_Config.m_TcLightAncientInputOthers; pOthersTitle = TCLocalize("Ancient input others"); break;
					case 15: pOthersVar = &g_Config.m_TcJukkiInputOthers; pOthersTitle = TCLocalize("Extra tick other tees"); break;
					case 16: pOthersVar = &g_Config.m_TcNovapilotInputOthers; pOthersTitle = TCLocalize("NovaPilot input others"); break;
					case 19: pOthersVar = &g_Config.m_TcNovapilotPlusInputOthers; pOthersTitle = TCLocalize("NovaPilot+ input others"); break;
					case 17: pOthersVar = &g_Config.m_TcTaterPlusInputOthers; pOthersTitle = TCLocalize("Tater+ input others"); break;
					case 20: pOthersVar = &g_Config.m_TcCloudPlusInputOthers; pOthersTitle = TCLocalize("Cloud+ input others"); break;
					default: break;
					}
					if(pOthersVar)
					{
						const bool HasExtraOthersSlider = (FastInputMode == 6 && g_Config.m_TcAncientInputOthers) || (FastInputMode == 14 && g_Config.m_TcLightAncientInputOthers);
						if(DoQuickToggleRow(LeftCard, &s_QuickFastInputOthersBtn, pOthersTitle, TCLocalize("Apply visual prediction to other players"), *pOthersVar ? 1 : 0, HasExtraOthersSlider))
							*pOthersVar ^= 1;
						if(FastInputMode == 6 && g_Config.m_TcAncientInputOthers)
							DoCardSliderRow(LeftCard, false, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcAncientInputOthersAmount, &g_Config.m_TcAncientInputOthersAmount, &R, TCLocalize("Others prediction amount"), 0, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
						else if(FastInputMode == 14 && g_Config.m_TcLightAncientInputOthers)
							DoCardSliderRow(LeftCard, false, [&](CUIRect &R) { DoSliderWithScaledValue(&g_Config.m_TcLightAncientInputOthersAmount, &g_Config.m_TcLightAncientInputOthersAmount, &R, TCLocalize("Others prediction amount"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms"); });
					}
				}

				const bool ShowRepredict = !g_Config.m_ClSubTickAiming;
				const bool DupEnabled = g_Config.m_ClDupUpstream > 0;
				const float RightBodyH = ToggleRowH * (4.0f + (ShowRepredict ? 1.0f : 0.0f) + (DupEnabled ? 1.0f : 0.0f)) + SliderRowH * (2.0f + (DupEnabled ? 1.0f : 0.0f));
				BeginQuickGroup(RightCol, TCLocalize("Aiming & Anti-Latency"), RightBodyH, RightCard);
				static CButtonContainer s_QuickSubTickBtn, s_QuickRepredictBtn, s_QuickLinVisBtn, s_QuickAutoMarginBtn, s_QuickDupBtn, s_QuickDupSpreadBtn;
				static int s_QuickHookPullSliderId, s_QuickPredMarginSliderId, s_QuickDupSpreadSliderId;

				if(DoQuickToggleRow(RightCard, &s_QuickSubTickBtn, TCLocalize("Sub-Tick aiming"), TCLocalize("High-precision intra-tick aim angle"), g_Config.m_ClSubTickAiming ? 1 : 0, true))
					g_Config.m_ClSubTickAiming ^= 1;
				if(ShowRepredict)
				{
					int *pRepredict = FastInputMode == 17 ? &g_Config.m_TcTaterPlusRepredictHook : &g_Config.m_TcFastInputRepredictHook;
					const char *pRepredictLabel = FastInputMode == 17 ? TCLocalize("Tater+ hook direction reprediction (may lag)") : TCLocalize("Repredict on mid-tick hook direction change (may lag)");
					if(DoQuickToggleRow(RightCard, &s_QuickRepredictBtn, pRepredictLabel, TCLocalize("Update hook angle mid-tick"), *pRepredict ? 1 : 0, true))
						*pRepredict ^= 1;
				}
				if(DoQuickToggleRow(RightCard, &s_QuickLinVisBtn, TCLocalize("Linear visual interpolation"), TCLocalize("Pure visual linear tee interpolation"), g_Config.m_TcInputLinearVisual ? 1 : 0, true))
					g_Config.m_TcInputLinearVisual ^= 1;
				DoQuickSliderRow(RightCard, &s_QuickHookPullSliderId, &g_Config.m_TcHookPullVisual, TCLocalize("Hook pull visual intensity"), 50, 200, &CUi::ms_LinearScrollbarScale, "%", true);
				DoQuickSliderRow(RightCard, &s_QuickPredMarginSliderId, &g_Config.m_ClPredictionMargin, TCLocalize("Prediction Margin"), 10, 75, &CUi::ms_LinearScrollbarScale, "ms", true);
				if(DoQuickToggleRow(RightCard, &s_QuickAutoMarginBtn, TCLocalize("Auto margin"), TCLocalize("Adapt prediction margin to ping & jitter"), g_Config.m_TcAutoMargin ? 1 : 0, true))
					g_Config.m_TcAutoMargin ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickDupBtn, TCLocalize("Adaptive upstream duplication (anti packet loss)"), TCLocalize("Resend unconfirmed input packets"), DupEnabled ? 1 : 0, DupEnabled))
					g_Config.m_ClDupUpstream = DupEnabled ? 0 : 3;
				if(DupEnabled)
				{
					if(DoQuickToggleRow(RightCard, &s_QuickDupSpreadBtn, TCLocalize("Spread duplicate packets (anti burst loss)"), TCLocalize("Space packet copies a few ms apart"), g_Config.m_ClDupSendMode == 1 ? 1 : 0, true))
						g_Config.m_ClDupSendMode = (g_Config.m_ClDupSendMode == 1) ? 0 : 1;
					DoQuickSliderRow(RightCard, &s_QuickDupSpreadSliderId, &g_Config.m_ClDupSpreadMs, TCLocalize("Spread interval"), 1, 15, &CUi::ms_LinearScrollbarScale, "ms", false);
				}
			}
			else if(s_IngameQuickSubTab == 2)
			{
				CUIRect LeftCard, RightCard;
				BeginQuickGroup(LeftCol, TCLocalize("Liquid Glass Material"), SliderRowH + ToggleRowH * 2.0f, LeftCard);
				static int s_QuickSurfaceDensityId;
				static CButtonContainer s_QuickBtnAccentMode, s_QuickBtnGlassMaster;
				DoQuickSliderRow(LeftCard, &s_QuickSurfaceDensityId, &g_Config.m_TcUiBackgroundOpacity, TCLocalize("Panel surface density"), 0, 100, &CUi::ms_LinearScrollbarScale, "%", true);
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnAccentMode, TCLocalize("Follow custom UI accent"), TCLocalize("Off uses signature coral; On follows theme accent"), g_Config.m_TcUiLiquidGlass == 2 ? 1 : 0, true))
					g_Config.m_TcUiLiquidGlass = (g_Config.m_TcUiLiquidGlass == 2) ? 1 : 2;
				if(DoQuickToggleRow(LeftCard, &s_QuickBtnGlassMaster, TCLocalize("Liquid Glass UI"), TCLocalize("Turn off to revert immediately to classic UI"), g_Config.m_TcUiLiquidGlass != 0 ? 1 : 0, false))
					g_Config.m_TcUiLiquidGlass = (g_Config.m_TcUiLiquidGlass != 0) ? 0 : 1;

				BeginQuickGroup(RightCol, TCLocalize("Chat & Social Overlays"), ToggleRowH * 2.0f, RightCard);
				static CButtonContainer s_QuickBtnModernChat, s_QuickBtnSpecNames;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnModernChat, TCLocalize("Modern chat bubble"), TCLocalize("Frosted chat container and smooth fade"), g_Config.m_TcModernChat ? 1 : 0, true))
					g_Config.m_TcModernChat ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnSpecNames, TCLocalize("Spectator names"), TCLocalize("List players currently watching you"), g_Config.m_TcShowSpectatorNames ? 1 : 0, false))
					g_Config.m_TcShowSpectatorNames ^= 1;
			}
			else
			{
				CUIRect LeftCard, RightCard;
				BeginQuickGroup(LeftCol, TCLocalize("Volume Mixer"), SliderRowH * 5.0f, LeftCard);
				static int s_QuickVolMasterId, s_QuickVolGameId, s_QuickVolChatId, s_QuickVolMapId, s_QuickVolPingId;
				DoQuickSliderRow(LeftCard, &s_QuickVolMasterId, &g_Config.m_SndVolume, TCLocalize("Master volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, "%", true);
				DoQuickSliderRow(LeftCard, &s_QuickVolGameId, &g_Config.m_SndGameVolume, TCLocalize("Game sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, "%", true);
				DoQuickSliderRow(LeftCard, &s_QuickVolChatId, &g_Config.m_SndChatVolume, TCLocalize("Chat sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, "%", true);
				DoQuickSliderRow(LeftCard, &s_QuickVolMapId, &g_Config.m_SndMapVolume, TCLocalize("Map sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, "%", true);
				DoQuickSliderRow(LeftCard, &s_QuickVolPingId, &g_Config.m_TcPingwheelVolume, TCLocalize("Ping wheel volume"), 0, 100, &CUi::ms_LinearScrollbarScale, "%", false);

				BeginQuickGroup(RightCol, TCLocalize("Focus & Sound Alerts"), ToggleRowH * 5.0f, RightCard);
				static CButtonContainer s_QuickBtnInactiveMute, s_QuickBtnHighlightSnd, s_QuickBtnTeamChatSnd, s_QuickBtnPubChatSnd, s_QuickBtnPainSnd;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnInactiveMute, TCLocalize("Mute when window inactive"), TCLocalize("Silence audio while alt-tabbed"), g_Config.m_SndNonactiveMute ? 1 : 0, true))
					g_Config.m_SndNonactiveMute ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnHighlightSnd, TCLocalize("Highlighted chat alert"), TCLocalize("Play alert when your name is mentioned"), g_Config.m_SndHighlight ? 1 : 0, true))
					g_Config.m_SndHighlight ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnTeamChatSnd, TCLocalize("Team chat sound"), TCLocalize("Play notification sound for team chat"), g_Config.m_SndTeamChat ? 1 : 0, true))
					g_Config.m_SndTeamChat ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnPubChatSnd, TCLocalize("Public chat sound"), TCLocalize("Play notification sound for all-chat"), g_Config.m_SndChat ? 1 : 0, true))
					g_Config.m_SndChat ^= 1;
				if(DoQuickToggleRow(RightCard, &s_QuickBtnPainSnd, TCLocalize("Freeze pain sound"), TCLocalize("Play long pain sound when shooting in freeze"), g_Config.m_SndLongPain ? 1 : 0, false))
					g_Config.m_SndLongPain ^= 1;
			}

			s_QuickSettingsScroll.End();
		}
		else if(g_Config.m_UiSettingsPage == SETTINGS_LANGUAGE)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_LANGUAGE);
		RenderLanguageSettings(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_GENERAL)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GENERAL);
		RenderSettingsGeneral(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_PLAYER)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_PLAYER);
		RenderSettingsPlayer(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_TEE)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_TEE);
		if(Client()->IsSixup())
			RenderSettingsTee7(MainView);
		else
			RenderSettingsTee(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_APPEARANCE)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_APPEARANCE);
		RenderSettingsAppearance(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_CONTROLS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_CONTROLS);
		m_MenusSettingsControls.Render(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_GRAPHICS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GRAPHICS);
		RenderSettingsGraphics(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_SOUND)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_SOUND);
		RenderSettingsSound(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_DDNET)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_DDNET);
		RenderSettingsDDNet(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_ASSETS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_ASSETS);
		RenderSettingsAssets(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_TCLIENT) // TClient
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_LANGUAGE);
		RenderSettingsTClient(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_PROFILES) // TClient
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GENERAL);
		RenderSettingsTClientProfiles(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_CONFIGS) // TClient
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_PLAYER);
		RenderSettingsTClientConfigs(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_ME)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GENERAL);
		RenderSettingsMe(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_CREDITS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_CREDITS);
		RenderSettingsCredits(MainView);
	}
	else
	{
			dbg_assert_failed("ui_settings_page invalid");
		}
		EndSettingsSearchReveal();

			if(NeedRestart)

		{
			CUIRect RestartWarning, RestartButton;
			const float RestartBtnW = LiquidGlass ? TClientLiquidGlass::Px(125.0f) : 125.0f;
			const float RestartGap = LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f;
			const float RestartFont = LiquidGlass ? TClientLiquidGlass::Px(13.0f) : 14.0f;
			RestartBar.VSplitRight(RestartBtnW, &RestartWarning, &RestartButton);
			RestartWarning.VSplitRight(RestartGap, &RestartWarning, nullptr);
			if(m_NeedRestartUpdate)
			{
				TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
				Ui()->DoLabel(&RestartWarning, TCLocalize("TClient needs to be restarted to complete update!"), RestartFont, TEXTALIGN_ML);
				TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
			}
			else
			{
				Ui()->DoLabel(&RestartWarning, Localize("You must restart the game for all settings to take effect."), RestartFont, TEXTALIGN_ML);
			}

		static CButtonContainer s_RestartButton;
		if(DoButton_Menu(&s_RestartButton, Localize("Restart"), 0, &RestartButton))
		{
			if(Client()->State() == IClient::STATE_ONLINE || GameClient()->Editor()->HasUnsavedData())
			{
				m_Popup = POPUP_RESTART;
			}
			else
			{
				Client()->Restart();
			}
		}
	}
}

bool CMenus::RenderHslaScrollbars(CUIRect *pRect, unsigned int *pColor, bool Alpha, float DarkestLight)
{
	const unsigned PrevPackedColor = *pColor;
	ColorHSLA Color(*pColor, Alpha);
	const ColorHSLA OriginalColor = Color;
	const char *apLabels[] = {Localize("Hue"), Localize("Sat."), Localize("Lht."), Localize("Alpha")};
	const float SizePerEntry = 20.0f;
	const float MarginPerEntry = 5.0f;
	const float PreviewMargin = 2.5f;
	const float PreviewHeight = 40.0f + 2 * PreviewMargin;
	const float OffY = (SizePerEntry + MarginPerEntry) * (3 + (Alpha ? 1 : 0)) - PreviewHeight;

	CUIRect Preview;
	pRect->VSplitLeft(PreviewHeight, &Preview, pRect);
	Preview.HSplitTop(OffY / 2.0f, nullptr, &Preview);
	Preview.HSplitTop(PreviewHeight, &Preview, nullptr);

	Preview.Draw(ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f), IGraphics::CORNER_ALL, 4.0f + PreviewMargin);
	Preview.Margin(PreviewMargin, &Preview);
	Preview.Draw(color_cast<ColorRGBA>(Color.UnclampLighting(DarkestLight)), IGraphics::CORNER_ALL, 4.0f + PreviewMargin);

	auto &&RenderHueRect = [&](CUIRect *pColorRect) {
		float CurXOff = pColorRect->x;
		const float SizeColor = pColorRect->w / 6;

		// red to yellow
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(1, 0, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		// yellow to green
		CurXOff += SizeColor;
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(1, 1, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// green to turquoise
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 1, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// turquoise to blue
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(0, 1, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// blue to purple
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(0, 0, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// purple to red
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 0, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}
	};

	auto &&RenderSaturationRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColor) {
		ColorHSLA LeftColor = color_cast<ColorHSLA>(CurColor);
		ColorHSLA RightColor = color_cast<ColorHSLA>(CurColor);

		LeftColor.s = 0.0f;
		RightColor.s = 1.0f;

		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(LeftColor);
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(RightColor);

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	auto &&RenderLightingRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColor) {
		ColorHSLA LeftColor = color_cast<ColorHSLA>(CurColor);
		ColorHSLA RightColor = color_cast<ColorHSLA>(CurColor);

		LeftColor.l = DarkestLight;
		RightColor.l = 1.0f;

		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(LeftColor);
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(RightColor);

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	auto &&RenderAlphaRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColorFull) {
		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(color_cast<ColorHSLA>(CurColorFull).WithAlpha(0.0f));
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(color_cast<ColorHSLA>(CurColorFull).WithAlpha(1.0f));

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	for(int i = 0; i < 3 + Alpha; i++)
	{
		CUIRect Button, Label;
		pRect->HSplitTop(SizePerEntry, &Button, pRect);
		pRect->HSplitTop(MarginPerEntry, nullptr, pRect);
		Button.VSplitLeft(140.0f, &Label, &Button);
		Label.VMargin(10.0f, &Label);

		Button.Draw(ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f), IGraphics::CORNER_ALL, 1.0f);

		CUIRect Rail;
		Button.Margin(2.0f, &Rail);

		char aBuf[32];

		// Hue
		if(i == 0)
			str_format(aBuf, sizeof(aBuf), "%s: %.1f° (%03d)", apLabels[i], Color[i] * 360.0f, round_to_int(Color[i] * 255.0f));
		// Lht
		else if(i == 2)
		{
			// handle internal light clamping, see `UnclampLighting`
			float Lht = DarkestLight + Color[i] * (1.0f - DarkestLight);
			str_format(aBuf, sizeof(aBuf), "%s: %.1f%% (%03d)", apLabels[i], Lht * 100.0f, round_to_int(Color[i] * 255.0f));
		}
		// Sat and Alpha
		else
			str_format(aBuf, sizeof(aBuf), "%s: %.1f%% (%03d)", apLabels[i], Color[i] * 100.0f, round_to_int(Color[i] * 255.0f));
		Ui()->DoLabel(&Label, aBuf, 12.0f, TEXTALIGN_ML);

		ColorRGBA HandleColor;
		Graphics()->TextureClear();
		Graphics()->TrianglesBegin();
		if(i == 0)
		{
			RenderHueRect(&Rail);
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, 1.0f, 0.5f, 1.0f));
		}
		else if(i == 1)
		{
			RenderSaturationRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, 1.0f, 0.5f, 1.0f)));
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, 0.5f, 1.0f));
		}
		else if(i == 2)
		{
			RenderLightingRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, 0.5f, 1.0f)));
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, Color.l, 1.0f).UnclampLighting(DarkestLight));
		}
		else if(i == 3)
		{
			RenderAlphaRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, Color.l, 1.0f).UnclampLighting(DarkestLight)));
			HandleColor = color_cast<ColorRGBA>(Color.UnclampLighting(DarkestLight));
		}
		Graphics()->TrianglesEnd();

		Color[i] = Ui()->DoScrollbarH(&((char *)pColor)[i], &Button, Color[i], &HandleColor);
	}

	if(OriginalColor != Color)
	{
		*pColor = Color.Pack(Alpha);
	}
	return PrevPackedColor != *pColor;
}
