/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/dbg.h>
#include <base/log.h>
#include <base/time.h>

#include <engine/engine.h>
#include <engine/favorites.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/gfx/image_manipulation.h>
#include <engine/keys.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/shared/localization.h>
#include <engine/textrender.h>

#include <game/client/animstate.h>
#include <game/client/components/countryflags.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/localization.h>

static constexpr ColorRGBA HIGHLIGHTED_TEXT_COLOR = ColorRGBA(0.4f, 0.4f, 1.0f, 1.0f);

static ColorRGBA PlayerBackgroundColor(bool Friend, bool Clan, bool Afk, bool InSelectedServer, bool Inside)
{
	static const ColorRGBA COLORS[] = {ColorRGBA(0.5f, 1.0f, 0.5f), ColorRGBA(0.4f, 0.4f, 1.0f), ColorRGBA(0.75f, 0.75f, 0.75f)};
	static const ColorRGBA COLORS_AFK[] = {ColorRGBA(1.0f, 1.0f, 0.5f), ColorRGBA(0.4f, 0.75f, 1.0f), ColorRGBA(0.6f, 0.6f, 0.6f)};
	int i;
	if(Friend)
		i = 0;
	else if(Clan)
		i = 1;
	else
		i = 2;
	return (Afk ? COLORS_AFK[i] : COLORS[i]).WithAlpha(0.3f + (Inside ? 0.15f : 0.0f) + (InSelectedServer ? 0.12f : 0.0f));
}

template<size_t N>
static void FormatServerbrowserPing(char (&aBuffer)[N], const CServerInfo *pInfo)
{
	if(!pInfo->m_LatencyIsEstimated)
	{
		str_format(aBuffer, sizeof(aBuffer), "%d", pInfo->m_Latency);
		return;
	}
	static const char *const LOCATION_NAMES[CServerInfo::NUM_LOCS] = {
		"", // LOC_UNKNOWN
		Localizable("AFR"), // LOC_AFRICA
		Localizable("ASI"), // LOC_ASIA
		Localizable("AUS"), // LOC_AUSTRALIA
		Localizable("EUR"), // LOC_EUROPE
		Localizable("NA"), // LOC_NORTH_AMERICA
		Localizable("SA"), // LOC_SOUTH_AMERICA
		Localizable("CHN"), // LOC_CHINA
	};
	dbg_assert(0 <= pInfo->m_Location && pInfo->m_Location < CServerInfo::NUM_LOCS, "location out of range");
	str_copy(aBuffer, Localize(LOCATION_NAMES[pInfo->m_Location]));
}

static ColorRGBA GetPingTextColor(int Latency)
{
	return color_cast<ColorRGBA>(ColorHSLA((300.0f - std::clamp(Latency, 0, 300)) / 1000.0f, 1.0f, 0.5f));
}

	void CMenus::RenderServerbrowserServerList(CUIRect View, bool &WasListboxItemActivated)
	{
		static CListBox s_ListBox;
		const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
		s_ListBox.SetDrawDefaultHighlight(!LiquidGlass);
		s_ListBox.DoAutoSpacing(LiquidGlass ? TClientLiquidGlass::Px(4.0f) : 0.0f);
		if(LiquidGlass)
		{
			s_ListBox.SetScrollbarWidth(TClientLiquidGlass::Px(14.0f));
			s_ListBox.SetScrollbarMargin(TClientLiquidGlass::Px(4.0f));
		}
		else
		{
			s_ListBox.SetScrollbarWidth(20.0f);
			s_ListBox.SetScrollbarMargin(5.0f);
		}

		CUIRect Headers;
		// 表头和列表原来是两块独立玻璃面，中间还有缝，看着像两个框硬拼在一起。
		// 现在整块面板画一次，表头只额外加一条亮带和一条分隔线。
		const CUIRect Panel = View;
		View.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(36.0f) : ms_ListheaderHeight, &Headers, &View);
		if(LiquidGlass)
		{
				// 原稿 list-panel：18px 圆角、深色卡片底、表头 36px 带一条分隔线。
				const float PanelRounding = TClientLiquidGlass::Px(18.0f);
				TClientLiquidGlass::DrawSurface(Graphics(), Panel, TClientLiquidGlass::ESurface::PANEL_DEEP, IGraphics::CORNER_ALL, PanelRounding);
				const ColorRGBA HeaderTint(1.0f, 1.0f, 1.0f, 0.032f);
				TClientLiquidGlass::DrawRoundedGradient(Graphics(), Headers, HeaderTint, HeaderTint, HeaderTint, HeaderTint, IGraphics::CORNER_T, PanelRounding);
				Graphics()->DrawRect(
					Panel.x + TClientLiquidGlass::Px(14.0f),
					Headers.y + Headers.h - TClientLiquidGlass::Px(0.8f),
					std::max(0.0f, Panel.w - TClientLiquidGlass::Px(28.0f)),
					TClientLiquidGlass::Px(0.8f),
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_NONE, 0.0f);
		}
		else
			Headers.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), IGraphics::CORNER_T, 5.0f);
		Headers.VSplitRight(s_ListBox.ScrollbarWidthMax(), &Headers, nullptr);
		if(LiquidGlass)
			Headers.VMargin(TClientLiquidGlass::Px(8.0f), &Headers);
		else
			View.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.15f), IGraphics::CORNER_NONE, 0.0f);

	struct SColumn
	{
		int m_Id;
		int m_Sort;
		const char *m_pCaption;
		int m_Direction;
		float m_Width;
		CUIRect m_Rect;
	};

	enum
	{
		COL_FLAG_LOCK = 0,
		COL_FLAG_FAV,
		COL_COMMUNITY,
		COL_NAME,
		COL_GAMETYPE,
		COL_MAP,
		COL_FRIENDS,
		COL_PLAYERS,
		COL_PING,
	};

	enum
	{
		UI_ELEM_LOCK_ICON = 0,
		UI_ELEM_FAVORITE_ICON,
		UI_ELEM_NAME_1,
		UI_ELEM_NAME_2,
		UI_ELEM_NAME_3,
		UI_ELEM_GAMETYPE,
		UI_ELEM_MAP_1,
		UI_ELEM_MAP_2,
		UI_ELEM_MAP_3,
		UI_ELEM_FINISH_ICON,
		UI_ELEM_PLAYERS,
		UI_ELEM_FRIEND_ICON,
		UI_ELEM_PING,
		UI_ELEM_KEY_ICON,
		NUM_UI_ELEMS,
	};

		const float ScaleCol = LiquidGlass ? TClientLiquidGlass::Px(1.0f) : 1.0f;
		const float ClickableIconSpace = 20.0f * ScaleCol;

		SColumn aCols[] = {
			{-1, -1, "", -1, 2.0f * ScaleCol, {0}},
			{COL_FLAG_LOCK, -1, "", -1, 14.0f * ScaleCol, {0}},
			{COL_FLAG_FAV, IServerBrowser::SORT_FAVORITES, "", -1, ClickableIconSpace, {0}},
			{COL_COMMUNITY, -1, "", -1, (LiquidGlass ? 26.0f : 28.0f) * ScaleCol, {0}},
			{COL_NAME, IServerBrowser::SORT_NAME, Localizable("Name"), 0, 50.0f * ScaleCol, {0}},
			{COL_GAMETYPE, IServerBrowser::SORT_GAMETYPE, Localizable("Type"), 1, (LiquidGlass ? 74.0f : 50.0f) * ScaleCol, {0}},
			{COL_MAP, IServerBrowser::SORT_MAP, Localizable("Map"), 1, (LiquidGlass ? 135.0f : 120.0f) * ScaleCol, {0}},
			{COL_FRIENDS, IServerBrowser::SORT_NUMFRIENDS, "", 1, ClickableIconSpace, {0}},
			{COL_PLAYERS, IServerBrowser::SORT_NUMPLAYERS, Localizable("Players"), 1, 60.0f * ScaleCol, {0}},
			{-1, -1, "", 1, 4.0f * ScaleCol, {0}},
			{COL_PING, IServerBrowser::SORT_PING, Localizable("Ping"), 1, (LiquidGlass ? 62.0f : 40.0f) * ScaleCol, {0}},
		};

		const int NumCols = std::size(aCols);
		static constexpr int aResizableColumnIds[] = {COL_NAME, COL_GAMETYPE, COL_MAP, COL_PLAYERS, COL_PING};
		const float aDefaultColumnWidths[] = {50.0f * ScaleCol, (LiquidGlass ? 74.0f : 50.0f) * ScaleCol, (LiquidGlass ? 135.0f : 120.0f) * ScaleCol, 60.0f * ScaleCol, (LiquidGlass ? 62.0f : 40.0f) * ScaleCol};
		const float aMinimumColumnWidths[] = {45.0f * ScaleCol, 45.0f * ScaleCol, 70.0f * ScaleCol, 45.0f * ScaleCol, (LiquidGlass ? 54.0f : 35.0f) * ScaleCol};
		// 缓存未乘 ScaleCol 的基准列宽，保证切换分辨率/窄屏缩放时当帧同步生效。
		static float s_aColumnWidthOverrides[std::size(aResizableColumnIds)] = {};
		static char s_aLoadedColumnWidths[sizeof(g_Config.m_TcBrColumnWidths)] = "";
		if(str_comp(s_aLoadedColumnWidths, g_Config.m_TcBrColumnWidths) != 0)
		{
			std::fill(std::begin(s_aColumnWidthOverrides), std::end(s_aColumnWidthOverrides), 0.0f);
			const char *pWidthToken = g_Config.m_TcBrColumnWidths;
			char aWidthToken[16];
			int WidthIndex = 0;
			while(WidthIndex < (int)std::size(s_aColumnWidthOverrides) && (pWidthToken = str_next_token(pWidthToken, ",", aWidthToken, sizeof(aWidthToken))))
			{
				const int Width = str_toint(aWidthToken);
				if(Width >= 35 && Width <= 1200)
					s_aColumnWidthOverrides[WidthIndex] = static_cast<float>(Width);
				++WidthIndex;
			}
			str_copy(s_aLoadedColumnWidths, g_Config.m_TcBrColumnWidths);
		}

		auto FindColumn = [&](int Id) -> SColumn * {
			for(SColumn &Column : aCols)
			{
				if(Column.m_Id == Id)
					return &Column;
			}
			return nullptr;
		};
		for(int WidthIndex = 0; WidthIndex < (int)std::size(aResizableColumnIds); ++WidthIndex)
		{
			SColumn *pColumn = FindColumn(aResizableColumnIds[WidthIndex]);
			if(pColumn)
			{
				float DefaultWidth = aDefaultColumnWidths[WidthIndex];
				if(aResizableColumnIds[WidthIndex] == COL_MAP)
					DefaultWidth = std::max(aMinimumColumnWidths[WidthIndex], (LiquidGlass ? 135.0f : 120.0f) * ScaleCol + (Headers.w - 480.0f * ScaleCol) / 8.0f);
				pColumn->m_Width = LiquidGlass && s_aColumnWidthOverrides[WidthIndex] > 0.0f ? std::max(aMinimumColumnWidths[WidthIndex], s_aColumnWidthOverrides[WidthIndex] * ScaleCol) : DefaultWidth;
			}
		}

		// 规范 §7.2 窄屏列宽预算：为 COL_NAME 预留最小可读宽度，仅在本帧压缩右侧可伸缩列，不改写用户配置。
		{
			float FixedAndGapWidth = 0.0f;
			for(int i = 0; i < NumCols; ++i)
			{
				if(aCols[i].m_Direction == -1)
				{
					FixedAndGapWidth += aCols[i].m_Width;
					if(i + 1 < NumCols)
						FixedAndGapWidth += 2.0f * ScaleCol;
				}
				else if(aCols[i].m_Direction == 1)
				{
					FixedAndGapWidth += 2.0f * ScaleCol;
					const int Id = aCols[i].m_Id;
					if(Id != COL_GAMETYPE && Id != COL_MAP && Id != COL_PLAYERS && Id != COL_PING)
						FixedAndGapWidth += aCols[i].m_Width;
				}
			}
			const float MinNameWidth = std::min((LiquidGlass ? 140.0f : 90.0f) * ScaleCol, std::max(0.0f, Headers.w * 0.30f));
			const float MaxRightResizableTotal = std::max(0.0f, Headers.w - FixedAndGapWidth - MinNameWidth);
			float RightResizableTotal = 0.0f;
			float RightMinTotal = 0.0f;
			for(int WidthIndex = 1; WidthIndex < (int)std::size(aResizableColumnIds); ++WidthIndex)
			{
				if(const SColumn *pColumn = FindColumn(aResizableColumnIds[WidthIndex]))
				{
					RightResizableTotal += pColumn->m_Width;
					RightMinTotal += aMinimumColumnWidths[WidthIndex];
				}
			}
			if(RightResizableTotal > MaxRightResizableTotal && RightResizableTotal > 0.0f)
			{
				if(MaxRightResizableTotal >= RightMinTotal)
				{
					const float Excess = RightResizableTotal - MaxRightResizableTotal;
					const float Slack = RightResizableTotal - RightMinTotal;
					for(int WidthIndex = 1; WidthIndex < (int)std::size(aResizableColumnIds); ++WidthIndex)
					{
						if(SColumn *pColumn = FindColumn(aResizableColumnIds[WidthIndex]))
						{
							const float ColSlack = std::max(0.0f, pColumn->m_Width - aMinimumColumnWidths[WidthIndex]);
							if(Slack > 0.0f)
								pColumn->m_Width -= Excess * (ColSlack / Slack);
						}
					}
				}
				else if(RightMinTotal > 0.0f)
				{
					const float Factor = MaxRightResizableTotal / RightMinTotal;
					for(int WidthIndex = 1; WidthIndex < (int)std::size(aResizableColumnIds); ++WidthIndex)
					{
						if(SColumn *pColumn = FindColumn(aResizableColumnIds[WidthIndex]))
							pColumn->m_Width = aMinimumColumnWidths[WidthIndex] * Factor;
					}
				}
			}
		}

		// do layout
		for(int i = 0; i < NumCols; i++)
		{
			if(aCols[i].m_Direction == -1)
			{
				Headers.VSplitLeft(aCols[i].m_Width, &aCols[i].m_Rect, &Headers);

				if(i + 1 < NumCols)
				{
					Headers.VSplitLeft(2.0f * ScaleCol, nullptr, &Headers);
				}
			}
		}

		for(int i = NumCols - 1; i >= 0; i--)
		{
			if(aCols[i].m_Direction == 1)
			{
				Headers.VSplitRight(aCols[i].m_Width, &Headers, &aCols[i].m_Rect);
				Headers.VSplitRight(2.0f * ScaleCol, &Headers, nullptr);
			}
		}

		for(auto &Col : aCols)
		{
			if(Col.m_Direction == 0)
				Col.m_Rect = Headers;
		}


		const bool PlayersOrPing = (g_Config.m_BrSort == IServerBrowser::SORT_NUMPLAYERS || g_Config.m_BrSort == IServerBrowser::SORT_PING);

		// do headers
		for(const auto &Col : aCols)
		{
			int Checked = g_Config.m_BrSort == Col.m_Sort;
			if(PlayersOrPing && g_Config.m_BrSortOrder == 2 && (Col.m_Sort == IServerBrowser::SORT_NUMPLAYERS || Col.m_Sort == IServerBrowser::SORT_PING))
				Checked = 2;

				if(LiquidGlass)
				{
					if(Col.m_pCaption[0] != '\0')
					{
						CUIRect HeaderTextRect = Col.m_Rect;
						HeaderTextRect.VMargin(TClientLiquidGlass::Px(5.0f), &HeaderTextRect);
						char aHeader[64];
						if(Checked)
							str_format(aHeader, sizeof(aHeader), "%s %s", Localize(Col.m_pCaption), g_Config.m_BrSortOrder == 1 ? "↑" : "↓");
						else
							str_copy(aHeader, Localize(Col.m_pCaption));
						TextRender()->TextColor(Checked ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.94f) : ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
						const int Align = (Col.m_Id == COL_PLAYERS || Col.m_Id == COL_PING) ? TEXTALIGN_MR : TEXTALIGN_ML;
						SLabelProperties HeaderProps;
						HeaderProps.m_MaxWidth = std::max(0.0f, HeaderTextRect.w);
						HeaderProps.m_EllipsisAtEnd = true;
						Ui()->DoLabel(&HeaderTextRect, aHeader, TClientLiquidGlass::Px(11.0f), Align, HeaderProps);
						TextRender()->TextColor(TextRender()->DefaultTextColor());
					}
				if(Ui()->DoButtonLogic(&Col.m_Id, Checked, &Col.m_Rect, BUTTONFLAG_LEFT) && Col.m_Sort != -1)
				{
					if(g_Config.m_BrSort == Col.m_Sort)
						g_Config.m_BrSortOrder = (g_Config.m_BrSortOrder + 1) % (PlayersOrPing ? 3 : 2);
					else
						g_Config.m_BrSortOrder = 0;
					g_Config.m_BrSort = Col.m_Sort;
				}
			}
			else if(DoButton_GridHeader(&Col.m_Id, Localize(Col.m_pCaption), Checked, &Col.m_Rect))
			{
				if(Col.m_Sort != -1)
				{
					if(g_Config.m_BrSort == Col.m_Sort)
						g_Config.m_BrSortOrder = (g_Config.m_BrSortOrder + 1) % (PlayersOrPing ? 3 : 2);
					else
						g_Config.m_BrSortOrder = 0;
					g_Config.m_BrSort = Col.m_Sort;
				}
			}

			if(Col.m_Id == COL_FRIENDS)
			{
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
				TextRender()->TextColor(LiquidGlass ? ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f) : TextRender()->DefaultTextColor());
				Ui()->DoLabel(&Col.m_Rect, FontIcon::HEART, LiquidGlass ? TClientLiquidGlass::Px(11.5f) : 14.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->SetRenderFlags(0);
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			}
			else if(Col.m_Id == COL_FLAG_FAV)
			{
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
				TextRender()->TextColor(LiquidGlass ? ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f) : TextRender()->DefaultTextColor());
				Ui()->DoLabel(&Col.m_Rect, FontIcon::STAR, LiquidGlass ? TClientLiquidGlass::Px(11.5f) : 14.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->SetRenderFlags(0);
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			}
		}

		if(LiquidGlass)
		{
			static CButtonContainer s_aColumnResizeButtons[std::size(aResizableColumnIds) - 1];
			static int s_ActiveResizeBoundary = -1;
			static float s_ResizeStartX = 0.0f;
			static float s_ResizeStartLeft = 0.0f;
			static float s_ResizeStartRight = 0.0f;
			auto SaveColumnWidths = [&]() {
				str_format(g_Config.m_TcBrColumnWidths, sizeof(g_Config.m_TcBrColumnWidths), "%d,%d,%d,%d,%d",
					static_cast<int>(s_aColumnWidthOverrides[0] + 0.5f),
					static_cast<int>(s_aColumnWidthOverrides[1] + 0.5f),
					static_cast<int>(s_aColumnWidthOverrides[2] + 0.5f),
					static_cast<int>(s_aColumnWidthOverrides[3] + 0.5f),
					static_cast<int>(s_aColumnWidthOverrides[4] + 0.5f));
				str_copy(s_aLoadedColumnWidths, g_Config.m_TcBrColumnWidths);
			};

			for(int BoundaryIndex = 0; BoundaryIndex < (int)std::size(s_aColumnResizeButtons); ++BoundaryIndex)
			{
				SColumn *pLeftColumn = FindColumn(aResizableColumnIds[BoundaryIndex]);
				SColumn *pRightColumn = FindColumn(aResizableColumnIds[BoundaryIndex + 1]);
				if(!pLeftColumn || !pRightColumn || pLeftColumn->m_Rect.w + pRightColumn->m_Rect.w < aMinimumColumnWidths[BoundaryIndex] + aMinimumColumnWidths[BoundaryIndex + 1])
					continue;

					CUIRect ResizeHandle;
					ResizeHandle.x = pLeftColumn->m_Rect.x + pLeftColumn->m_Rect.w - TClientLiquidGlass::Px(4.0f);
					ResizeHandle.y = Headers.y + TClientLiquidGlass::Px(6.0f);
					ResizeHandle.w = TClientLiquidGlass::Px(8.0f);
					ResizeHandle.h = Headers.h - TClientLiquidGlass::Px(12.0f);
				bool Clicked = false;
				bool Abrupted = false;
				const int Result = Ui()->DoDraggableButtonLogic(&s_aColumnResizeButtons[BoundaryIndex], 0, &ResizeHandle, &Clicked, &Abrupted);
				if(Result == 1)
				{
					if(s_ActiveResizeBoundary == -1)
					{
						s_ActiveResizeBoundary = BoundaryIndex;
						s_ResizeStartX = Ui()->MouseX();
						s_ResizeStartLeft = pLeftColumn->m_Rect.w;
						s_ResizeStartRight = pRightColumn->m_Rect.w;
					}
					if(s_ActiveResizeBoundary == BoundaryIndex)
					{
						const float PairWidth = s_ResizeStartLeft + s_ResizeStartRight;
						const float NewLeftWidth = std::clamp(s_ResizeStartLeft + Ui()->MouseX() - s_ResizeStartX,
							aMinimumColumnWidths[BoundaryIndex], PairWidth - aMinimumColumnWidths[BoundaryIndex + 1]);
						pLeftColumn->m_Width = NewLeftWidth;
						pRightColumn->m_Width = PairWidth - NewLeftWidth;
						const float InvScaleCol = 1.0f / std::max(0.01f, ScaleCol);
						s_aColumnWidthOverrides[BoundaryIndex] = pLeftColumn->m_Width * InvScaleCol;
						s_aColumnWidthOverrides[BoundaryIndex + 1] = pRightColumn->m_Width * InvScaleCol;
					}
				}
				if(Clicked)
				{
					if(s_ActiveResizeBoundary == BoundaryIndex)
						SaveColumnWidths();
					s_ActiveResizeBoundary = -1;
				}
				if(Abrupted)
					s_ActiveResizeBoundary = -1;
				if(Result == 1 && Clicked && !Abrupted && std::abs(Ui()->MouseX() - s_ResizeStartX) <= 2.0f && Ui()->DoDoubleClickLogic(&s_aColumnResizeButtons[BoundaryIndex]))
				{
					std::fill(std::begin(s_aColumnWidthOverrides), std::end(s_aColumnWidthOverrides), 0.0f);
					g_Config.m_TcBrColumnWidths[0] = '\0';
					s_aLoadedColumnWidths[0] = '\0';
					s_ActiveResizeBoundary = -1;
				}

					const bool Highlight = Ui()->HotItem() == &s_aColumnResizeButtons[BoundaryIndex] || s_ActiveResizeBoundary == BoundaryIndex;
					const float HandleWidth = Highlight ? TClientLiquidGlass::Px(3.0f) : TClientLiquidGlass::Px(2.0f);
					const float HandleHeight = Highlight ? TClientLiquidGlass::Px(22.0f) : TClientLiquidGlass::Px(14.0f);
					const float HandleX = ResizeHandle.x + (ResizeHandle.w - HandleWidth) / 2.0f;
					const float HandleY = Headers.y + (Headers.h - HandleHeight) / 2.0f;
					Graphics()->DrawRect(HandleX, HandleY, HandleWidth, HandleHeight,
						Highlight ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.95f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f), IGraphics::CORNER_ALL, HandleWidth / 2.0f);
				}
			}


	int NumServers = ServerBrowser()->NumSortedServers();
	static std::vector<int> s_vCustomCategoryServers;
	s_vCustomCategoryServers.clear();
	const bool FilterCustomCategory = LiquidGlass && m_MenuPage == PAGE_INTERNET && m_aBrowserCustomFilter[0] != '\0';
	if(FilterCustomCategory)
	{
		for(int ServerIndex = 0; ServerIndex < ServerBrowser()->NumSortedServers(); ++ServerIndex)
		{
			const CServerInfo *pServer = ServerBrowser()->SortedGet(ServerIndex);
			if(str_utf8_find_nocase(pServer->m_aName, m_aBrowserCustomFilter) ||
				str_utf8_find_nocase(pServer->m_aMap, m_aBrowserCustomFilter) ||
				str_utf8_find_nocase(pServer->m_aGameType, m_aBrowserCustomFilter))
				s_vCustomCategoryServers.push_back(ServerIndex);
		}
		NumServers = static_cast<int>(s_vCustomCategoryServers.size());
	}

	// display important messages in the middle of the screen so no
	// users misses it
	{
		if(!ServerBrowser()->NumServers() && ServerBrowser()->IsGettingServerlist())
		{
			Ui()->DoLabel(&View, Localize("Getting server list from master server"), 16.0f, TEXTALIGN_MC);
		}
		else if(!ServerBrowser()->NumServers())
		{
			if(ServerBrowser()->GetCurrentType() == IServerBrowser::TYPE_LAN)
			{
				CUIRect Label, Button;
				View.HMargin((View.h - (16.0f + 18.0f + 8.0f)) / 2.0f, &Label);
				Label.HSplitTop(16.0f, &Label, &Button);
				Button.HSplitTop(8.0f, nullptr, &Button);
				Button.VMargin((Button.w - 320.0f) / 2.0f, &Button);
				char aBuf[128];
				str_format(aBuf, sizeof(aBuf), Localize("No local servers found (ports %d-%d)"), IServerBrowser::LAN_PORT_BEGIN, IServerBrowser::LAN_PORT_END);
				Ui()->DoLabel(&Label, aBuf, 16.0f, TEXTALIGN_MC);
				static CButtonContainer s_StartLocalServerButton;
				if(DoButton_Menu(&s_StartLocalServerButton, Localize("Start and connect to local server"), 0, &Button))
				{
					if(GameClient()->m_LocalServer.IsServerRunning())
					{
						RefreshBrowserTab(true);
						Connect("localhost");
					}
					else if(GameClient()->m_LocalServer.RunServer({}))
					{
						Connect("localhost");
					}
				}
			}
			else if(ServerBrowser()->IsServerlistError())
			{
				Ui()->DoLabel(&View, Localize("Could not get server list from master server"), 16.0f, TEXTALIGN_MC);
			}
			else
			{
				Ui()->DoLabel(&View, Localize("No servers found"), 16.0f, TEXTALIGN_MC);
			}
		}
		else if(ServerBrowser()->NumServers() && !NumServers)
		{
			CUIRect Label, ResetButton;
			View.HMargin((View.h - (16.0f + 18.0f + 8.0f)) / 2.0f, &Label);
			Label.HSplitTop(16.0f, &Label, &ResetButton);
			ResetButton.HSplitTop(8.0f, nullptr, &ResetButton);
			ResetButton.VMargin((ResetButton.w - 200.0f) / 2.0f, &ResetButton);
				Ui()->DoLabel(&Label, Localize("No servers match your filter criteria"), 16.0f, TEXTALIGN_MC);
				static CButtonContainer s_ResetButton;
				if(DoButton_Menu(&s_ResetButton, Localize("Reset filter"), 0, &ResetButton))
				{
					ResetServerbrowserFilters();
				}
		}
	}

		s_ListBox.SetActive(!Ui()->IsPopupOpen());
		// 原稿行是 12px 圆角卡片、内距 9x6、行间 4：玻璃模式下行高放大并保留卡片外距
		const float ListRowHeight = LiquidGlass ? TClientLiquidGlass::Px(36.0f) : ms_ListheaderHeight;
		CUIRect ListView = View;
		if(LiquidGlass)
			ListView.Margin(TClientLiquidGlass::Px(6.0f), &ListView);
		s_ListBox.DoStart(ListRowHeight, NumServers, 1, 3, -1, &ListView, false);

		if(m_ServerBrowserShouldRevealSelection)
		{
			s_ListBox.ScrollToSelected();
			m_ServerBrowserShouldRevealSelection = false;
		}
		m_SelectedIndex = -1;

		const auto &&RenderBrowserIcons = [this](CUIElement::SUIElementRect &UIRect, CUIRect *pRect, const ColorRGBA &TextColor, const ColorRGBA &TextOutlineColor, const char *pText, int TextAlign, bool SmallFont = false) {
			const float FontSize = SmallFont ? 6.0f : 14.0f;
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(TextColor);
			TextRender()->TextOutlineColor(TextOutlineColor);
			Ui()->DoLabelStreamed(UIRect, pRect, pText, FontSize, TextAlign);
			TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		};

		std::vector<CUIElement *> &vpServerBrowserUiElements = m_avpServerBrowserUiElements[ServerBrowser()->GetCurrentType()];
		if(vpServerBrowserUiElements.size() < (size_t)NumServers)
			vpServerBrowserUiElements.resize(NumServers, nullptr);

		static const void *s_pFavClickedAddress = nullptr;
		(void)s_pFavClickedAddress;

			for(int ListIndex = 0; ListIndex < NumServers; ++ListIndex)
			{
				const int ServerIndex = FilterCustomCategory ? s_vCustomCategoryServers[ListIndex] : ListIndex;
				const CServerInfo *pItem = ServerBrowser()->SortedGet(ServerIndex);
				const CCommunity *pCommunity = ServerBrowser()->Community(pItem->m_aCommunityId);

				if(vpServerBrowserUiElements[ListIndex] == nullptr)
				{
					vpServerBrowserUiElements[ListIndex] = Ui()->GetNewUIElement(NUM_UI_ELEMS);
				}
				CUIElement *pUiElement = vpServerBrowserUiElements[ListIndex];

				const CListboxItem ListItem = s_ListBox.DoNextItem(pItem, str_comp(pItem->m_aAddress, g_Config.m_UiServerAddress) == 0);
				if(ListItem.m_Selected)
					m_SelectedIndex = ServerIndex;

	if(!ListItem.m_Visible)
				{
					// reset active item, if not visible
					if(Ui()->CheckActiveItem(pItem))
						Ui()->SetActiveItem(nullptr);

					// don't render invisible items
					continue;
				}

				// 原稿 srv-row：12px 圆角卡片行，悬停浅底、选中强调色淡底 + 整圈亮边。
					if(LiquidGlass)
					{
						CUIRect RowRect = ListItem.m_Rect;
						const float RowRounding = TClientLiquidGlass::Px(12.0f);
						const bool RowSelected = str_comp(pItem->m_aAddress, g_Config.m_UiServerAddress) == 0;
						const bool RowHot = Ui()->HotItem() == pItem;
						if(RowSelected)
						{
							TClientLiquidGlass::DrawOutlinedPill(Graphics(), RowRect,
								TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.22f),
								ColorRGBA(1.0f, 1.0f, 1.0f, 0.38f),
								IGraphics::CORNER_ALL, RowRounding, 1.0f);
						}
						else if(RowHot)
							RowRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_ALL, RowRounding);
					}

			const float FontSize = LiquidGlass ? TClientLiquidGlass::Px(12.5f) : 12.0f;
			char aTemp[64];
			for(const auto &Col : aCols)
			{
				CUIRect Button;
				Button.x = Col.m_Rect.x;
				Button.y = ListItem.m_Rect.y;
				Button.h = ListItem.m_Rect.h;
				Button.w = Col.m_Rect.w;

				const int Id = Col.m_Id;
				if(Id == COL_FLAG_LOCK)
				{
					if(pItem->m_Flags & SERVER_FLAG_PASSWORD)
					{
						RenderBrowserIcons(*pUiElement->Rect(UI_ELEM_LOCK_ICON), &Button, ColorRGBA(0.75f, 0.75f, 0.75f, 1.0f), TextRender()->DefaultTextOutlineColor(), FontIcon::LOCK, TEXTALIGN_MC);
					}
					else if(pItem->m_RequiresLogin)
					{
						RenderBrowserIcons(*pUiElement->Rect(UI_ELEM_KEY_ICON), &Button, ColorRGBA(0.75f, 0.75f, 0.75f, 1.0f), TextRender()->DefaultTextOutlineColor(), FontIcon::KEY, TEXTALIGN_MC);
					}
				}
				else if(Id == COL_FLAG_FAV)
				{
					if(LiquidGlass)
					{
						// 玻璃模式下星标可直接点击收藏，悬停略微放大
						const void *pStarId = &pItem->m_Favorite;
						const bool StarHot = Ui()->HotItem() == pStarId;
						const bool IsFav = pItem->m_Favorite != TRISTATE::NONE;
						CUIRect StarRect = Button;
						if(StarHot)
							StarRect = TClientLiquidGlass::ScaleRectCenter(StarRect, 1.22f);
						const ColorRGBA StarColor = IsFav ? ColorRGBA(1.0f, 0.85f, 0.3f, 1.0f) : ColorRGBA(0.886f, 0.910f, 0.949f, StarHot ? 0.75f : 0.28f);
						TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
						TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
						TextRender()->TextColor(StarColor);
						Ui()->DoLabel(&StarRect, FontIcon::STAR, TClientLiquidGlass::Px(12.5f), TEXTALIGN_MC);
						TextRender()->TextColor(TextRender()->DefaultTextColor());
						TextRender()->SetRenderFlags(0);
						TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
						if(Ui()->DoButtonLogic(pStarId, 0, &Button, BUTTONFLAG_LEFT))
						{
							if(IsFav)
								Favorites()->Remove(pItem->m_aAddresses, pItem->m_NumAddresses);
							else
							{
								Favorites()->Add(pItem->m_aAddresses, pItem->m_NumAddresses);
								if(g_Config.m_UiPage == PAGE_LAN)
									Favorites()->AllowPing(pItem->m_aAddresses, pItem->m_NumAddresses, true);
							}
							Client()->ServerBrowserUpdate();
						}
					}
					else if(pItem->m_Favorite != TRISTATE::NONE)
					{
						RenderBrowserIcons(*pUiElement->Rect(UI_ELEM_FAVORITE_ICON), &Button, ColorRGBA(1.0f, 0.85f, 0.3f, 1.0f), TextRender()->DefaultTextOutlineColor(), FontIcon::STAR, TEXTALIGN_MC);
					}
				}
				else if(Id == COL_COMMUNITY)
				{
					if(pCommunity != nullptr)
					{
						const CCommunityIcon *pIcon = m_CommunityIcons.Find(pCommunity->Id());
						if(pIcon != nullptr)
						{
							// CCommunityIcons::Render 会自己把矩形重算成 w = 2h 的横条，
							// 传方形进去也没用。这里直接画贴图，才能真正控制成方形徽标。
							CUIRect CommunityIcon = Button;
							const float IconSide = LiquidGlass ? TClientLiquidGlass::Px(15.0f) : std::min(Button.w, Button.h) * 0.94f;
							CommunityIcon.x += (CommunityIcon.w - IconSide) / 2.0f;
							CommunityIcon.y += (CommunityIcon.h - IconSide) / 2.0f;
							CommunityIcon.w = IconSide;
							CommunityIcon.h = IconSide;
							m_CommunityIcons.RenderExact(pIcon, CommunityIcon, true);
							Ui()->DoButtonLogic(&pItem->m_aCommunityId, 0, &CommunityIcon, BUTTONFLAG_NONE);
							GameClient()->m_Tooltips.DoToolTip(&pItem->m_aCommunityId, &CommunityIcon, pCommunity->Name());
						}
					}
				}
				else if(Id == COL_NAME)
				{
					Button.VSplitRight(LiquidGlass ? TClientLiquidGlass::Px(5.0f) : 2.0f, &Button, nullptr);
					SLabelProperties Props;
					Props.m_MaxWidth = std::max(0.0f, Button.w);
					Props.m_EllipsisAtEnd = LiquidGlass;
					Props.m_StopAtEnd = true;
					Props.m_EnableWidthCheck = false;
					bool Printed = false;
					if(g_Config.m_BrFilterString[0] && (pItem->m_QuickSearchHit & IServerBrowser::QUICK_SERVERNAME))
						Printed = PrintHighlighted(pItem->m_aName, [&](const char *pFilteredStr, const int FilterLen) {
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_NAME_1), &Button, pItem->m_aName, FontSize, TEXTALIGN_ML, Props, (int)(pFilteredStr - pItem->m_aName));
							TextRender()->TextColor(HIGHLIGHTED_TEXT_COLOR);
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_NAME_2), &Button, pFilteredStr, FontSize, TEXTALIGN_ML, Props, FilterLen, &pUiElement->Rect(UI_ELEM_NAME_1)->m_Cursor);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_NAME_3), &Button, pFilteredStr + FilterLen, FontSize, TEXTALIGN_ML, Props, -1, &pUiElement->Rect(UI_ELEM_NAME_2)->m_Cursor);
						});
					if(!Printed)
						Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_NAME_1), &Button, pItem->m_aName, FontSize, TEXTALIGN_ML, Props);
				}
					else if(Id == COL_GAMETYPE)
					{
						if(LiquidGlass)
						{
							// 规范 §5.14 mode-tag：宽度按文字紧包，内距 2px 8px，全圆，11px
							const float TagFont = TClientLiquidGlass::Px(10.5f);
							const float TextW = TextRender()->TextWidth(TagFont, pItem->m_aGameType);
							CUIRect Tag = Button;
							Tag.HMargin((Button.h - TClientLiquidGlass::Px(20.0f)) * 0.5f, &Tag);
							Tag.x += TClientLiquidGlass::Px(3.0f);
							Tag.w = std::min(std::max(0.0f, Button.w - TClientLiquidGlass::Px(6.0f)), TextW + TClientLiquidGlass::Px(14.0f));
							Tag.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.085f), IGraphics::CORNER_ALL, Tag.h * 0.5f);
							CUIRect TagText = Tag;
							TagText.VMargin(TClientLiquidGlass::Px(5.0f), &TagText);
							SLabelProperties Props;
							Props.m_MaxWidth = std::max(0.0f, TagText.w);
							Props.m_EllipsisAtEnd = true;
							Props.m_StopAtEnd = true;
							Props.m_EnableWidthCheck = false;
							TextRender()->TextColor(g_Config.m_UiColorizeGametype ? pItem->m_GametypeColor : ColorRGBA(0.949f, 0.957f, 0.980f, 0.84f));
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_GAMETYPE), &TagText, pItem->m_aGameType, TagFont, TEXTALIGN_MC, Props);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
						}
					else
					{
						SLabelProperties Props;
						Props.m_MaxWidth = std::max(0.0f, Button.w);
						Props.m_StopAtEnd = true;
						Props.m_EnableWidthCheck = false;
						if(g_Config.m_UiColorizeGametype)
						{
							TextRender()->TextColor(pItem->m_GametypeColor);
						}
						Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_GAMETYPE), &Button, pItem->m_aGameType, FontSize, TEXTALIGN_ML, Props);
						TextRender()->TextColor(TextRender()->DefaultTextColor());
					}
				}
					else if(Id == COL_MAP)
					{
						if(LiquidGlass)
						{
							Button.VMargin(TClientLiquidGlass::Px(5.0f), &Button);
							if(g_Config.m_BrIndicateFinished && pItem->m_HasRank == CServerInfo::RANK_RANKED)
							{
								CUIRect Icon;
								Button.VSplitLeft(TClientLiquidGlass::Px(16.0f), &Icon, &Button);
								Button.VSplitLeft(TClientLiquidGlass::Px(3.0f), nullptr, &Button);
								RenderBrowserIcons(*pUiElement->Rect(UI_ELEM_FINISH_ICON), &Icon, TextRender()->DefaultTextColor(), TextRender()->DefaultTextOutlineColor(), FontIcon::FLAG_CHECKERED, TEXTALIGN_MC);
							}
						}
						else
						{
							CUIRect Icon;
							Button.VMargin(4.0f * ScaleCol, &Button);
							Button.VSplitLeft(Button.h, &Icon, &Button);
							if(g_Config.m_BrIndicateFinished && pItem->m_HasRank == CServerInfo::RANK_RANKED)
							{
								Icon.Margin(2.0f * ScaleCol, &Icon);
								RenderBrowserIcons(*pUiElement->Rect(UI_ELEM_FINISH_ICON), &Icon, TextRender()->DefaultTextColor(), TextRender()->DefaultTextOutlineColor(), FontIcon::FLAG_CHECKERED, TEXTALIGN_MC);
							}
						}

					SLabelProperties Props;
					Props.m_MaxWidth = std::max(0.0f, Button.w);
					Props.m_EllipsisAtEnd = LiquidGlass;
					Props.m_StopAtEnd = true;
					Props.m_EnableWidthCheck = false;
					bool Printed = false;
					if(g_Config.m_BrFilterString[0] && (pItem->m_QuickSearchHit & IServerBrowser::QUICK_MAPNAME))
						Printed = PrintHighlighted(pItem->m_aMap, [&](const char *pFilteredStr, const int FilterLen) {
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_MAP_1), &Button, pItem->m_aMap, FontSize, TEXTALIGN_ML, Props, (int)(pFilteredStr - pItem->m_aMap));
							TextRender()->TextColor(HIGHLIGHTED_TEXT_COLOR);
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_MAP_2), &Button, pFilteredStr, FontSize, TEXTALIGN_ML, Props, FilterLen, &pUiElement->Rect(UI_ELEM_MAP_1)->m_Cursor);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_MAP_3), &Button, pFilteredStr + FilterLen, FontSize, TEXTALIGN_ML, Props, -1, &pUiElement->Rect(UI_ELEM_MAP_2)->m_Cursor);
						});
					if(!Printed)
						Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_MAP_1), &Button, pItem->m_aMap, FontSize, TEXTALIGN_ML, Props);
				}
				else if(Id == COL_FRIENDS)
				{
					if(pItem->m_FriendState != IFriends::FRIEND_NO)
					{
						const ColorRGBA Outline = LiquidGlass ? ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f) : TextRender()->DefaultTextOutlineColor();
						RenderBrowserIcons(*pUiElement->Rect(UI_ELEM_FRIEND_ICON), &Button, ColorRGBA(0.94f, 0.4f, 0.4f, 1.0f), Outline, FontIcon::HEART, TEXTALIGN_MC);

						if(pItem->m_FriendNum > 1)
						{
							str_format(aTemp, sizeof(aTemp), "%d", pItem->m_FriendNum);
							TextRender()->TextColor(0.94f, 0.8f, 0.8f, 1.0f);
							Ui()->DoLabel(&Button, aTemp, LiquidGlass ? TClientLiquidGlass::Px(9.0f) : 9.0f, TEXTALIGN_MC);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
						}
					}
				}
				else if(Id == COL_PLAYERS)
				{
					str_format(aTemp, sizeof(aTemp), "%i/%i", pItem->m_NumFilteredPlayers, ServerBrowser()->Max(*pItem));
					if(g_Config.m_BrFilterString[0] && (pItem->m_QuickSearchHit & IServerBrowser::QUICK_PLAYER))
					{
						TextRender()->TextColor(HIGHLIGHTED_TEXT_COLOR);
					}
					SLabelProperties Props;
					Props.m_MaxWidth = std::max(0.0f, Button.w);
					Props.m_StopAtEnd = true;
					Props.m_EnableWidthCheck = false;
					Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_PLAYERS), &Button, aTemp, FontSize, TEXTALIGN_MR, Props);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				else if(Id == COL_PING)
				{
					Button.VMargin((LiquidGlass ? 1.5f : 4.0f) * ScaleCol, &Button);
					FormatServerbrowserPing(aTemp, pItem);
						if(LiquidGlass)
						{
							// 规范 §5.13 ping-pill：低/中/高三档胶囊，宽度按数字紧包靠右
							ColorRGBA PillBg(0.2039f, 0.7804f, 0.3490f, 0.20f);
							ColorRGBA PillText(0.369f, 0.886f, 0.498f, 1.0f);
							if(!pItem->m_LatencyIsEstimated)
							{
								if(pItem->m_Latency >= 140)
								{
									PillBg = ColorRGBA(1.0f, 0.271f, 0.227f, 0.20f);
									PillText = ColorRGBA(1.0f, 0.482f, 0.447f, 1.0f);
								}
								else if(pItem->m_Latency >= 70)
								{
									PillBg = ColorRGBA(1.0f, 0.800f, 0.0f, 0.20f);
									PillText = ColorRGBA(1.0f, 0.847f, 0.302f, 1.0f);
								}
								str_format(aTemp, sizeof(aTemp), "%d ms", pItem->m_Latency);
							}
							else
							{
								PillBg = ColorRGBA(1.0f, 1.0f, 1.0f, 0.085f);
								PillText = ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f);
							}
							const float PillFont = TClientLiquidGlass::Px(10.5f);
							const float PillW = std::min(std::max(0.0f, Button.w), TextRender()->TextWidth(PillFont, aTemp) + TClientLiquidGlass::Px(10.0f));
							CUIRect Pill = Button;
							Pill.HMargin((Button.h - TClientLiquidGlass::Px(20.0f)) * 0.5f, &Pill);
							Pill.x = Button.x + Button.w - PillW;
							Pill.w = PillW;
							Pill.Draw(PillBg, IGraphics::CORNER_ALL, Pill.h * 0.5f);
							SLabelProperties Props;
							Props.m_MaxWidth = std::max(0.0f, Pill.w - TClientLiquidGlass::Px(2.0f));
							Props.m_StopAtEnd = true;
							Props.m_EnableWidthCheck = false;
							TextRender()->TextColor(PillText);
							Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_PING), &Pill, aTemp, PillFont, TEXTALIGN_MC, Props);
							TextRender()->TextColor(TextRender()->DefaultTextColor());
						}
					else
					{
						if(g_Config.m_UiColorizePing)
						{
							TextRender()->TextColor(GetPingTextColor(pItem->m_Latency));
						}
						SLabelProperties Props;
						Props.m_MaxWidth = std::max(0.0f, Button.w);
						Props.m_StopAtEnd = true;
						Props.m_EnableWidthCheck = false;
						Ui()->DoLabelStreamed(*pUiElement->Rect(UI_ELEM_PING), &Button, aTemp, FontSize, TEXTALIGN_MR, Props);
						TextRender()->TextColor(TextRender()->DefaultTextColor());
					}
				}
			}
		}

		const int NewSelectedListIndex = s_ListBox.DoEnd();
		const int NewSelected = in_range(NewSelectedListIndex, 0, NumServers - 1) ? (FilterCustomCategory ? s_vCustomCategoryServers[NewSelectedListIndex] : NewSelectedListIndex) : -1;
		if(NewSelected != m_SelectedIndex)
		{
			m_SelectedIndex = NewSelected;
			if(m_SelectedIndex >= 0)
			{
				// select the new server
				const CServerInfo *pItem = ServerBrowser()->SortedGet(NewSelected);
			if(pItem)
			{
				str_copy(g_Config.m_UiServerAddress, pItem->m_aAddress);
				m_ServerBrowserShouldRevealSelection = true;
			}
		}
	}

	WasListboxItemActivated = s_ListBox.WasItemActivated();
}

void CMenus::RenderServerbrowserStatusBox(CUIRect StatusBox, bool WasListboxItemActivated)
{
	// Render bar that shows the loading progression.
	// The bar is only shown while loading and fades out when it's done.
	CUIRect RefreshBar;
	StatusBox.HSplitTop(5.0f, &RefreshBar, &StatusBox);
	static float s_LoadingProgressionFadeEnd = 0.0f;
	if(ServerBrowser()->IsRefreshing() && ServerBrowser()->LoadingProgression() < 100)
	{
		s_LoadingProgressionFadeEnd = Client()->GlobalTime() + 2.0f;
	}
	const float LoadingProgressionTimeDiff = s_LoadingProgressionFadeEnd - Client()->GlobalTime();
	if(LoadingProgressionTimeDiff > 0.0f)
	{
		const float RefreshBarAlpha = std::min(LoadingProgressionTimeDiff, 0.8f);
		RefreshBar.h = 2.0f;
		RefreshBar.w *= ServerBrowser()->LoadingProgression() / 100.0f;
		RefreshBar.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, RefreshBarAlpha), IGraphics::CORNER_NONE, 0.0f);
	}

	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
	const float SearchExcludeAddrStrMax = 130.0f;
	const float SearchIconWidth = TextRender()->TextWidth(16.0f, FontIcon::MAGNIFYING_GLASS);
	const float ExcludeIconWidth = TextRender()->TextWidth(16.0f, FontIcon::BAN);
	const float ExcludeSearchIconMax = std::max(SearchIconWidth, ExcludeIconWidth);
	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

	CUIRect SearchInfoAndAddr, ServersAndConnect, ServersPlayersOnline, SearchAndInfo, ServerAddr, ConnectButtons;
	StatusBox.VSplitRight(135.0f, &SearchInfoAndAddr, &ServersAndConnect);
	if(SearchInfoAndAddr.w > 350.0f)
		SearchInfoAndAddr.VSplitLeft(350.0f, &SearchInfoAndAddr, nullptr);
	SearchInfoAndAddr.HSplitTop(40.0f, &SearchAndInfo, &ServerAddr);
	ServersAndConnect.HSplitTop(35.0f, &ServersPlayersOnline, &ConnectButtons);
	ConnectButtons.HSplitTop(5.0f, nullptr, &ConnectButtons);

	CUIRect QuickSearch, QuickExclude;
	SearchAndInfo.HSplitTop(20.0f, &QuickSearch, &QuickExclude);
	QuickSearch.Margin(2.0f, &QuickSearch);
	QuickExclude.Margin(2.0f, &QuickExclude);

	// render quick search
	{
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
		Ui()->DoLabel(&QuickSearch, FontIcon::MAGNIFYING_GLASS, 16.0f, TEXTALIGN_ML);
		TextRender()->SetRenderFlags(0);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		QuickSearch.VSplitLeft(ExcludeSearchIconMax, nullptr, &QuickSearch);
		QuickSearch.VSplitLeft(5.0f, nullptr, &QuickSearch);

		char aBufSearch[64];
		str_format(aBufSearch, sizeof(aBufSearch), "%s:", Localize("Search"));
		Ui()->DoLabel(&QuickSearch, aBufSearch, 14.0f, TEXTALIGN_ML);
		QuickSearch.VSplitLeft(SearchExcludeAddrStrMax, nullptr, &QuickSearch);
		QuickSearch.VSplitLeft(5.0f, nullptr, &QuickSearch);

		static CLineInput s_FilterInput(g_Config.m_BrFilterString, sizeof(g_Config.m_BrFilterString));
		static char s_aTooltipText[64];
		str_format(s_aTooltipText, sizeof(s_aTooltipText), "%s: \"solo; nameless tee; kobra 2\"", Localize("Example of usage"));
		GameClient()->m_Tooltips.DoToolTip(&s_FilterInput, &QuickSearch, s_aTooltipText);
		if(!Ui()->IsPopupOpen() && Input()->KeyPress(KEY_F) && Input()->ModifierIsPressed())
		{
			Ui()->SetActiveItem(&s_FilterInput);
			s_FilterInput.SelectAll();
		}
		if(Ui()->DoClearableEditBox(&s_FilterInput, &QuickSearch, 12.0f))
			Client()->ServerBrowserUpdate();
	}

	// render quick exclude
	{
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
		Ui()->DoLabel(&QuickExclude, FontIcon::BAN, 16.0f, TEXTALIGN_ML);
		TextRender()->SetRenderFlags(0);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		QuickExclude.VSplitLeft(ExcludeSearchIconMax, nullptr, &QuickExclude);
		QuickExclude.VSplitLeft(5.0f, nullptr, &QuickExclude);

		char aBufExclude[64];
		str_format(aBufExclude, sizeof(aBufExclude), "%s:", Localize("Exclude"));
		Ui()->DoLabel(&QuickExclude, aBufExclude, 14.0f, TEXTALIGN_ML);
		QuickExclude.VSplitLeft(SearchExcludeAddrStrMax, nullptr, &QuickExclude);
		QuickExclude.VSplitLeft(5.0f, nullptr, &QuickExclude);

		static CLineInput s_ExcludeInput(g_Config.m_BrExcludeString, sizeof(g_Config.m_BrExcludeString));
		static char s_aTooltipText[64];
		str_format(s_aTooltipText, sizeof(s_aTooltipText), "%s: \"CHN; [A]\"", Localize("Example of usage"));
		// [TClient] 审计修复（2026-11-20 P3，上游同款）：tooltip 锚到 exclude 输入框自身
		GameClient()->m_Tooltips.DoToolTip(&s_ExcludeInput, &QuickExclude, s_aTooltipText);
		if(!Ui()->IsPopupOpen() && Input()->KeyPress(KEY_X) && Input()->ShiftIsPressed() && Input()->ModifierIsPressed())
		{
			Ui()->SetActiveItem(&s_ExcludeInput);
			s_ExcludeInput.SelectAll();
		}
		if(Ui()->DoClearableEditBox(&s_ExcludeInput, &QuickExclude, 12.0f))
			Client()->ServerBrowserUpdate();
	}

	// render status
	{
		CUIRect ServersOnline, PlayersOnline;
		ServersPlayersOnline.HSplitMid(&PlayersOnline, &ServersOnline);

		char aBuf[128];
		if(ServerBrowser()->NumServers() != 1)
			str_format(aBuf, sizeof(aBuf), Localize("%d of %d servers"), ServerBrowser()->NumSortedServers(), ServerBrowser()->NumServers());
		else
			str_format(aBuf, sizeof(aBuf), Localize("%d of %d server"), ServerBrowser()->NumSortedServers(), ServerBrowser()->NumServers());
		Ui()->DoLabel(&ServersOnline, aBuf, 12.0f, TEXTALIGN_MR);

		if(ServerBrowser()->NumSortedPlayers() != 1)
			str_format(aBuf, sizeof(aBuf), Localize("%d players"), ServerBrowser()->NumSortedPlayers());
		else
			str_format(aBuf, sizeof(aBuf), Localize("%d player"), ServerBrowser()->NumSortedPlayers());
		Ui()->DoLabel(&PlayersOnline, aBuf, 12.0f, TEXTALIGN_MR);
	}

	// status box
	{
		CUIRect ServersOnline, PlayersOnline;
		ServersPlayersOnline.HSplitMid(&PlayersOnline, &ServersOnline);

		char aBuf[128];
		if(ServerBrowser()->NumServers() != 1)
			str_format(aBuf, sizeof(aBuf), Localize("%d of %d servers"), ServerBrowser()->NumSortedServers(), ServerBrowser()->NumServers());
		else
			str_format(aBuf, sizeof(aBuf), Localize("%d of %d server"), ServerBrowser()->NumSortedServers(), ServerBrowser()->NumServers());
		Ui()->DoLabel(&ServersOnline, aBuf, 12.0f, TEXTALIGN_MR);

		int NumPlayers = 0;
		for(int i = 0; i < ServerBrowser()->NumSortedServers(); i++)
			NumPlayers += ServerBrowser()->SortedGet(i)->m_NumFilteredPlayers;

		if(NumPlayers != 1)
			str_format(aBuf, sizeof(aBuf), Localize("%d players"), NumPlayers);
		else
			str_format(aBuf, sizeof(aBuf), Localize("%d player"), NumPlayers);
		Ui()->DoLabel(&PlayersOnline, aBuf, 12.0f, TEXTALIGN_MR);
	}

	// address info
	{
		CUIRect ServerAddrLabel, ServerAddrEditBox;
		ServerAddr.Margin(2.0f, &ServerAddr);
		ServerAddr.VSplitLeft(SearchExcludeAddrStrMax + 5.0f + ExcludeSearchIconMax + 5.0f, &ServerAddrLabel, &ServerAddrEditBox);

		Ui()->DoLabel(&ServerAddrLabel, Localize("Server address:"), 14.0f, TEXTALIGN_ML);
		static CLineInput s_ServerAddressInput(g_Config.m_UiServerAddress, sizeof(g_Config.m_UiServerAddress));
		if(Ui()->DoClearableEditBox(&s_ServerAddressInput, &ServerAddrEditBox, 12.0f))
			m_ServerBrowserShouldRevealSelection = true;
	}

	// buttons
	{
		CUIRect ButtonRefresh, ButtonConnect;
		ConnectButtons.VSplitMid(&ButtonRefresh, &ButtonConnect, 5.0f);

		// refresh button
		{
			char aLabelBuf[32] = {0};
			const auto &&RefreshLabelFunc = [this, aLabelBuf]() mutable {
				if(ServerBrowser()->IsRefreshing() || ServerBrowser()->IsGettingServerlist())
					str_format(aLabelBuf, sizeof(aLabelBuf), "%s%s", FontIcon::ARROW_ROTATE_RIGHT, FontIcon::ELLIPSIS);
				else
					str_copy(aLabelBuf, FontIcon::ARROW_ROTATE_RIGHT);
				return aLabelBuf;
			};

			SMenuButtonProperties Props;
			Props.m_HintRequiresStringCheck = true;
			Props.m_UseIconFont = true;

			static CButtonContainer s_RefreshButton;
			if(Ui()->DoButton_Menu(m_RefreshButton, &s_RefreshButton, RefreshLabelFunc, &ButtonRefresh, Props) || (!Ui()->IsPopupOpen() && (Input()->KeyPress(KEY_F5) || (Input()->KeyPress(KEY_R) && Input()->ModifierIsPressed()))))
			{
				RefreshBrowserTab(true);
			}
		}

		// connect button
		{
			const auto &&ConnectLabelFunc = []() { return FontIcon::RIGHT_TO_BRACKET; };

			SMenuButtonProperties Props;
			Props.m_UseIconFont = true;
			Props.m_Color = ColorRGBA(0.5f, 1.0f, 0.5f, 0.5f);

			static CButtonContainer s_ConnectButton;
			if(Ui()->DoButton_Menu(m_ConnectButton, &s_ConnectButton, ConnectLabelFunc, &ButtonConnect, Props) || WasListboxItemActivated || (!Ui()->IsPopupOpen() && Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER)))
			{
				Connect(g_Config.m_UiServerAddress);
			}
		}
	}
}

void CMenus::Connect(const char *pAddress)
{
	if(Client()->State() == IClient::STATE_ONLINE && GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmDisconnectTime && g_Config.m_ClConfirmDisconnectTime >= 0)
	{
		str_copy(m_aNextServer, pAddress);
		PopupConfirm(Localize("Disconnect"), Localize("Are you sure that you want to disconnect and switch to a different server?"), Localize("Yes"), Localize("No"), &CMenus::PopupConfirmSwitchServer);
	}
	else
	{
		Client()->Connect(pAddress);
	}
}

void CMenus::PopupConfirmSwitchServer()
{
	Client()->Connect(m_aNextServer);
}

void CMenus::RenderServerbrowserFilters(CUIRect View)
{
	const float RowHeight = 18.0f;
	const float FontSize = (RowHeight - 4.0f) * CUi::ms_FontmodHeight; // based on DoButton_CheckBox

	View.Margin(5.0f, &View);

	CUIRect Button, ResetButton;
	View.HSplitBottom(RowHeight, &View, &ResetButton);
	View.HSplitBottom(3.0f, &View, nullptr);

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterEmpty, Localize("Has people playing"), g_Config.m_BrFilterEmpty, &Button))
		g_Config.m_BrFilterEmpty ^= 1;

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterSpectators, Localize("Count players only"), g_Config.m_BrFilterSpectators, &Button))
		g_Config.m_BrFilterSpectators ^= 1;

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterFull, Localize("Server not full"), g_Config.m_BrFilterFull, &Button))
		g_Config.m_BrFilterFull ^= 1;

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterFriends, Localize("Show friends only"), g_Config.m_BrFilterFriends, &Button))
		g_Config.m_BrFilterFriends ^= 1;

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterPw, Localize("No password"), g_Config.m_BrFilterPw, &Button))
		g_Config.m_BrFilterPw ^= 1;

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterLogin, Localize("No login required"), g_Config.m_BrFilterLogin, &Button))
		g_Config.m_BrFilterLogin ^= 1;

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterGametypeStrict, Localize("Strict gametype filter"), g_Config.m_BrFilterGametypeStrict, &Button))
		g_Config.m_BrFilterGametypeStrict ^= 1;

	View.HSplitTop(3.0f, nullptr, &View);
	View.HSplitTop(RowHeight, &Button, &View);
	Ui()->DoLabel(&Button, Localize("Game types:"), FontSize, TEXTALIGN_ML);
	Button.VSplitRight(60.0f, nullptr, &Button);
	static CLineInput s_GametypeInput(g_Config.m_BrFilterGametype, sizeof(g_Config.m_BrFilterGametype));
	if(Ui()->DoEditBox(&s_GametypeInput, &Button, FontSize))
		Client()->ServerBrowserUpdate();

	// server address
	View.HSplitTop(6.0f, nullptr, &View);
	View.HSplitTop(RowHeight, &Button, &View);
	View.HSplitTop(6.0f, nullptr, &View);
	Ui()->DoLabel(&Button, Localize("Server address:"), FontSize, TEXTALIGN_ML);
	Button.VSplitRight(60.0f, nullptr, &Button);
	static CLineInput s_FilterServerAddressInput(g_Config.m_BrFilterServerAddress, sizeof(g_Config.m_BrFilterServerAddress));
	if(Ui()->DoEditBox(&s_FilterServerAddressInput, &Button, FontSize))
		Client()->ServerBrowserUpdate();

	// player country
	{
		CUIRect Flag;
		View.HSplitTop(RowHeight, &Button, &View);
		Button.VSplitRight(60.0f, &Button, &Flag);
		if(DoButton_CheckBox(&g_Config.m_BrFilterCountry, Localize("Player country:"), g_Config.m_BrFilterCountry, &Button))
			g_Config.m_BrFilterCountry ^= 1;

		const float OldWidth = Flag.w;
		Flag.w = Flag.h * 2.0f;
		Flag.x += (OldWidth - Flag.w) / 2.0f;
		GameClient()->m_CountryFlags.Render(g_Config.m_BrFilterCountryIndex, ColorRGBA(1.0f, 1.0f, 1.0f, Ui()->HotItem() == &g_Config.m_BrFilterCountryIndex ? 1.0f : (g_Config.m_BrFilterCountry ? 0.9f : 0.5f)), Flag.x, Flag.y, Flag.w, Flag.h);

		if(Ui()->DoButtonLogic(&g_Config.m_BrFilterCountryIndex, 0, &Flag, BUTTONFLAG_LEFT))
		{
			static SPopupMenuId s_PopupCountryId;
			static SPopupCountrySelectionContext s_PopupCountryContext;
			s_PopupCountryContext.m_pMenus = this;
			s_PopupCountryContext.m_Selection = g_Config.m_BrFilterCountryIndex;
			s_PopupCountryContext.m_New = true;
			Ui()->DoPopupMenu(&s_PopupCountryId, Flag.x, Flag.y + Flag.h, 490, 210, &s_PopupCountryContext, PopupCountrySelection);
		}
	}

	View.HSplitTop(RowHeight, &Button, &View);
	if(DoButton_CheckBox(&g_Config.m_BrFilterConnectingPlayers, Localize("Filter connecting players"), g_Config.m_BrFilterConnectingPlayers, &Button))
		g_Config.m_BrFilterConnectingPlayers ^= 1;

	// map finish filters
	if(ServerBrowser()->CommunityCache().AnyRanksAvailable())
	{
		View.HSplitTop(RowHeight, &Button, &View);
		if(DoButton_CheckBox(&g_Config.m_BrIndicateFinished, Localize("Indicate map finish"), g_Config.m_BrIndicateFinished, &Button))
		{
			g_Config.m_BrIndicateFinished ^= 1;
			if(g_Config.m_BrIndicateFinished)
				ServerBrowser()->Refresh(ServerBrowser()->GetCurrentType());
		}

		if(g_Config.m_BrIndicateFinished)
		{
			View.HSplitTop(RowHeight, &Button, &View);
			if(DoButton_CheckBox(&g_Config.m_BrFilterUnfinishedMap, Localize("Unfinished map"), g_Config.m_BrFilterUnfinishedMap, &Button))
				g_Config.m_BrFilterUnfinishedMap ^= 1;
		}
		else
		{
			g_Config.m_BrFilterUnfinishedMap = 0;
		}
	}

	// countries and types filters
	if(ServerBrowser()->CommunityCache().CountriesTypesFilterAvailable())
	{
		const ColorRGBA ColorActive = ColorRGBA(0.0f, 0.0f, 0.0f, 0.3f);
		const ColorRGBA ColorInactive = ColorRGBA(0.0f, 0.0f, 0.0f, 0.15f);

		CUIRect TabContents, CountriesTab, TypesTab;
		View.HSplitTop(6.0f, nullptr, &View);
		View.HSplitTop(19.0f, &Button, &View);
		View.HSplitTop(std::min(4.0f * 22.0f, View.h), &TabContents, &View);
		Button.VSplitMid(&CountriesTab, &TypesTab);
		TabContents.Draw(ColorActive, IGraphics::CORNER_B, 4.0f);

		enum EFilterTab
		{
			FILTERTAB_COUNTRIES = 0,
			FILTERTAB_TYPES,
		};
		static EFilterTab s_ActiveTab = FILTERTAB_COUNTRIES;

		static CButtonContainer s_CountriesButton;
		if(DoButton_MenuTab(&s_CountriesButton, Localize("Countries"), s_ActiveTab == FILTERTAB_COUNTRIES, &CountriesTab, IGraphics::CORNER_TL, nullptr, &ColorInactive, &ColorActive, nullptr, 4.0f))
		{
			s_ActiveTab = FILTERTAB_COUNTRIES;
		}

		static CButtonContainer s_TypesButton;
		if(DoButton_MenuTab(&s_TypesButton, Localize("Types"), s_ActiveTab == FILTERTAB_TYPES, &TypesTab, IGraphics::CORNER_TR, nullptr, &ColorInactive, &ColorActive, nullptr, 4.0f))
		{
			s_ActiveTab = FILTERTAB_TYPES;
		}

		if(s_ActiveTab == FILTERTAB_COUNTRIES)
		{
			RenderServerbrowserCountriesFilter(TabContents);
		}
		else if(s_ActiveTab == FILTERTAB_TYPES)
		{
			RenderServerbrowserTypesFilter(TabContents);
		}
	}

	static CButtonContainer s_ResetButton;
	if(DoButton_Menu(&s_ResetButton, Localize("Reset filter"), 0, &ResetButton))
	{
		ResetServerbrowserFilters();
	}
}

void CMenus::ResetServerbrowserFilters()
{
	m_aBrowserCustomFilter[0] = '\0';
	g_Config.m_BrFilterString[0] = '\0';
	g_Config.m_BrExcludeString[0] = '\0';
	g_Config.m_BrFilterFull = 0;
	g_Config.m_BrFilterEmpty = 0;
	g_Config.m_BrFilterSpectators = 0;
	g_Config.m_BrFilterFriends = 0;
	g_Config.m_BrFilterCountry = 0;
	g_Config.m_BrFilterCountryIndex = DefaultConfig::BrFilterCountryIndex;
	g_Config.m_BrFilterPw = 0;
	g_Config.m_BrFilterGametype[0] = '\0';
	g_Config.m_BrFilterGametypeStrict = 0;
	g_Config.m_BrFilterConnectingPlayers = 1;
	g_Config.m_BrFilterServerAddress[0] = '\0';
	g_Config.m_BrFilterLogin = false; // TClient

	if(g_Config.m_UiPage != PAGE_LAN)
	{
		if(ServerBrowser()->CommunityCache().AnyRanksAvailable())
		{
			g_Config.m_BrFilterUnfinishedMap = 0;
		}
		if(g_Config.m_UiPage == PAGE_INTERNET || g_Config.m_UiPage == PAGE_FAVORITES)
		{
			ServerBrowser()->CommunitiesFilter().Clear();
		}
		ServerBrowser()->CountriesFilter().Clear();
		ServerBrowser()->TypesFilter().Clear();
		UpdateCommunityCache(true);
	}

	Client()->ServerBrowserUpdate();
}

void CMenus::RenderServerbrowserDDNetFilter(CUIRect View,
	IFilterList &Filter,
	float ItemHeight, int MaxItems, int ItemsPerRow,
	CScrollRegion &ScrollRegion, std::vector<unsigned char> &vItemIds,
	bool UpdateCommunityCacheOnChange,
	const std::function<const char *(int ItemIndex)> &GetItemName,
	const std::function<void(int ItemIndex, CUIRect Item, const void *pItemId, bool Active)> &RenderItem)
{
	vItemIds.resize(MaxItems);

	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollbarThickness = 10.0f;
	ScrollParams.m_ScrollbarMargin = 3.0f;
	ScrollParams.m_ScrollUnit = 2.0f * ItemHeight;
	ScrollRegion.Begin(&View, &ScrollParams);

	CUIRect Row;
	int ColumnIndex = 0;
	for(int ItemIndex = 0; ItemIndex < MaxItems; ++ItemIndex)
	{
		CUIRect Item;
		if(ColumnIndex == 0)
			View.HSplitTop(ItemHeight, &Row, &View);
		Row.VSplitLeft(View.w / ItemsPerRow, &Item, &Row);
		ColumnIndex = (ColumnIndex + 1) % ItemsPerRow;
		if(!ScrollRegion.AddRect(Item))
			continue;

		const void *pItemId = &vItemIds[ItemIndex];
		const char *pName = GetItemName(ItemIndex);
		const bool Active = !Filter.Filtered(pName);

		const int Click = Ui()->DoButtonLogic(pItemId, 0, &Item, BUTTONFLAG_ALL);
		if(Click == 1 || Click == 2)
		{
			// left/right click to toggle filter
			if(Filter.Empty())
			{
				if(Click == 1)
				{
					// Left click: when all are active, only activate one and none
					for(int j = 0; j < MaxItems; ++j)
					{
						if(const char *pItemName = GetItemName(j);
							j != ItemIndex &&
							!((&Filter == &ServerBrowser()->CountriesFilter() && str_comp(pItemName, IServerBrowser::COMMUNITY_COUNTRY_NONE) == 0) ||
								(&Filter == &ServerBrowser()->TypesFilter() && str_comp(pItemName, IServerBrowser::COMMUNITY_TYPE_NONE) == 0)))
							Filter.Add(pItemName);
					}
				}
				else if(Click == 2)
				{
					// Right click: when all are active, only deactivate one
					if(MaxItems >= 2)
					{
						Filter.Add(GetItemName(ItemIndex));
					}
				}
			}
			else
			{
				bool AllFilteredExceptUs = true;
				for(int j = 0; j < MaxItems; ++j)
				{
					if(const char *pItemName = GetItemName(j);
						j != ItemIndex && !Filter.Filtered(pItemName) &&
						!((&Filter == &ServerBrowser()->CountriesFilter() && str_comp(pItemName, IServerBrowser::COMMUNITY_COUNTRY_NONE) == 0) ||
							(&Filter == &ServerBrowser()->TypesFilter() && str_comp(pItemName, IServerBrowser::COMMUNITY_TYPE_NONE) == 0)))
					{
						AllFilteredExceptUs = false;
						break;
					}
				}
				// When last one is removed, re-enable all currently selectable items.
				// Don't use Clear, to avoid enabling also currently unselectable items.
				if(AllFilteredExceptUs && Active)
				{
					for(int j = 0; j < MaxItems; ++j)
					{
						Filter.Remove(GetItemName(j));
					}
				}
				else if(Active)
				{
					Filter.Add(pName);
				}
				else
				{
					Filter.Remove(pName);
				}
			}

			Client()->ServerBrowserUpdate();
			if(UpdateCommunityCacheOnChange)
				UpdateCommunityCache(true);
		}
		else if(Click == 3)
		{
			// middle click to reset (re-enable all currently selectable items)
			for(int j = 0; j < MaxItems; ++j)
			{
				Filter.Remove(GetItemName(j));
			}
			Client()->ServerBrowserUpdate();
			if(UpdateCommunityCacheOnChange)
				UpdateCommunityCache(true);
		}

		if(Ui()->HotItem() == pItemId && !ScrollRegion.Animating())
			Item.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.33f), IGraphics::CORNER_ALL, 2.0f);
		RenderItem(ItemIndex, Item, pItemId, Active);
	}

	ScrollRegion.End();
}

void CMenus::RenderServerbrowserCommunitiesFilter(CUIRect View)
{
	CUIRect Tab;
	View.HSplitTop(19.0f, &Tab, &View);
	Tab.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.3f), IGraphics::CORNER_T, 4.0f);
	Ui()->DoLabel(&Tab, Localize("Communities"), 12.0f, TEXTALIGN_MC);
	View.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.15f), IGraphics::CORNER_B, 4.0f);

	const int MaxEntries = ServerBrowser()->Communities().size();
	if(MaxEntries == 0)
	{
		CUIRect ErrorLabel;
		View.Margin(5.0f, &ErrorLabel);
		SLabelProperties ErrorLabelProps;
		ErrorLabelProps.m_MaxWidth = ErrorLabel.w;
		ErrorLabelProps.SetColor(ColorRGBA(1.0f, 0.0f, 0.0f, 1.0f));
		Ui()->DoLabel(&ErrorLabel, Localize("Error loading communities"), 10.0f, TEXTALIGN_MC, ErrorLabelProps);
		return;
	}

	const int EntriesPerRow = 1;

	static CScrollRegion s_ScrollRegion;
	static std::vector<unsigned char> s_vItemIds;
	static std::vector<unsigned char> s_vFavoriteButtonIds;

	const float ItemHeight = 13.0f;
	const float Spacing = 2.0f;

	const auto &&GetItemName = [&](int ItemIndex) {
		return ServerBrowser()->Communities()[ItemIndex].Id();
	};
	const auto &&RenderItem = [&](int ItemIndex, CUIRect Item, const void *pItemId, bool Active) {
		const auto &Community = ServerBrowser()->Communities()[ItemIndex];
		const float Alpha = (Active ? 0.9f : 0.2f) + (Ui()->HotItem() == pItemId ? 0.1f : 0.0f);

		CUIRect Icon, NameLabel, PlayerCountIcon, PlayerCountLabel, FavoriteButton;
		Item.VSplitRight(Item.h, &Item, &FavoriteButton);
		Item.HMargin(Spacing, &Item);
		Item.VSplitLeft(Spacing, nullptr, &Item);
		Item.VSplitRight(1.0f, &Item, nullptr);
		Item.VSplitLeft(Item.h * 2.0f, &Icon, &NameLabel);
		NameLabel.VSplitLeft(Spacing, nullptr, &NameLabel);
		NameLabel.VSplitRight(8.0f, &NameLabel, &PlayerCountIcon);
		NameLabel.VSplitRight(25.0f, &NameLabel, &PlayerCountLabel);

		const char *pItemName = Community.Id();
		const CCommunityIcon *pIcon = m_CommunityIcons.Find(pItemName);
		if(pIcon != nullptr)
		{
			m_CommunityIcons.Render(pIcon, Icon, Active);
		}

		TextRender()->TextColor(1.0f, 1.0f, 1.0f, Alpha);
		Ui()->DoLabel(&NameLabel, Community.Name(), NameLabel.h * CUi::ms_FontmodHeight, TEXTALIGN_ML);
		char aNumPlayersLabel[8];
		str_format(aNumPlayersLabel, sizeof(aNumPlayersLabel), "%d", Community.NumPlayers());
		Ui()->DoLabel(&PlayerCountLabel, aNumPlayersLabel, 7.0f, TEXTALIGN_MR);
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		Ui()->DoLabel(&PlayerCountIcon, FontIcon::USER, 7.0f, TEXTALIGN_MC);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		const bool Favorite = ServerBrowser()->FavoriteCommunitiesFilter().Filtered(pItemName);
		if(DoButton_Favorite(&s_vFavoriteButtonIds[ItemIndex], pItemId, Favorite, &FavoriteButton))
		{
			if(Favorite)
			{
				ServerBrowser()->FavoriteCommunitiesFilter().Remove(pItemName);
			}
			else
			{
				ServerBrowser()->FavoriteCommunitiesFilter().Add(pItemName);
			}
		}
		GameClient()->m_Tooltips.DoToolTip(&s_vFavoriteButtonIds[ItemIndex], &FavoriteButton,
			Favorite ? Localize("Click to remove this community from your favorites.") : Localize("Click to add this community to your favorites."));
	};

	s_vFavoriteButtonIds.resize(MaxEntries);
	RenderServerbrowserDDNetFilter(View, ServerBrowser()->CommunitiesFilter(), ItemHeight + 2.0f * Spacing, MaxEntries, EntriesPerRow, s_ScrollRegion, s_vItemIds, true, GetItemName, RenderItem);
}

void CMenus::RenderServerbrowserCountriesFilter(CUIRect View)
{
	const int MaxEntries = ServerBrowser()->CommunityCache().SelectableCountries().size();
	const int EntriesPerRow = MaxEntries > 8 ? 5 : 4;

	static CScrollRegion s_ScrollRegion;
	static std::vector<unsigned char> s_vItemIds;

	const float ItemHeight = 18.0f;
	const float Spacing = 2.0f;

	const auto &&GetItemName = [&](int ItemIndex) {
		return ServerBrowser()->CommunityCache().SelectableCountries()[ItemIndex]->Name();
	};
	const auto &&RenderItem = [&](int ItemIndex, CUIRect Item, const void *pItemId, bool Active) {
		Item.Margin(Spacing, &Item);
		const float OldWidth = Item.w;
		Item.w = Item.h * 2.0f;
		Item.x += (OldWidth - Item.w) / 2.0f;
		GameClient()->m_CountryFlags.Render(ServerBrowser()->CommunityCache().SelectableCountries()[ItemIndex]->FlagId(), ColorRGBA(1.0f, 1.0f, 1.0f, (Active ? 0.9f : 0.2f) + (Ui()->HotItem() == pItemId ? 0.1f : 0.0f)), Item.x, Item.y, Item.w, Item.h);
	};

	RenderServerbrowserDDNetFilter(View, ServerBrowser()->CountriesFilter(), ItemHeight + 2.0f * Spacing, MaxEntries, EntriesPerRow, s_ScrollRegion, s_vItemIds, false, GetItemName, RenderItem);
}

void CMenus::RenderServerbrowserTypesFilter(CUIRect View)
{
	const int MaxEntries = ServerBrowser()->CommunityCache().SelectableTypes().size();
	const int EntriesPerRow = 3;

	static CScrollRegion s_ScrollRegion;
	static std::vector<unsigned char> s_vItemIds;

	const float ItemHeight = 13.0f;
	const float Spacing = 2.0f;

	const auto &&GetItemName = [&](int ItemIndex) {
		return ServerBrowser()->CommunityCache().SelectableTypes()[ItemIndex]->Name();
	};
	const auto &&RenderItem = [&](int ItemIndex, CUIRect Item, const void *pItemId, bool Active) {
		Item.Margin(Spacing, &Item);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, (Active ? 0.9f : 0.2f) + (Ui()->HotItem() == pItemId ? 0.1f : 0.0f));
		Ui()->DoLabel(&Item, GetItemName(ItemIndex), Item.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	};

	RenderServerbrowserDDNetFilter(View, ServerBrowser()->TypesFilter(), ItemHeight + 2.0f * Spacing, MaxEntries, EntriesPerRow, s_ScrollRegion, s_vItemIds, false, GetItemName, RenderItem);
}

CUi::EPopupMenuFunctionResult CMenus::PopupCountrySelection(void *pContext, CUIRect View, bool Active)
{
	SPopupCountrySelectionContext *pPopupContext = static_cast<SPopupCountrySelectionContext *>(pContext);
	CMenus *pMenus = pPopupContext->m_pMenus;

	static CListBox s_ListBox;
	s_ListBox.SetActive(Active);
	s_ListBox.DoStart(50.0f, pMenus->GameClient()->m_CountryFlags.Num(), 8, 1, -1, &View, false);

	if(pPopupContext->m_New)
	{
		pPopupContext->m_New = false;
		s_ListBox.ScrollToSelected();
	}

	for(size_t i = 0; i < pMenus->GameClient()->m_CountryFlags.Num(); ++i)
	{
		const CCountryFlags::CCountryFlag &Entry = pMenus->GameClient()->m_CountryFlags.GetByIndex(i);

		const CListboxItem Item = s_ListBox.DoNextItem(&Entry, Entry.m_CountryCode == pPopupContext->m_Selection);
		if(!Item.m_Visible)
			continue;

		CUIRect FlagRect, Label;
		Item.m_Rect.Margin(5.0f, &FlagRect);
		FlagRect.HSplitBottom(12.0f, &FlagRect, &Label);
		Label.HSplitTop(2.0f, nullptr, &Label);
		const float OldWidth = FlagRect.w;
		FlagRect.w = FlagRect.h * 2.0f;
		FlagRect.x += (OldWidth - FlagRect.w) / 2.0f;
		pMenus->GameClient()->m_CountryFlags.Render(Entry.m_CountryCode, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), FlagRect.x, FlagRect.y, FlagRect.w, FlagRect.h);

		pMenus->Ui()->DoLabel(&Label, Entry.m_aCountryCodeString, 10.0f, TEXTALIGN_MC);
	}

	const int NewSelected = s_ListBox.DoEnd();
	pPopupContext->m_Selection = NewSelected >= 0 ? pMenus->GameClient()->m_CountryFlags.GetByIndex(NewSelected).m_CountryCode : CountryCode::DEFAULT;
	if(s_ListBox.WasItemSelected() || s_ListBox.WasItemActivated())
	{
		g_Config.m_BrFilterCountry = 1;
		g_Config.m_BrFilterCountryIndex = pPopupContext->m_Selection;
		pMenus->Client()->ServerBrowserUpdate();
		return CUi::POPUP_CLOSE_CURRENT;
	}

	return CUi::POPUP_KEEP_OPEN;
}

void CMenus::RenderServerbrowserInfo(CUIRect View)
{
		const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
		if(LiquidGlass)
		{
			const CServerInfo *pSelectedServer = m_SelectedIndex >= 0 ? ServerBrowser()->SortedGet(m_SelectedIndex) : nullptr;
			if(!pSelectedServer && g_Config.m_UiServerAddress[0] != '\0')
			{
				for(int ServerIndex = 0; ServerIndex < ServerBrowser()->NumSortedServers(); ++ServerIndex)
				{
					const CServerInfo *pCand = ServerBrowser()->SortedGet(ServerIndex);
					if(str_comp(pCand->m_aAddress, g_Config.m_UiServerAddress) == 0)
					{
						pSelectedServer = pCand;
						break;
					}
				}
			}

			// 规范 §7.2 inspector-panel：顶部三段切换（详情 / 玩家 / 好友），好友回到原右侧面板位置
			static int s_InspectorMode = 0; // 0=详情 1=玩家 2=好友
			s_InspectorMode = std::clamp(s_InspectorMode, 0, 2);
			CUIRect SegRect, NameRect, KvArea, BottomBar;
				View.HSplitTop(TClientLiquidGlass::Px(30.0f), &SegRect, &View);
				View.HSplitTop(TClientLiquidGlass::Px(10.0f), nullptr, &View);
				TClientLiquidGlass::DrawSegPill(Graphics(), SegRect);
			{
				CUIRect SegInner = SegRect;
				SegInner.Margin(TClientLiquidGlass::Px(3.0f), &SegInner);
				CUIRect SegTabs[3];
				const float TabW = SegInner.w / 3.0f;
				SegInner.VSplitLeft(TabW, &SegTabs[0], &SegInner);
				SegInner.VSplitLeft(TabW, &SegTabs[1], &SegTabs[2]);
				static TClientLiquidGlass::SLensAnimator s_InspectorLens;
				bool Stretching = false;
				CUIRect TargetLens = SegTabs[s_InspectorMode];
				TargetLens.Margin(TClientLiquidGlass::Px(1.5f), &TargetLens);
				const CUIRect Lens = s_InspectorLens.Sample(s_InspectorMode, TargetLens, &Stretching);
				TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);

				static CButtonContainer s_BtnDetail, s_BtnPlayers, s_BtnFriends;
				CButtonContainer *apBtns[3] = {&s_BtnDetail, &s_BtnPlayers, &s_BtnFriends};
				const char *apNames[3] = {TCLocalize("Details"), Localize("Players"), Localize("Friends")};
				for(int i = 0; i < 3; ++i)
				{
					if(Ui()->DoButtonLogic(apBtns[i], s_InspectorMode == i, &SegTabs[i], BUTTONFLAG_LEFT))
						s_InspectorMode = i;
					TextRender()->TextColor(s_InspectorMode == i ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
					Ui()->DoLabel(&SegTabs[i], apNames[i], TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
			}

			if(s_InspectorMode == 2)
			{
				RenderServerbrowserFriends(View);
				return;
			}

			// 底部固定双按钮：flex 1 收藏 + flex 1.5 连接服务器
			View.HSplitBottom(TClientLiquidGlass::Px(34.0f), &View, &BottomBar);
			View.HSplitBottom(TClientLiquidGlass::Px(10.0f), &View, nullptr);
			{
				CUIRect FavBtn, JoinBtn;
				const float Gap = TClientLiquidGlass::Px(8.0f);
				const float FavW = (BottomBar.w - Gap) * (1.0f / 2.5f);
				BottomBar.VSplitLeft(FavW, &FavBtn, &JoinBtn);
				JoinBtn.VSplitLeft(Gap, nullptr, &JoinBtn);

				const bool IsFav = pSelectedServer && pSelectedServer->m_Favorite != TRISTATE::NONE;
				static CButtonContainer s_FavBtn, s_JoinBtn;
				const CUIRect FavDraw = TClientLiquidGlass::ScaleRectCenter(FavBtn, TClientLiquidGlass::SamplePressScale(&s_FavBtn, Ui()->CheckActiveItem(&s_FavBtn), Ui()->HotItem() == &s_FavBtn));
					const ColorRGBA FavBg = IsFav ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.24f) : ColorRGBA(1.0f, 1.0f, 1.0f, Ui()->HotItem() == &s_FavBtn ? 0.16f : 0.085f);
					TClientLiquidGlass::DrawOutlinedPill(Graphics(), FavDraw, FavBg, IsFav ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f), IGraphics::CORNER_ALL, FavDraw.h * 0.5f, 1.0f);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				Ui()->DoLabel(&FavDraw, IsFav ? TCLocalize("Favorited ★") : Localize("Favorite"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_FavBtn, 0, &FavBtn, BUTTONFLAG_LEFT) && pSelectedServer)
				{
					if(IsFav)
						Favorites()->Remove(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses);
					else
					{
						Favorites()->Add(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses);
						if(g_Config.m_UiPage == PAGE_LAN)
							Favorites()->AllowPing(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses, true);
					}
					Client()->ServerBrowserUpdate();
				}

				const CUIRect JoinDraw = TClientLiquidGlass::ScaleRectCenter(JoinBtn, TClientLiquidGlass::SamplePressScale(&s_JoinBtn, Ui()->CheckActiveItem(&s_JoinBtn), Ui()->HotItem() == &s_JoinBtn));
				TClientLiquidGlass::DrawAccent(Graphics(), JoinDraw, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, JoinDraw.h * 0.5f);
				if(Ui()->HotItem() == &s_JoinBtn)
					JoinDraw.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f), IGraphics::CORNER_ALL, JoinDraw.h * 0.5f);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f));
				Ui()->DoLabel(&JoinDraw, TCLocalize("Connect server"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_JoinBtn, 0, &JoinBtn, BUTTONFLAG_LEFT))
					Connect(pSelectedServer ? pSelectedServer->m_aAddress : g_Config.m_UiServerAddress);
			}

			if(!pSelectedServer)
			{
				Ui()->DoLabel(&View, Localize("No server selected"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_MC);
				return;
			}

			// 服务器名（14.5px）
				View.HSplitTop(TClientLiquidGlass::Px(30.0f), &NameRect, &View);
				View.HSplitTop(TClientLiquidGlass::Px(6.0f), nullptr, &View);
				{
					SLabelProperties NameProps;
					NameProps.m_MaxWidth = NameRect.w;
					NameProps.m_EllipsisAtEnd = true;
					TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
					Ui()->DoLabel(&NameRect, pSelectedServer->m_aName, TClientLiquidGlass::Px(14.5f), TEXTALIGN_TL, NameProps);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}

			if(s_InspectorMode == 1)
			{
				RenderServerbrowserInfoScoreboard(View, pSelectedServer);
				return;
			}

			// 5 行键值对：地图 / 模式 / 在线人数 / 网络延迟 / 连接地址
				const float KvRowH = TClientLiquidGlass::Px(20.0f);
			View.HSplitTop(KvRowH * 5.0f, &KvArea, &View);
			auto DrawKvRow = [&](const char *pKey, const char *pVal, float ValFontCss = 12.0f, const ColorRGBA *pValColor = nullptr) {
				CUIRect Row, KeyRect, ValRect;
				KvArea.HSplitTop(KvRowH, &Row, &KvArea);
				Row.VSplitLeft(TClientLiquidGlass::Px(78.0f), &KeyRect, &ValRect);
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
				Ui()->DoLabel(&KeyRect, pKey, TClientLiquidGlass::Px(12.0f), TEXTALIGN_ML);
				TextRender()->TextColor(pValColor ? *pValColor : ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				SLabelProperties Props;
				Props.m_MaxWidth = ValRect.w;
				Props.m_StopAtEnd = true;
				Ui()->DoLabel(&ValRect, pVal, TClientLiquidGlass::Px(ValFontCss), TEXTALIGN_MR, Props);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			};
			char aPlayersBuf[32], aPingBuf[32];
			str_format(aPlayersBuf, sizeof(aPlayersBuf), "%d / %d", pSelectedServer->m_NumFilteredPlayers, ServerBrowser()->Max(*pSelectedServer));
			if(pSelectedServer->m_LatencyIsEstimated)
				FormatServerbrowserPing(aPingBuf, pSelectedServer);
			else
				str_format(aPingBuf, sizeof(aPingBuf), "%d ms", pSelectedServer->m_Latency);
			const ColorRGBA ModeCol = g_Config.m_UiColorizeGametype ? pSelectedServer->m_GametypeColor : ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f);
			ColorRGBA PingCol(0.369f, 0.886f, 0.498f, 1.0f);
			if(pSelectedServer->m_LatencyIsEstimated)
				PingCol = ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f);
			else if(pSelectedServer->m_Latency >= 140)
				PingCol = ColorRGBA(1.0f, 0.482f, 0.447f, 1.0f);
			else if(pSelectedServer->m_Latency >= 70)
				PingCol = ColorRGBA(1.0f, 0.847f, 0.302f, 1.0f);

			DrawKvRow(Localize("Map"), pSelectedServer->m_aMap);
			DrawKvRow(Localize("Game type"), pSelectedServer->m_aGameType, 12.0f, &ModeCol);
			DrawKvRow(Localize("Players"), aPlayersBuf);
			DrawKvRow(Localize("Ping"), aPingBuf, 12.0f, &PingCol);
			DrawKvRow(Localize("Address"), pSelectedServer->m_aAddress, 11.5f);

			// 余下空间仍可展示 Leak IP 选项（仅收藏时）与玩家预览分隔线，不丢任何功能
			if(pSelectedServer->m_Favorite != TRISTATE::NONE && View.h >= TClientLiquidGlass::Px(28.0f))
			{
				CUIRect LeakRow;
				View.HSplitTop(TClientLiquidGlass::Px(6.0f), nullptr, &View);
				View.HSplitTop(TClientLiquidGlass::Px(26.0f), &LeakRow, &View);
				static int s_LeakIpButton = 0;
				if(DoButton_CheckBox_Tristate(&s_LeakIpButton, Localize("Leak IP"), pSelectedServer->m_FavoriteAllowPing, &LeakRow))
				{
					Favorites()->AllowPing(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses, pSelectedServer->m_FavoriteAllowPing == TRISTATE::NONE);
					Client()->ServerBrowserUpdate();
				}
			}
			return;
		}
		const CServerInfo *pSelectedServer = ServerBrowser()->SortedGet(m_SelectedIndex);

	const float RowHeight = 18.0f;
	const float FontSize = (RowHeight - 4.0f) * CUi::ms_FontmodHeight; // based on DoButton_CheckBox

	CUIRect ServerDetails, Scoreboard;
	View.HSplitTop(4.0f * 15.0f + RowHeight + 2.0f * 5.0f + 2.0f * 2.0f, &ServerDetails, &Scoreboard);

	if(pSelectedServer)
	{
		ServerDetails.Margin(5.0f, &ServerDetails);

		// copy info button
		{
			CUIRect Button;
			ServerDetails.HSplitBottom(15.0f, &ServerDetails, &Button);
			static CButtonContainer s_CopyButton;
			if(DoButton_Menu(&s_CopyButton, Localize("Copy info"), 0, &Button))
			{
				char aInfo[256];
				str_format(
					aInfo,
					sizeof(aInfo),
					"%s\n"
					"Address: ddnet://%s\n",
					pSelectedServer->m_aName,
					pSelectedServer->m_aAddress);
				Input()->SetClipboardText(aInfo);
			}
		}

		// favorite checkbox
		{
			CUIRect ButtonAddFav, ButtonLeakIp;
			ServerDetails.HSplitBottom(2.0f, &ServerDetails, nullptr);
			ServerDetails.HSplitBottom(RowHeight, &ServerDetails, &ButtonAddFav);
			ServerDetails.HSplitBottom(2.0f, &ServerDetails, nullptr);
			ButtonAddFav.VSplitMid(&ButtonAddFav, &ButtonLeakIp);
			static int s_AddFavButton = 0;
			if(DoButton_CheckBox_Tristate(&s_AddFavButton, Localize("Favorite"), pSelectedServer->m_Favorite, &ButtonAddFav))
			{
				if(pSelectedServer->m_Favorite != TRISTATE::NONE)
				{
					Favorites()->Remove(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses);
				}
				else
				{
					Favorites()->Add(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses);
					if(g_Config.m_UiPage == PAGE_LAN)
					{
						Favorites()->AllowPing(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses, true);
					}
				}
				Client()->ServerBrowserUpdate();
			}
			if(pSelectedServer->m_Favorite != TRISTATE::NONE)
			{
				static int s_LeakIpButton = 0;
				if(DoButton_CheckBox_Tristate(&s_LeakIpButton, Localize("Leak IP"), pSelectedServer->m_FavoriteAllowPing, &ButtonLeakIp))
				{
					Favorites()->AllowPing(pSelectedServer->m_aAddresses, pSelectedServer->m_NumAddresses, pSelectedServer->m_FavoriteAllowPing == TRISTATE::NONE);
					Client()->ServerBrowserUpdate();
				}
			}
		}

		CUIRect LeftColumn, RightColumn, Row;
		ServerDetails.VSplitLeft(80.0f, &LeftColumn, &RightColumn);

		LeftColumn.HSplitTop(15.0f, &Row, &LeftColumn);
		Ui()->DoLabel(&Row, Localize("Version"), FontSize, TEXTALIGN_ML);

		RightColumn.HSplitTop(15.0f, &Row, &RightColumn);
		Ui()->DoLabel(&Row, pSelectedServer->m_aVersion, FontSize, TEXTALIGN_ML);

		LeftColumn.HSplitTop(15.0f, &Row, &LeftColumn);
		Ui()->DoLabel(&Row, Localize("Game type"), FontSize, TEXTALIGN_ML);

		SLabelProperties GameTypeLabelProps;
		if(g_Config.m_UiColorizeGametype)
		{
			GameTypeLabelProps.SetColor(pSelectedServer->m_GametypeColor);
		}
		RightColumn.HSplitTop(15.0f, &Row, &RightColumn);
		Ui()->DoLabel(&Row, pSelectedServer->m_aGameType, FontSize, TEXTALIGN_ML, GameTypeLabelProps);

		LeftColumn.HSplitTop(15.0f, &Row, &LeftColumn);
		Ui()->DoLabel(&Row, Localize("Ping"), FontSize, TEXTALIGN_ML);

		SLabelProperties PingLabelProps;
		if(g_Config.m_UiColorizePing)
		{
			PingLabelProps.SetColor(GetPingTextColor(pSelectedServer->m_Latency));
		}
		char aPingLabel[8];
		FormatServerbrowserPing(aPingLabel, pSelectedServer);
		RightColumn.HSplitTop(15.0f, &Row, &RightColumn);
		Ui()->DoLabel(&Row, aPingLabel, FontSize, TEXTALIGN_ML, PingLabelProps);

		RenderServerbrowserInfoScoreboard(Scoreboard, pSelectedServer);
	}
	else
	{
		Ui()->DoLabel(&ServerDetails, Localize("No server selected"), FontSize, TEXTALIGN_MC);
	}
}

void CMenus::RenderServerbrowserInfoScoreboard(CUIRect View, const CServerInfo *pSelectedServer)
{
	const float FontSize = 10.0f;

	static CListBox s_ListBox;
	View.VSplitLeft(5.0f, nullptr, &View);
	s_ListBox.DoAutoSpacing(2.0f);
	s_ListBox.SetScrollbarWidth(16.0f);
	s_ListBox.SetScrollbarMargin(5.0f);
	s_ListBox.DoStart(25.0f, (int)pSelectedServer->m_vClients.size(), 1, 3, -1, &View, false, IGraphics::CORNER_NONE, true);

	for(size_t i = 0; i < pSelectedServer->m_vClients.size(); i++)
	{
		const CServerInfo::CClient &CurrentClient = pSelectedServer->m_vClients[i];
		const CListboxItem Item = s_ListBox.DoNextItem(&CurrentClient);
		if(!Item.m_Visible)
			continue;

		CUIRect Skin, Name, Clan, Score, Flag;
		Name = Item.m_Rect;

		const ColorRGBA Color = PlayerBackgroundColor(CurrentClient.m_FriendState == IFriends::FRIEND_PLAYER, CurrentClient.m_FriendState == IFriends::FRIEND_CLAN, CurrentClient.m_Afk, false, false);
		Name.Draw(Color, IGraphics::CORNER_ALL, 4.0f);
		Name.VSplitLeft(1.0f, nullptr, &Name);
		Name.VSplitLeft(34.0f, &Score, &Name);
		Name.VSplitLeft(18.0f, &Skin, &Name);
		Name.VSplitRight(26.0f, &Name, &Flag);
		Flag.HMargin(6.0f, &Flag);
		Name.HSplitTop(12.0f, &Name, &Clan);

		// score
		char aTemp[16];
		if(!CurrentClient.m_Player)
		{
			str_copy(aTemp, "SPEC");
		}
		else if(pSelectedServer->m_ClientScoreKind == CServerInfo::CLIENT_SCORE_KIND_POINTS)
		{
			str_format(aTemp, sizeof(aTemp), "%d", CurrentClient.m_Score);
		}
		else
		{
			std::optional<int> Time = {};

			if(pSelectedServer->m_ClientScoreKind == CServerInfo::CLIENT_SCORE_KIND_TIME_BACKCOMPAT)
			{
				const int TempTime = absolute(CurrentClient.m_Score);
				if(TempTime != 0 && TempTime != 9999)
					Time = TempTime;
			}
			else
			{
				// CServerInfo::CLIENT_SCORE_KIND_POINTS
				if(CurrentClient.m_Score >= 0)
					Time = CurrentClient.m_Score;
			}

			if(Time.has_value())
			{
				str_time((int64_t)Time.value() * 100, ETimeFormat::HOURS, aTemp, sizeof(aTemp));
			}
			else
			{
				aTemp[0] = '\0';
			}
		}

		Ui()->DoLabel(&Score, aTemp, FontSize, TEXTALIGN_ML);

		// render tee if available
		if(CurrentClient.m_aSkin[0] != '\0')
		{
			const CTeeRenderInfo TeeInfo = GetTeeRenderInfo(vec2(Skin.w, Skin.h), CurrentClient.m_aSkin, CurrentClient.m_CustomSkinColors, CurrentClient.m_CustomSkinColorBody, CurrentClient.m_CustomSkinColorFeet);
			const CAnimState *pIdleState = CAnimState::GetIdle();
			vec2 OffsetToMid;
			CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
			const vec2 TeeRenderPos = vec2(Skin.x + TeeInfo.m_Size / 2.0f, Skin.y + Skin.h / 2.0f + OffsetToMid.y);
			RenderTools()->RenderTee(pIdleState, &TeeInfo, CurrentClient.m_Afk ? EMOTE_BLINK : EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);
			Ui()->DoButtonLogic(&CurrentClient.m_aSkin, 0, &Skin, BUTTONFLAG_NONE);
			GameClient()->m_Tooltips.DoToolTip(&CurrentClient.m_aSkin, &Skin, CurrentClient.m_aSkin);
		}
		else if(CurrentClient.m_aaSkin7[protocol7::SKINPART_BODY][0] != '\0')
		{
			CTeeRenderInfo TeeInfo;
			TeeInfo.m_Size = std::min(Skin.w, Skin.h);
			for(int Part = 0; Part < protocol7::NUM_SKINPARTS; Part++)
			{
				GameClient()->m_Skins7.FindSkinPart(Part, CurrentClient.m_aaSkin7[Part], true)->ApplyTo(TeeInfo.m_aSixup[g_Config.m_ClDummy]);
				GameClient()->m_Skins7.ApplyColorTo(TeeInfo.m_aSixup[g_Config.m_ClDummy], CurrentClient.m_aUseCustomSkinColor7[Part], CurrentClient.m_aCustomSkinColor7[Part], Part);
			}
			const CAnimState *pIdleState = CAnimState::GetIdle();
			vec2 OffsetToMid;
			CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
			const vec2 TeeRenderPos = vec2(Skin.x + TeeInfo.m_Size / 2.0f, Skin.y + Skin.h / 2.0f + OffsetToMid.y);
			RenderTools()->RenderTee(pIdleState, &TeeInfo, CurrentClient.m_Afk ? EMOTE_BLINK : EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);
		}

		// name
		CTextCursor NameCursor;
		NameCursor.SetPosition(vec2(Name.x, Name.y + (Name.h - (FontSize - 1.0f)) / 2.0f));
		NameCursor.m_FontSize = FontSize - 1.0f;
		NameCursor.m_Flags |= TEXTFLAG_STOP_AT_END;
		NameCursor.m_LineWidth = Name.w;
		char aNameBuf[MAX_NAME_LENGTH];
		GameClient()->StreamerNameForServerBrowser(CurrentClient.m_aName, aNameBuf, sizeof(aNameBuf));
		const char *pName = aNameBuf;
		bool Printed = false;
		if(g_Config.m_BrFilterString[0])
			Printed = PrintHighlighted(pName, [&](const char *pFilteredStr, const int FilterLen) {
				TextRender()->TextEx(&NameCursor, pName, (int)(pFilteredStr - pName));
				TextRender()->TextColor(HIGHLIGHTED_TEXT_COLOR);
				TextRender()->TextEx(&NameCursor, pFilteredStr, FilterLen);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->TextEx(&NameCursor, pFilteredStr + FilterLen, -1);
			});
		if(!Printed)
			TextRender()->TextEx(&NameCursor, pName, -1);

		// clan
		CTextCursor ClanCursor;
		ClanCursor.SetPosition(vec2(Clan.x, Clan.y + (Clan.h - (FontSize - 2.0f)) / 2.0f));
		ClanCursor.m_FontSize = FontSize - 2.0f;
		ClanCursor.m_Flags |= TEXTFLAG_STOP_AT_END;
		ClanCursor.m_LineWidth = Clan.w;
		char aClanBuf[MAX_CLAN_LENGTH];
		GameClient()->StreamerClanForServerBrowser(CurrentClient.m_aClan, aClanBuf, sizeof(aClanBuf));
		const char *pClan = aClanBuf;
		Printed = false;
		if(g_Config.m_BrFilterString[0])
			Printed = PrintHighlighted(pClan, [&](const char *pFilteredStr, const int FilterLen) {
				TextRender()->TextEx(&ClanCursor, pClan, (int)(pFilteredStr - pClan));
				TextRender()->TextColor(0.4f, 0.4f, 1.0f, 1.0f);
				TextRender()->TextEx(&ClanCursor, pFilteredStr, FilterLen);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->TextEx(&ClanCursor, pFilteredStr + FilterLen, -1);
			});
		if(!Printed)
			TextRender()->TextEx(&ClanCursor, pClan, -1);

		// flag
		if(!GameClient()->StreamerDefaultFlags())
			GameClient()->m_CountryFlags.Render(CurrentClient.m_Country, ColorRGBA(1.0f, 1.0f, 1.0f, 0.5f), Flag.x, Flag.y, Flag.w, Flag.h);
	}

	const int NewSelected = s_ListBox.DoEnd();
	if(s_ListBox.WasItemSelected())
	{
		const CServerInfo::CClient &SelectedClient = pSelectedServer->m_vClients[NewSelected];
		if(SelectedClient.m_FriendState == IFriends::FRIEND_PLAYER)
			GameClient()->Friends()->RemoveFriend(SelectedClient.m_aName, SelectedClient.m_aClan);
		else
			GameClient()->Friends()->AddFriend(SelectedClient.m_aName, SelectedClient.m_aClan);
		FriendlistOnUpdate();
		Client()->ServerBrowserUpdate();
	}
}

void CMenus::RenderServerbrowserFriends(CUIRect View)
{
	const float FontSize = 10.0f;
	static bool s_aListExtended[NUM_FRIEND_TYPES] = {true, true, false};
	const float SpacingH = 2.0f;

	CUIRect List, ServerFriends;
	View.HSplitBottom(70.0f, &List, &ServerFriends);
	List.HSplitTop(5.0f, nullptr, &List);
	List.VSplitLeft(5.0f, nullptr, &List);

	// calculate friends
	// TODO: optimize this
	m_pRemoveFriend = nullptr;
	for(auto &vFriends : m_avFriends)
		vFriends.clear();
	m_avFriends[FRIEND_OFF].reserve(GameClient()->Friends()->NumFriends());
	for(int FriendIndex = 0; FriendIndex < GameClient()->Friends()->NumFriends(); ++FriendIndex)
	{
		m_avFriends[FRIEND_OFF].emplace_back(GameClient()->Friends()->GetFriend(FriendIndex));
	}
	bool HasFriend = std::any_of(m_avFriends[FRIEND_OFF].begin(), m_avFriends[FRIEND_OFF].end(), [&](const auto &Friend) {
		return Friend.Name()[0] != '\0';
	}),
	     HasClan = std::any_of(m_avFriends[FRIEND_OFF].begin(), m_avFriends[FRIEND_OFF].end(), [&](const auto &Friend) {
		     return Friend.Name()[0] == '\0';
	     });

	for(int ServerIndex = 0; ServerIndex < ServerBrowser()->NumServers(); ++ServerIndex)
	{
		const CServerInfo *pEntry = ServerBrowser()->Get(ServerIndex);
		if(pEntry->m_FriendState == IFriends::FRIEND_NO)
			continue;

		for(const CServerInfo::CClient &CurrentClient : pEntry->m_vClients)
		{
			if(CurrentClient.m_FriendState == IFriends::FRIEND_NO)
				continue;

			const int FriendIndex = CurrentClient.m_FriendState == IFriends::FRIEND_PLAYER ? FRIEND_PLAYER_ON : FRIEND_CLAN_ON;
			m_avFriends[FriendIndex].emplace_back(CurrentClient, pEntry);
			const auto &&RemovalPredicate = [CurrentClient](const CFriendItem &Friend) {
				return (Friend.Name()[0] == '\0' || str_comp(Friend.Name(), CurrentClient.m_aName) == 0) && ((Friend.Name()[0] != '\0' && g_Config.m_ClFriendsIgnoreClan) || str_comp(Friend.Clan(), CurrentClient.m_aClan) == 0);
			};
			m_avFriends[FRIEND_OFF].erase(std::remove_if(m_avFriends[FRIEND_OFF].begin(), m_avFriends[FRIEND_OFF].end(), RemovalPredicate), m_avFriends[FRIEND_OFF].end());
		}
	}
	for(auto &vFriends : m_avFriends)
		std::sort(vFriends.begin(), vFriends.end());

	// friends list
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollbarThickness = 16.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	ScrollParams.m_ScrollUnit = 80.0f;
	ScrollParams.m_ForceShowScrollbar = true;
	s_ScrollRegion.Begin(&List, &ScrollParams);

	char aBuf[256];
	for(size_t FriendType = 0; FriendType < NUM_FRIEND_TYPES; ++FriendType)
	{
		// header
		CUIRect Header, GroupIcon, GroupLabel;
		List.HSplitTop(ms_ListheaderHeight, &Header, &List);
		s_ScrollRegion.AddRect(Header);
		Header.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, Ui()->HotItem() == &s_aListExtended[FriendType] ? 0.4f : 0.25f), IGraphics::CORNER_ALL, 5.0f);
		Header.VSplitLeft(Header.h, &GroupIcon, &GroupLabel);
		GroupIcon.Margin(2.0f, &GroupIcon);
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->TextColor(Ui()->HotItem() == &s_aListExtended[FriendType] ? TextRender()->DefaultTextColor() : ColorRGBA(0.6f, 0.6f, 0.6f, 1.0f));
		Ui()->DoLabel(&GroupIcon, s_aListExtended[FriendType] ? FontIcon::SQUARE_MINUS : FontIcon::SQUARE_PLUS, GroupIcon.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		switch(FriendType)
		{
		case FRIEND_PLAYER_ON:
			str_format(aBuf, sizeof(aBuf), Localize("Online friends (%d)"), (int)m_avFriends[FriendType].size());
			break;
		case FRIEND_CLAN_ON:
			str_format(aBuf, sizeof(aBuf), Localize("Online clanmates (%d)"), (int)m_avFriends[FriendType].size());
			break;
		case FRIEND_OFF:
			str_format(aBuf, sizeof(aBuf), Localize("Offline (%d)", "friends (server browser)"), (int)m_avFriends[FriendType].size());
			break;
		default:
			dbg_assert_failed("FriendType invalid");
		}
		Ui()->DoLabel(&GroupLabel, aBuf, FontSize, TEXTALIGN_ML);
		if(Ui()->DoButtonLogic(&s_aListExtended[FriendType], 0, &Header, BUTTONFLAG_LEFT))
		{
			s_aListExtended[FriendType] = !s_aListExtended[FriendType];
		}

		// entries
		if(s_aListExtended[FriendType])
		{
			for(size_t FriendIndex = 0; FriendIndex < m_avFriends[FriendType].size(); ++FriendIndex)
			{
				// space
				{
					CUIRect Space;
					List.HSplitTop(SpacingH, &Space, &List);
					s_ScrollRegion.AddRect(Space);
				}

				CUIRect Rect;
				const auto &Friend = m_avFriends[FriendType][FriendIndex];
				List.HSplitTop(11.0f + 10.0f + 2 * 2.0f + 1.0f + (Friend.ServerInfo() == nullptr ? 0.0f : 10.0f), &Rect, &List);
				s_ScrollRegion.AddRect(Rect);
				if(s_ScrollRegion.RectClipped(Rect))
					continue;

				const bool Inside = Ui()->HotItem() == Friend.ListItemId() || Ui()->HotItem() == Friend.RemoveButtonId() || Ui()->HotItem() == Friend.CommunityTooltipId() || Ui()->HotItem() == Friend.SkinTooltipId();
				int ButtonResult = Ui()->DoButtonLogic(Friend.ListItemId(), 0, &Rect, BUTTONFLAG_LEFT);

				if(Friend.ServerInfo())
				{
					GameClient()->m_Tooltips.DoToolTip(Friend.ListItemId(), &Rect, Localize("Click to select server. Double click to join your friend."));
				}

				// Compare unsorted server id of the friend with the unsorted id of the currently selected server
				bool InSelectedServer = m_SelectedIndex >= 0 && Friend.ServerInfo() && Friend.ServerInfo()->m_ServerIndex == ServerBrowser()->SortedGet(m_SelectedIndex)->m_ServerIndex;

				const ColorRGBA Color = PlayerBackgroundColor(FriendType == FRIEND_PLAYER_ON, FriendType == FRIEND_CLAN_ON, FriendType == FRIEND_OFF ? true : Friend.IsAfk(), InSelectedServer, Inside);
				Rect.Draw(Color, IGraphics::CORNER_ALL, 5.0f);
				Rect.Margin(2.0f, &Rect);

				CUIRect RemoveButton, NameLabel, ClanLabel, InfoLabel;
				Rect.HSplitTop(16.0f, &RemoveButton, nullptr);
				RemoveButton.VSplitRight(13.0f, nullptr, &RemoveButton);
				RemoveButton.HMargin((RemoveButton.h - RemoveButton.w) / 2.0f, &RemoveButton);
				Rect.VSplitLeft(2.0f, nullptr, &Rect);

				if(Friend.ServerInfo())
					Rect.HSplitBottom(10.0f, &Rect, &InfoLabel);
				Rect.HSplitTop(11.0f + 10.0f, &Rect, nullptr);

				// tee
				CUIRect Skin;
				Rect.VSplitLeft(Rect.h, &Skin, &Rect);
				Rect.VSplitLeft(2.0f, nullptr, &Rect);
				if(Friend.Skin()[0] != '\0')
				{
					const CTeeRenderInfo TeeInfo = GetTeeRenderInfo(vec2(Skin.w, Skin.h), Friend.Skin(), Friend.CustomSkinColors(), Friend.CustomSkinColorBody(), Friend.CustomSkinColorFeet());
					const CAnimState *pIdleState = CAnimState::GetIdle();
					vec2 OffsetToMid;
					CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
					const vec2 TeeRenderPos = vec2(Skin.x + Skin.w / 2.0f, Skin.y + Skin.h * 0.55f + OffsetToMid.y);
					RenderTools()->RenderTee(pIdleState, &TeeInfo, Friend.IsAfk() ? EMOTE_BLINK : EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);
					Ui()->DoButtonLogic(Friend.SkinTooltipId(), 0, &Skin, BUTTONFLAG_NONE);
					GameClient()->m_Tooltips.DoToolTip(Friend.SkinTooltipId(), &Skin, Friend.Skin());
				}
				else if(Friend.Skin7(protocol7::SKINPART_BODY)[0] != '\0')
				{
					CTeeRenderInfo TeeInfo;
					TeeInfo.m_Size = std::min(Skin.w, Skin.h);
					for(int Part = 0; Part < protocol7::NUM_SKINPARTS; Part++)
					{
						GameClient()->m_Skins7.FindSkinPart(Part, Friend.Skin7(Part), true)->ApplyTo(TeeInfo.m_aSixup[g_Config.m_ClDummy]);
						GameClient()->m_Skins7.ApplyColorTo(TeeInfo.m_aSixup[g_Config.m_ClDummy], Friend.UseCustomSkinColor7(Part), Friend.CustomSkinColor7(Part), Part);
					}
					const CAnimState *pIdleState = CAnimState::GetIdle();
					vec2 OffsetToMid;
					CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
					const vec2 TeeRenderPos = vec2(Skin.x + Skin.w / 2.0f, Skin.y + Skin.h * 0.55f + OffsetToMid.y);
					RenderTools()->RenderTee(pIdleState, &TeeInfo, Friend.IsAfk() ? EMOTE_BLINK : EMOTE_NORMAL, vec2(1.0f, 0.0f), TeeRenderPos);
				}
				Rect.HSplitTop(11.0f, &NameLabel, &ClanLabel);

				// name
				Ui()->DoLabel(&NameLabel, Friend.Name(), FontSize - 1.0f, TEXTALIGN_ML);

				// clan
				Ui()->DoLabel(&ClanLabel, Friend.Clan(), FontSize - 2.0f, TEXTALIGN_ML);

				// server info
				if(Friend.ServerInfo())
				{
					// community icon
					const CCommunity *pCommunity = ServerBrowser()->Community(Friend.ServerInfo()->m_aCommunityId);
					if(pCommunity != nullptr)
					{
						const CCommunityIcon *pIcon = m_CommunityIcons.Find(pCommunity->Id());
						if(pIcon != nullptr)
						{
							CUIRect CommunityIcon;
							InfoLabel.VSplitLeft(21.0f, &CommunityIcon, &InfoLabel);
							InfoLabel.VSplitLeft(2.0f, nullptr, &InfoLabel);
							m_CommunityIcons.Render(pIcon, CommunityIcon, true);
							Ui()->DoButtonLogic(Friend.CommunityTooltipId(), 0, &CommunityIcon, BUTTONFLAG_NONE);
							GameClient()->m_Tooltips.DoToolTip(Friend.CommunityTooltipId(), &CommunityIcon, pCommunity->Name());
						}
					}

					// server info text
					char aLatency[16];
					FormatServerbrowserPing(aLatency, Friend.ServerInfo());
					if(aLatency[0] != '\0')
						str_format(aBuf, sizeof(aBuf), "%s | %s | %s", Friend.ServerInfo()->m_aMap, Friend.ServerInfo()->m_aGameType, aLatency);
					else
						str_format(aBuf, sizeof(aBuf), "%s | %s", Friend.ServerInfo()->m_aMap, Friend.ServerInfo()->m_aGameType);
					Ui()->DoLabel(&InfoLabel, aBuf, FontSize - 2.0f, TEXTALIGN_ML);
				}

				// remove button
				if(Inside)
				{
					TextRender()->TextColor(Ui()->HotItem() == Friend.RemoveButtonId() ? TextRender()->DefaultTextColor() : ColorRGBA(0.4f, 0.4f, 0.4f, 1.0f));
					TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
					TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
					Ui()->DoLabel(&RemoveButton, FontIcon::TRASH, RemoveButton.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
					TextRender()->SetRenderFlags(0);
					TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
					if(Ui()->DoButtonLogic(Friend.RemoveButtonId(), 0, &RemoveButton, BUTTONFLAG_LEFT))
					{
						m_pRemoveFriend = &Friend;
						ButtonResult = 0;
					}
					GameClient()->m_Tooltips.DoToolTip(Friend.RemoveButtonId(), &RemoveButton, Friend.FriendState() == IFriends::FRIEND_PLAYER ? Localize("Click to remove this player from your friends list.") : Localize("Click to remove this clan from your friends list."));
				}

				// handle click and double click on item
				if(ButtonResult && Friend.ServerInfo())
				{
					str_copy(g_Config.m_UiServerAddress, Friend.ServerInfo()->m_aAddress);
					m_ServerBrowserShouldRevealSelection = true;
					if(ButtonResult == 1 && Ui()->DoDoubleClickLogic(Friend.ListItemId()))
					{
						Connect(g_Config.m_UiServerAddress);
					}
				}
			}

			// Render empty description
			const char *pText = nullptr;
			if(FriendType == FRIEND_PLAYER_ON && !HasFriend)
				pText = Localize("Add friends by entering their name below or by clicking their name in the player list.");
			else if(FriendType == FRIEND_CLAN_ON && !HasClan)
				pText = Localize("Add clanmates by entering their clan below and leaving the name blank.");
			if(pText != nullptr)
			{
				const float DescriptionMargin = 2.0f;
				const STextBoundingBox BoundingBox = TextRender()->TextBoundingBox(FontSize, pText, -1, List.w - 2 * DescriptionMargin);
				CUIRect EmptyDescription;
				List.HSplitTop(BoundingBox.m_H + 2 * DescriptionMargin, &EmptyDescription, &List);
				s_ScrollRegion.AddRect(EmptyDescription);
				EmptyDescription.Margin(DescriptionMargin, &EmptyDescription);
				SLabelProperties DescriptionProps;
				DescriptionProps.m_MaxWidth = EmptyDescription.w;
				Ui()->DoLabel(&EmptyDescription, pText, FontSize, TEXTALIGN_ML, DescriptionProps);
			}
		}

		// space
		{
			CUIRect Space;
			List.HSplitTop(SpacingH, &Space, &List);
			s_ScrollRegion.AddRect(Space);
		}
	}
	s_ScrollRegion.End();

	if(m_pRemoveFriend != nullptr)
	{
		char aMessage[256];
		str_format(aMessage, sizeof(aMessage),
			m_pRemoveFriend->FriendState() == IFriends::FRIEND_PLAYER ? Localize("Are you sure that you want to remove the player '%s' from your friends list?") : Localize("Are you sure that you want to remove the clan '%s' from your friends list?"),
			m_pRemoveFriend->FriendState() == IFriends::FRIEND_PLAYER ? m_pRemoveFriend->Name() : m_pRemoveFriend->Clan());
		PopupConfirm(Localize("Remove friend"), aMessage, Localize("Yes"), Localize("No"), &CMenus::PopupConfirmRemoveFriend);
	}

	// add friend
	if(GameClient()->Friends()->NumFriends() < IFriends::MAX_FRIENDS)
	{
		CUIRect Button;
		ServerFriends.Margin(5.0f, &ServerFriends);

		ServerFriends.HSplitTop(18.0f, &Button, &ServerFriends);
		str_format(aBuf, sizeof(aBuf), "%s:", Localize("Name"));
		Ui()->DoLabel(&Button, aBuf, FontSize + 2.0f, TEXTALIGN_ML);
		Button.VSplitLeft(80.0f, nullptr, &Button);
		static CLineInputBuffered<MAX_NAME_LENGTH> s_NameInput;
		Ui()->DoEditBox(&s_NameInput, &Button, FontSize + 2.0f);

		ServerFriends.HSplitTop(3.0f, nullptr, &ServerFriends);
		ServerFriends.HSplitTop(18.0f, &Button, &ServerFriends);
		str_format(aBuf, sizeof(aBuf), "%s:", Localize("Clan"));
		Ui()->DoLabel(&Button, aBuf, FontSize + 2.0f, TEXTALIGN_ML);
		Button.VSplitLeft(80.0f, nullptr, &Button);
		static CLineInputBuffered<MAX_CLAN_LENGTH> s_ClanInput;
		Ui()->DoEditBox(&s_ClanInput, &Button, FontSize + 2.0f);

		ServerFriends.HSplitTop(3.0f, nullptr, &ServerFriends);
		ServerFriends.HSplitTop(18.0f, &Button, &ServerFriends);
		static CButtonContainer s_AddButton;
		if(DoButton_Menu(&s_AddButton, s_NameInput.IsEmpty() && !s_ClanInput.IsEmpty() ? Localize("Add clan") : Localize("Add friend"), 0, &Button))
		{
			GameClient()->Friends()->AddFriend(s_NameInput.GetString(), s_ClanInput.GetString());
			s_NameInput.Clear();
			s_ClanInput.Clear();
			FriendlistOnUpdate();
			Client()->ServerBrowserUpdate();
		}
	}
}

void CMenus::FriendlistOnUpdate()
{
	// TODO: friends are currently updated every frame; optimize and only update friends when necessary
}

void CMenus::PopupConfirmRemoveFriend()
{
	GameClient()->Friends()->RemoveFriend(m_pRemoveFriend->FriendState() == IFriends::FRIEND_PLAYER ? m_pRemoveFriend->Name() : "", m_pRemoveFriend->Clan());
	FriendlistOnUpdate();
	Client()->ServerBrowserUpdate();
	m_pRemoveFriend = nullptr;
}

enum
{
	UI_TOOLBOX_PAGE_FILTERS = 0,
	UI_TOOLBOX_PAGE_INFO,
	UI_TOOLBOX_PAGE_FRIENDS,
	NUM_UI_TOOLBOX_PAGES,
};

void CMenus::RenderServerbrowserTabBar(CUIRect TabBar)
{
	if(!Ui()->IsPopupOpen() && Ui()->ConsumeHotkey(CUi::HOTKEY_TAB))
	{
		const int Direction = Input()->ShiftIsPressed() ? -1 : 1;
		g_Config.m_UiToolboxPage = (g_Config.m_UiToolboxPage + NUM_UI_TOOLBOX_PAGES + Direction) % NUM_UI_TOOLBOX_PAGES;
	}

		if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
		{
			// 玻璃模式：整条做成一个分段胶囊，选中项是白色滑动镜片（360ms spring-bouncy）。
			TClientLiquidGlass::DrawSurface(Graphics(), TabBar, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, TabBar.h / 2.0f);
			CUIRect Inner = TabBar;
			Inner.Margin(TClientLiquidGlass::Px(3.0f), &Inner);
			const int aPages[] = {UI_TOOLBOX_PAGE_FILTERS, UI_TOOLBOX_PAGE_INFO, UI_TOOLBOX_PAGE_FRIENDS};
			const char *apLabels[] = {TCLocalize("Filters"), Localize("Info"), Localize("Friends")};
			static CButtonContainer s_aTabButtons[3];
			CUIRect aTabRects[3];
			const float TabWidth = Inner.w / 3.0f;
			for(int i = 0; i < 3; ++i)
				Inner.VSplitLeft(TabWidth, &aTabRects[i], &Inner);
			int ActiveTab = 1;
			for(int i = 0; i < 3; ++i)
			{
				if(g_Config.m_UiToolboxPage == aPages[i])
					ActiveTab = i;
			}
			{
				CUIRect TargetLens = aTabRects[ActiveTab];
				TargetLens.Margin(TClientLiquidGlass::Px(1.5f), &TargetLens);
				static TClientLiquidGlass::SLensAnimator s_ToolboxLens;
				bool Stretching = false;
				const CUIRect Lens = s_ToolboxLens.Sample(ActiveTab, TargetLens, &Stretching);
				TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
			}
			for(int TabIndex = 0; TabIndex < 3; ++TabIndex)
			{
				const bool Selected = g_Config.m_UiToolboxPage == aPages[TabIndex];
				if(Ui()->DoButtonLogic(&s_aTabButtons[TabIndex], Selected, &aTabRects[TabIndex], BUTTONFLAG_LEFT))
					g_Config.m_UiToolboxPage = aPages[TabIndex];
				if(!Selected && Ui()->HotItem() == &s_aTabButtons[TabIndex])
				{
					CUIRect Hover = aTabRects[TabIndex];
					Hover.Margin(TClientLiquidGlass::Px(1.5f), &Hover);
					Hover.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, Hover.h / 2.0f);
				}
				TextRender()->TextColor(Selected ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
				Ui()->DoLabel(&aTabRects[TabIndex], apLabels[TabIndex], TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
			return;
		}

	CUIRect FilterTabButton, InfoTabButton, FriendsTabButton;
	TabBar.VSplitLeft(TabBar.w / 3.0f, &FilterTabButton, &TabBar);
	TabBar.VSplitMid(&InfoTabButton, &FriendsTabButton);

	const ColorRGBA ColorActive = ColorRGBA(0.0f, 0.0f, 0.0f, 0.3f);
	const ColorRGBA ColorInactive = ColorRGBA(0.0f, 0.0f, 0.0f, 0.15f);

	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);

	static CButtonContainer s_FilterTabButton;
	if(DoButton_MenuTab(&s_FilterTabButton, FontIcon::LIST_UL, g_Config.m_UiToolboxPage == UI_TOOLBOX_PAGE_FILTERS, &FilterTabButton, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_BROWSER_FILTER], &ColorInactive, &ColorActive))
	{
		g_Config.m_UiToolboxPage = UI_TOOLBOX_PAGE_FILTERS;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_FilterTabButton, &FilterTabButton, Localize("Server filter"));

	static CButtonContainer s_InfoTabButton;
	if(DoButton_MenuTab(&s_InfoTabButton, FontIcon::INFO, g_Config.m_UiToolboxPage == UI_TOOLBOX_PAGE_INFO, &InfoTabButton, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_BROWSER_INFO], &ColorInactive, &ColorActive))
	{
		g_Config.m_UiToolboxPage = UI_TOOLBOX_PAGE_INFO;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_InfoTabButton, &InfoTabButton, Localize("Server info"));

	static CButtonContainer s_FriendsTabButton;
	if(DoButton_MenuTab(&s_FriendsTabButton, FontIcon::HEART, g_Config.m_UiToolboxPage == UI_TOOLBOX_PAGE_FRIENDS, &FriendsTabButton, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_BROWSER_FRIENDS], &ColorInactive, &ColorActive))
	{
		g_Config.m_UiToolboxPage = UI_TOOLBOX_PAGE_FRIENDS;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_FriendsTabButton, &FriendsTabButton, Localize("Friends"));

	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
}

void CMenus::RenderServerbrowserToolBox(CUIRect ToolBox)
{
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		TClientLiquidGlass::DrawSurface(Graphics(), ToolBox, TClientLiquidGlass::ESurface::CARD, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(18.0f));
		ToolBox.Margin(TClientLiquidGlass::Px(12.0f), &ToolBox);
		if(m_GlassBrowserSidePane != UI_TOOLBOX_PAGE_FILTERS)
		{
			RenderServerbrowserInfo(ToolBox);
			return;
		}
		// 仅在点击了顶部「筛选」芯片时临时切到详细筛选视图，顶部放一条简洁返回栏
		CUIRect PaneHead, BackBtn;
		ToolBox.HSplitTop(TClientLiquidGlass::Px(28.0f), &PaneHead, &ToolBox);
		ToolBox.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &ToolBox);
		PaneHead.VSplitRight(TClientLiquidGlass::Px(68.0f), &PaneHead, &BackBtn);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		Ui()->DoLabel(&PaneHead, TCLocalize("Filters"), TClientLiquidGlass::Px(14.0f), TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
			static CButtonContainer s_BackInfoBtn;
			TClientLiquidGlass::DrawPillButton(Graphics(), BackBtn, Ui()->HotItem() == &s_BackInfoBtn, false, g_Config.m_TcUiLiquidGlass);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		Ui()->DoLabel(&BackBtn, TCLocalize("Details"), TClientLiquidGlass::Px(11.0f), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		if(Ui()->DoButtonLogic(&s_BackInfoBtn, 0, &BackBtn, BUTTONFLAG_LEFT))
			m_GlassBrowserSidePane = UI_TOOLBOX_PAGE_INFO;
		RenderServerbrowserFilters(ToolBox);
		return;
	}
	else
		ToolBox.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.3f), IGraphics::CORNER_B, 4.0f);

	switch(g_Config.m_UiToolboxPage)
	{
	case UI_TOOLBOX_PAGE_FILTERS:
		RenderServerbrowserFilters(ToolBox);
		return;
	case UI_TOOLBOX_PAGE_INFO:
		RenderServerbrowserInfo(ToolBox);
		return;
	case UI_TOOLBOX_PAGE_FRIENDS:
		RenderServerbrowserFriends(ToolBox);
		return;
	default:
		dbg_assert_failed("ui_toolbox_page invalid");
	}
}

void CMenus::RenderServerbrowser(CUIRect MainView)
{
	UpdateCommunityCache(false);

	switch(g_Config.m_UiPage)
	{
	case PAGE_INTERNET:
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_BROWSER_INTERNET);
		break;
	case PAGE_LAN:
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_BROWSER_LAN);
		if(m_ForceRefreshLanPage)
		{
			RefreshBrowserTab(true);
			m_ForceRefreshLanPage = false;
		}
		break;
	case PAGE_FAVORITES:
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_BROWSER_FAVORITES);
		break;
	case PAGE_FAVORITE_COMMUNITY_1:
	case PAGE_FAVORITE_COMMUNITY_2:
	case PAGE_FAVORITE_COMMUNITY_3:
	case PAGE_FAVORITE_COMMUNITY_4:
	case PAGE_FAVORITE_COMMUNITY_5:
		GameClient()->m_MenuBackground.ChangePosition(g_Config.m_UiPage - PAGE_FAVORITE_COMMUNITY_1 + CMenuBackground::POS_BROWSER_CUSTOM0);
		break;
	default:
		dbg_assert_failed("ui_page invalid for RenderServerbrowser: %d", g_Config.m_UiPage);
	}

	// clang-format off
	/*
		+---------------------------+ +---communities---+
		|                           | |                 |
		|                           | +------tabs-------+
		|       server list         | |                 |
		|                           | |      tool       |
		|                           | |      box        |
		+---------------------------+ |                 |
		        status box            +-----------------+
	*/
	// clang-format on

	CUIRect ServerList, StatusBox, ToolBox, TabBar;
	const bool GlassBrowser = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(GlassBrowser)
	{
		if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
			TClientLiquidGlass::DrawIngameSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(24.0f));
		else
			TClientLiquidGlass::DrawSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(28.0f));
	}
	else
		MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
	MainView.Margin(GlassBrowser ? TClientLiquidGlass::Px(14.0f) : 10.0f, &MainView);

	if(GlassBrowser)
	{
		RenderServerbrowserLiquidGlass(MainView);
		return;
	}

	MainView.VSplitRight(205.0f, &ServerList, &ToolBox);
	ServerList.VSplitRight(5.0f, &ServerList, nullptr);

	if(g_Config.m_UiPage == PAGE_INTERNET || g_Config.m_UiPage == PAGE_FAVORITES)
	{
		CUIRect CommunityFilter;
		ToolBox.HSplitTop(19.0f + 4.0f * 17.0f, &CommunityFilter, &ToolBox);
		ToolBox.HSplitTop(8.0f, nullptr, &ToolBox);
		RenderServerbrowserCommunitiesFilter(CommunityFilter);
	}

	ToolBox.HSplitTop(24.0f, &TabBar, &ToolBox);
	ServerList.HSplitBottom(65.0f, &ServerList, &StatusBox);

	bool WasListboxItemActivated;
	RenderServerbrowserServerList(ServerList, WasListboxItemActivated);
	RenderServerbrowserStatusBox(StatusBox, WasListboxItemActivated);

	RenderServerbrowserTabBar(TabBar);
	RenderServerbrowserToolBox(ToolBox);
}

void CMenus::RenderServerbrowserLiquidGlass(CUIRect MainView)
{
	// 规范 §7.2：4 行布局 browser-top / filter-chips / browser-split(1fr + 310px) / bottom-bar
	const float Gap = TClientLiquidGlass::Px(10.0f);
	CUIRect TopRow, ChipRow, SplitRow, BottomRow;
	MainView.HSplitTop(TClientLiquidGlass::Px(34.0f), &TopRow, &MainView);
	MainView.HSplitTop(Gap, nullptr, &MainView);
	MainView.HSplitTop(TClientLiquidGlass::Px(26.0f), &ChipRow, &MainView);
	MainView.HSplitTop(Gap, nullptr, &MainView);
	MainView.HSplitBottom(TClientLiquidGlass::Px(34.0f), &SplitRow, &BottomRow);
	SplitRow.HSplitBottom(Gap, &SplitRow, nullptr);

	// 1. 解析自定义分类（最多 5 个）
	const auto &vCommunities = ServerBrowser()->FavoriteCommunities();
	const int NumCommunityTabs = std::min<int>(5, vCommunities.size());
	char aaCustomTabs[5][32] = {};
	int NumCustomTabs = 0;
	{
		const char *pCustomTab = g_Config.m_TcBrCustomTabs;
		char aCustomTab[32];
		while(NumCustomTabs < (int)std::size(aaCustomTabs) && (pCustomTab = str_next_token(pCustomTab, ";", aCustomTab, sizeof(aCustomTab))))
		{
			char aTrimmed[32];
			str_copy(aTrimmed, str_utf8_skip_whitespaces(aCustomTab));
			str_utf8_trim_right(aTrimmed);
			if(aTrimmed[0] != '\0')
			{
				bool Dup = false;
				for(int i = 0; i < NumCustomTabs; ++i)
					Dup |= str_comp_nocase(aaCustomTabs[i], aTrimmed) == 0;
				if(!Dup)
					str_copy(aaCustomTabs[NumCustomTabs++], aTrimmed);
			}
		}
	}

	// ---- 第一行：左侧分类胶囊组 + "+ 添加分类" | 右侧搜索框 ----
	CUIRect CatArea, SearchField;
	const float RightWidth = std::clamp(TopRow.w * 0.48f, std::min(TClientLiquidGlass::Px(240.0f), TopRow.w * 0.44f), TopRow.w * 0.54f);
	TopRow.VSplitRight(RightWidth, &CatArea, &SearchField);
	CatArea.VSplitRight(Gap, &CatArea, nullptr);

	static CLineInput s_FilterInput(g_Config.m_BrFilterString, sizeof(g_Config.m_BrFilterString));
	if(!Ui()->IsPopupOpen() && Input()->KeyPress(KEY_F) && Input()->ModifierIsPressed())
	{
		Ui()->SetActiveItem(&s_FilterInput);
		s_FilterInput.SelectAll();
	}
	if(Ui()->DoEditBox_Search(&s_FilterInput, &SearchField, TClientLiquidGlass::Px(12.5f), !Ui()->IsPopupOpen()))
		Client()->ServerBrowserUpdate();
	{
		static char s_aSearchTip[96];
		str_format(s_aSearchTip, sizeof(s_aSearchTip), "%s: \"solo; nameless tee; kobra 2\"", Localize("Example of usage"));
		GameClient()->m_Tooltips.DoToolTip(&s_FilterInput, &SearchField, s_aSearchTip);
	}

	// 分类胶囊组 + "+ 添加分类" 按钮
		CUIRect CatPillRect, AddCatBtnRect;
		const float AddCatW = std::min(TClientLiquidGlass::Px(94.0f), CatArea.w * 0.34f);
		CatArea.VSplitRight(AddCatW, &CatPillRect, &AddCatBtnRect);
		CatPillRect.VSplitRight(TClientLiquidGlass::Px(6.0f), &CatPillRect, nullptr);

		{
			static CButtonContainer s_AddCatBtn;
			const CUIRect AddDraw = TClientLiquidGlass::ScaleRectCenter(AddCatBtnRect, TClientLiquidGlass::SamplePressScale(&s_AddCatBtn, Ui()->CheckActiveItem(&s_AddCatBtn), Ui()->HotItem() == &s_AddCatBtn));
			const bool Hot = Ui()->HotItem() == &s_AddCatBtn;
			TClientLiquidGlass::DrawPillButton(Graphics(), AddDraw, Hot, m_AddingBrowserCustomCategory, g_Config.m_TcUiLiquidGlass);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&AddDraw, TCLocalize("+ Add tab"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_AddCatBtn, 0, &AddCatBtnRect, BUTTONFLAG_LEFT))
			{
				m_AddingBrowserCustomCategory = !m_AddingBrowserCustomCategory;
				if(m_AddingBrowserCustomCategory)
					m_BrowserCustomCategoryInput.Set("");
			}
		}

		// 分类胶囊容器：基础 3 项（互联网/局域网/收藏）+ 收藏社区 + 自定义筛选标签
		const int TotalCatTabs = 3 + NumCommunityTabs + NumCustomTabs;
		TClientLiquidGlass::DrawSegPill(Graphics(), CatPillRect);
	{
		CUIRect CatInner = CatPillRect;
		CatInner.Margin(TClientLiquidGlass::Px(3.0f), &CatInner);
		std::vector<CUIRect> vTabRects(TotalCatTabs);
		const float SlotW = CatInner.w / std::max(1, TotalCatTabs);
		for(int i = 0; i < TotalCatTabs; ++i)
			CatInner.VSplitLeft(SlotW, &vTabRects[i], &CatInner);

		int ActiveCatIdx = 0;
		const int aBasicPages[3] = {PAGE_INTERNET, PAGE_LAN, PAGE_FAVORITES};
		if(m_MenuPage == PAGE_INTERNET && m_aBrowserCustomFilter[0] != '\0')
		{
			for(int c = 0; c < NumCustomTabs; ++c)
			{
				if(str_comp_nocase(m_aBrowserCustomFilter, aaCustomTabs[c]) == 0)
					ActiveCatIdx = 3 + NumCommunityTabs + c;
			}
		}
		else if(m_MenuPage >= PAGE_FAVORITE_COMMUNITY_1 && m_MenuPage < PAGE_FAVORITE_COMMUNITY_1 + NumCommunityTabs)
			ActiveCatIdx = 3 + (m_MenuPage - PAGE_FAVORITE_COMMUNITY_1);
		else
		{
			for(int i = 0; i < 3; ++i)
			{
				if(m_MenuPage == aBasicPages[i])
					ActiveCatIdx = i;
			}
		}

		// 滑动镜片
		{
			CUIRect TargetLens = vTabRects[ActiveCatIdx];
			TargetLens.Margin(TClientLiquidGlass::Px(1.0f), &TargetLens);
			static TClientLiquidGlass::SLensAnimator s_CatLens;
			bool Stretching = false;
			const CUIRect Lens = s_CatLens.Sample(ActiveCatIdx, TargetLens, &Stretching);
			TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
		}

		static CButtonContainer s_aBasicBtns[3];
		const char *apBasicLabels[3] = {Localize("Internet"), Localize("LAN"), Localize("Favorites")};
		for(int i = 0; i < 3; ++i)
		{
			const bool Sel = ActiveCatIdx == i;
			if(!Sel && Ui()->HotItem() == &s_aBasicBtns[i])
				vTabRects[i].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, vTabRects[i].h * 0.5f);
			TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
			SLabelProperties BasicProps;
			BasicProps.m_MaxWidth = std::max(0.0f, vTabRects[i].w);
			BasicProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&vTabRects[i], apBasicLabels[i], TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC, BasicProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_aBasicBtns[i], Sel, &vTabRects[i], BUTTONFLAG_LEFT))
			{
				m_aBrowserCustomFilter[0] = '\0';
				SetMenuPage(aBasicPages[i]);
			}
		}

		static CButtonContainer s_aCommBtns[5];
		for(int i = 0; i < NumCommunityTabs; ++i)
		{
			const int Idx = 3 + i;
			const int Page = PAGE_FAVORITE_COMMUNITY_1 + i;
			const bool Sel = ActiveCatIdx == Idx;
			const CCommunity *pComm = vCommunities[i];
			if(!Sel && Ui()->HotItem() == &s_aCommBtns[i])
				vTabRects[Idx].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, vTabRects[Idx].h * 0.5f);
				if(pComm)
				{
					TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
					SLabelProperties Props;
					Props.m_MaxWidth = vTabRects[Idx].w;
					Props.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&vTabRects[Idx], pComm->Name(), TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC, Props);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
					GameClient()->m_Tooltips.DoToolTip(&s_aCommBtns[i], &vTabRects[Idx], pComm->Name());
				}
			if(Ui()->DoButtonLogic(&s_aCommBtns[i], Sel, &vTabRects[Idx], BUTTONFLAG_LEFT))
			{
				m_aBrowserCustomFilter[0] = '\0';
				SetMenuPage(Page);
			}
		}

		static CButtonContainer s_aCustomBtns[5], s_aCustomDelBtns[5];
		for(int c = 0; c < NumCustomTabs; ++c)
		{
			const int Idx = 3 + NumCommunityTabs + c;
			const bool Sel = ActiveCatIdx == Idx;
			CUIRect LabelR, DelR;
			vTabRects[Idx].VSplitRight(TClientLiquidGlass::Px(16.0f), &LabelR, &DelR);
			if(!Sel && Ui()->HotItem() == &s_aCustomBtns[c])
				vTabRects[Idx].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, vTabRects[Idx].h * 0.5f);
			TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
			SLabelProperties Props;
			Props.m_MaxWidth = LabelR.w;
			Props.m_StopAtEnd = true;
			Ui()->DoLabel(&LabelR, aaCustomTabs[c], TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC, Props);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, Ui()->HotItem() == &s_aCustomDelBtns[c] ? 1.0f : 0.65f));
			Ui()->DoLabel(&DelR, "×", TClientLiquidGlass::Px(11.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_aCustomDelBtns[c], 0, &DelR, BUTTONFLAG_LEFT))
			{
				char aUpdated[sizeof(g_Config.m_TcBrCustomTabs)] = "";
				if(str_comp_nocase(m_aBrowserCustomFilter, aaCustomTabs[c]) == 0)
					m_aBrowserCustomFilter[0] = '\0';
				for(int k = 0; k < NumCustomTabs; ++k)
				{
					if(k == c)
						continue;
					if(aUpdated[0] != '\0')
						str_append(aUpdated, ";", sizeof(aUpdated));
					str_append(aUpdated, aaCustomTabs[k], sizeof(aUpdated));
				}
				str_copy(g_Config.m_TcBrCustomTabs, aUpdated);
			}
			else if(Ui()->DoButtonLogic(&s_aCustomBtns[c], Sel, &LabelR, BUTTONFLAG_LEFT))
			{
				str_copy(m_aBrowserCustomFilter, aaCustomTabs[c]);
				SetMenuPage(PAGE_INTERNET);
			}
		}

		const int MaxPage = PAGE_FAVORITES + NumCommunityTabs;
		if(!Ui()->IsPopupOpen() && CLineInput::GetActiveInput() == nullptr && Input()->KeyPress(KEY_RIGHT))
			SetMenuPage(m_MenuPage >= MaxPage ? PAGE_INTERNET : m_MenuPage + 1);
		if(!Ui()->IsPopupOpen() && CLineInput::GetActiveInput() == nullptr && Input()->KeyPress(KEY_LEFT))
			SetMenuPage(m_MenuPage <= PAGE_INTERNET ? MaxPage : m_MenuPage - 1);
	}

	// ---- 第二行：4 个快捷筛选芯片 ----
	int OnlineFriendServers = 0;
	for(int i = 0; i < ServerBrowser()->NumServers(); ++i)
	{
		if(ServerBrowser()->Get(i)->m_FriendState != IFriends::FRIEND_NO)
			++OnlineFriendServers;
	}
	char aFriendsChip[96];
	str_format(aFriendsChip, sizeof(aFriendsChip), "%s (%d)", TCLocalize("Friends in server"), OnlineFriendServers);
	const bool LowPingSort = g_Config.m_BrSort == IServerBrowser::SORT_PING && g_Config.m_BrSortOrder == 0;
	static CButtonContainer s_ChipEmpty, s_ChipSlot, s_ChipFriends, s_ChipPing;
	auto DrawFilterChip = [&](CButtonContainer *pId, const char *pText, bool On, bool GreenDot = false) -> bool {
		const float TextW = TextRender()->TextWidth(TClientLiquidGlass::Px(11.5f), pText);
		const float ChipW = TextW + TClientLiquidGlass::Px(GreenDot ? 36.0f : 24.0f);
		CUIRect ChipRect;
		ChipRow.VSplitLeft(std::min(ChipW, ChipRow.w), &ChipRect, &ChipRow);
		ChipRow.VSplitLeft(TClientLiquidGlass::Px(6.0f), nullptr, &ChipRow);
		const CUIRect DrawRect = TClientLiquidGlass::ScaleRectCenter(ChipRect, TClientLiquidGlass::SamplePressScale(pId, Ui()->CheckActiveItem(pId), Ui()->HotItem() == pId));
			// 修复 FilterChip 导致白边：使用 DrawPillButton (PillButton 包含内边框 AA 逻辑)
			const bool Hot = Ui()->HotItem() == pId;
			TClientLiquidGlass::DrawPillButton(Graphics(), DrawRect, Hot || On, On, g_Config.m_TcUiLiquidGlass);
		CUIRect LabelRect = DrawRect;
		LabelRect.VMargin(TClientLiquidGlass::Px(10.0f), &LabelRect);
		if(GreenDot)
		{
			CUIRect Dot;
			LabelRect.VSplitLeft(TClientLiquidGlass::Px(6.0f), &Dot, &LabelRect);
			LabelRect.VSplitLeft(TClientLiquidGlass::Px(5.0f), nullptr, &LabelRect);
			Dot.h = Dot.w;
			Dot.y = DrawRect.y + (DrawRect.h - Dot.h) * 0.5f;
			Dot.Draw(ColorRGBA(0.2039f, 0.7804f, 0.3490f, 1.0f), IGraphics::CORNER_ALL, Dot.h * 0.5f);
		}
		TextRender()->TextColor(On ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
		Ui()->DoLabel(&LabelRect, pText, TClientLiquidGlass::Px(11.5f), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return Ui()->DoButtonLogic(pId, 0, &ChipRect, BUTTONFLAG_LEFT) != 0;
	};
	if(DrawFilterChip(&s_ChipEmpty, Localize("Has people playing"), g_Config.m_BrFilterEmpty != 0))
	{
		g_Config.m_BrFilterEmpty ^= 1;
		Client()->ServerBrowserUpdate();
	}
	if(DrawFilterChip(&s_ChipSlot, Localize("Server not full"), g_Config.m_BrFilterFull != 0))
	{
		g_Config.m_BrFilterFull ^= 1;
		Client()->ServerBrowserUpdate();
	}
	if(DrawFilterChip(&s_ChipFriends, aFriendsChip, g_Config.m_BrFilterFriends != 0, true))
	{
		g_Config.m_BrFilterFriends ^= 1;
		Client()->ServerBrowserUpdate();
	}
	if(DrawFilterChip(&s_ChipPing, TCLocalize("Low ping first"), LowPingSort))
	{
		g_Config.m_BrSort = IServerBrowser::SORT_PING;
		g_Config.m_BrSortOrder = 0;
	}
	static CButtonContainer s_ChipMoreFilters;
	if(DrawFilterChip(&s_ChipMoreFilters, TCLocalize("Filters"), m_GlassBrowserSidePane == UI_TOOLBOX_PAGE_FILTERS))
	{
		m_GlassBrowserSidePane = (m_GlassBrowserSidePane == UI_TOOLBOX_PAGE_FILTERS) ? UI_TOOLBOX_PAGE_INFO : UI_TOOLBOX_PAGE_FILTERS;
	}

	// ---- 第三行：左侧服务器列表 + 右侧详情栏（受 34% 行宽上限约束） ----
	CUIRect ServerList, ToolBox;
	const float ToolBoxWidth = std::min(TClientLiquidGlass::Px(310.0f), SplitRow.w * 0.34f);
	SplitRow.VSplitRight(ToolBoxWidth, &ServerList, &ToolBox);
	ServerList.VSplitRight(Gap, &ServerList, nullptr);

	bool WasListboxItemActivated = false;
	RenderServerbrowserServerList(ServerList, WasListboxItemActivated);
	RenderServerbrowserToolBox(ToolBox);

	// ---- 第四行：地址框 + 复制地址 + 进入服务器 + 刷新列表 + 在线统计 ----
	CUIRect AddrInputRect, CopyBtnRect, JoinBtnRect, RefreshBtnRect, StatsRect;
	const float AddrW = std::min(TClientLiquidGlass::Px(280.0f), BottomRow.w * 0.36f);
	BottomRow.VSplitLeft(AddrW, &AddrInputRect, &BottomRow);
	BottomRow.VSplitLeft(TClientLiquidGlass::Px(8.0f), nullptr, &BottomRow);
	BottomRow.VSplitLeft(std::min(TClientLiquidGlass::Px(84.0f), BottomRow.w * 0.30f), &CopyBtnRect, &BottomRow);
	BottomRow.VSplitLeft(TClientLiquidGlass::Px(8.0f), nullptr, &BottomRow);
	BottomRow.VSplitLeft(std::min(TClientLiquidGlass::Px(104.0f), BottomRow.w * 0.45f), &JoinBtnRect, &BottomRow);
	BottomRow.VSplitLeft(TClientLiquidGlass::Px(8.0f), nullptr, &BottomRow);
	BottomRow.VSplitLeft(std::min(TClientLiquidGlass::Px(96.0f), BottomRow.w * 0.42f), &RefreshBtnRect, &StatsRect);

	static CLineInput s_ServerAddressInput(g_Config.m_UiServerAddress, sizeof(g_Config.m_UiServerAddress));
	s_ServerAddressInput.SetEmptyText("127.0.0.1:8303");
	if(Ui()->DoClearableEditBox(&s_ServerAddressInput, &AddrInputRect, TClientLiquidGlass::Px(12.5f)))
		m_ServerBrowserShouldRevealSelection = true;

			// 规范 §5.3 pill-btn + §4.3 按下缩放：移除硬编码 0.16f 白边，改用玻璃模式标准透明底边
			static CButtonContainer s_CopyAddrBtn, s_JoinManualBtn;
			{
				const CUIRect CopyDraw = TClientLiquidGlass::ScaleRectCenter(CopyBtnRect, TClientLiquidGlass::SamplePressScale(&s_CopyAddrBtn, Ui()->CheckActiveItem(&s_CopyAddrBtn), Ui()->HotItem() == &s_CopyAddrBtn));
				const bool Hot = Ui()->HotItem() == &s_CopyAddrBtn;
				TClientLiquidGlass::DrawPillButton(Graphics(), CopyDraw, Hot, false, g_Config.m_TcUiLiquidGlass);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				Ui()->DoLabel(&CopyDraw, TCLocalize("Copy address"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_CopyAddrBtn, 0, &CopyBtnRect, BUTTONFLAG_LEFT) && g_Config.m_UiServerAddress[0] != '\0')
					Input()->SetClipboardText(g_Config.m_UiServerAddress);
			}
			{
				const CUIRect JoinDraw = TClientLiquidGlass::ScaleRectCenter(JoinBtnRect, TClientLiquidGlass::SamplePressScale(&s_JoinManualBtn, Ui()->CheckActiveItem(&s_JoinManualBtn), Ui()->HotItem() == &s_JoinManualBtn));
				TClientLiquidGlass::DrawAccent(Graphics(), JoinDraw, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, JoinDraw.h * 0.5f);
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f));
				Ui()->DoLabel(&JoinDraw, TCLocalize("Join server"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_JoinManualBtn, 0, &JoinBtnRect, BUTTONFLAG_LEFT) || WasListboxItemActivated || (!Ui()->IsPopupOpen() && Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER)))
					Connect(g_Config.m_UiServerAddress);
			}

			// 刷新列表（进入服务器右侧）
			{
				static CButtonContainer s_RefreshBtn;
				const bool Refreshing = ServerBrowser()->IsRefreshing() || ServerBrowser()->IsGettingServerlist();
				const CUIRect RefreshDraw = TClientLiquidGlass::ScaleRectCenter(RefreshBtnRect, TClientLiquidGlass::SamplePressScale(&s_RefreshBtn, Ui()->CheckActiveItem(&s_RefreshBtn), Ui()->HotItem() == &s_RefreshBtn));
				const bool Hot = Ui()->HotItem() == &s_RefreshBtn;
				TClientLiquidGlass::DrawPillButton(Graphics(), RefreshDraw, Hot, false, g_Config.m_TcUiLiquidGlass);
				char aRefLabel[64];
				str_format(aRefLabel, sizeof(aRefLabel), Refreshing ? "%s…" : "%s", TCLocalize("Refresh list"));
				TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				Ui()->DoLabel(&RefreshDraw, aRefLabel, TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Ui()->DoButtonLogic(&s_RefreshBtn, 0, &RefreshBtnRect, BUTTONFLAG_LEFT) || (!Ui()->IsPopupOpen() && (Input()->KeyPress(KEY_F5) || (Input()->KeyPress(KEY_R) && Input()->ModifierIsPressed()))))
					RefreshBrowserTab(true);
			}

		{
		int TotalPlayers = 0;
		for(int i = 0; i < ServerBrowser()->NumSortedServers(); ++i)
			TotalPlayers += ServerBrowser()->SortedGet(i)->m_NumFilteredPlayers;
		char aStats[128];
		if(ServerBrowser()->IsRefreshing() && ServerBrowser()->LoadingProgression() < 100)
			str_format(aStats, sizeof(aStats), "%d%% · %d/%d · %d", ServerBrowser()->LoadingProgression(), ServerBrowser()->NumSortedServers(), ServerBrowser()->NumServers(), TotalPlayers);
		else
			str_format(aStats, sizeof(aStats), "%d / %d · %d %s", ServerBrowser()->NumSortedServers(), ServerBrowser()->NumServers(), TotalPlayers, Localize("Players"));
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
		SLabelProperties StatsProps;
		StatsProps.m_MaxWidth = std::max(0.0f, StatsRect.w);
		StatsProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&StatsRect, aStats, TClientLiquidGlass::Px(11.5f), TEXTALIGN_MR, StatsProps);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	// ---- 添加分类弹出层（最后绘制，置于最顶层）----
	if(m_AddingBrowserCustomCategory)
	{
		CUIRect Popover;
		Popover.w = TClientLiquidGlass::Px(280.0f);
		Popover.h = TClientLiquidGlass::Px(116.0f);
		Popover.x = std::min(AddCatBtnRect.x, MainView.x + MainView.w - Popover.w);
		Popover.y = TopRow.y + TopRow.h + TClientLiquidGlass::Px(6.0f);
		TClientLiquidGlass::DrawSurface(Graphics(), Popover, TClientLiquidGlass::ESurface::POPOVER, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(20.0f));
		Popover.Margin(TClientLiquidGlass::Px(12.0f), &Popover);

		CUIRect TitleR, PresetR, InputRowR, EntryR, ConfirmR;
		Popover.HSplitTop(TClientLiquidGlass::Px(16.0f), &TitleR, &Popover);
		Popover.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &Popover);
		Popover.HSplitTop(TClientLiquidGlass::Px(26.0f), &PresetR, &Popover);
		Popover.HSplitTop(TClientLiquidGlass::Px(9.0f), nullptr, &Popover);
		Popover.HSplitTop(TClientLiquidGlass::Px(30.0f), &InputRowR, &Popover);

		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
		Ui()->DoLabel(&TitleR, TCLocalize("Add category / tag"), TClientLiquidGlass::Px(11.5f), TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		auto AddCustomTab = [&](const char *pRaw) {
			char aNew[32];
			str_utf8_truncate(aNew, sizeof(aNew), str_utf8_skip_whitespaces(pRaw), 24);
			str_utf8_trim_right(aNew);
			bool Dup = false;
			for(int c = 0; c < NumCustomTabs; ++c)
				Dup |= str_comp_nocase(aaCustomTabs[c], aNew) == 0;
			const int Used = str_length(g_Config.m_TcBrCustomTabs);
			if(aNew[0] != '\0' && str_find(aNew, ";") == nullptr && !Dup && NumCustomTabs < 5 && Used + str_length(aNew) + (Used > 0) < (int)sizeof(g_Config.m_TcBrCustomTabs))
			{
				if(Used > 0)
					str_append(g_Config.m_TcBrCustomTabs, ";", sizeof(g_Config.m_TcBrCustomTabs));
				str_append(g_Config.m_TcBrCustomTabs, aNew, sizeof(g_Config.m_TcBrCustomTabs));
				str_copy(m_aBrowserCustomFilter, aNew);
				SetMenuPage(PAGE_INTERNET);
				m_AddingBrowserCustomCategory = false;
			}
			else
				m_BrowserCustomCategoryInput.Set("");
		};

		static const char *apPresets[4] = {"Gores", "FNG", "CHN", "Novice"};
		static CButtonContainer s_aPresetBtns[4];
		for(int i = 0; i < 4; ++i)
		{
			CUIRect Chip;
			PresetR.VSplitLeft(PresetR.w / (4 - i), &Chip, &PresetR);
			if(i < 3)
				Chip.VSplitRight(TClientLiquidGlass::Px(4.0f), &Chip, nullptr);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), Chip,
				ColorRGBA(1.0f, 1.0f, 1.0f, Ui()->HotItem() == &s_aPresetBtns[i] ? 0.14f : 0.085f),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_ALL, Chip.h * 0.5f, 1.0f);
			char aPresetLabel[32];
			str_format(aPresetLabel, sizeof(aPresetLabel), "+ %s", apPresets[i]);
			TextRender()->TextColor(ColorRGBA(0.949f, 0.957f, 0.980f, 0.86f));
			Ui()->DoLabel(&Chip, aPresetLabel, TClientLiquidGlass::Px(11.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_aPresetBtns[i], 0, &Chip, BUTTONFLAG_LEFT))
				AddCustomTab(apPresets[i]);
		}

		InputRowR.VSplitRight(TClientLiquidGlass::Px(54.0f), &EntryR, &ConfirmR);
		EntryR.VSplitRight(TClientLiquidGlass::Px(6.0f), &EntryR, nullptr);
		m_BrowserCustomCategoryInput.SetEmptyText(Localize("Search"));
		Ui()->DoEditBox(&m_BrowserCustomCategoryInput, &EntryR, TClientLiquidGlass::Px(12.0f));
		static CButtonContainer s_ConfirmAddBtn;
		TClientLiquidGlass::DrawAccent(Graphics(), ConfirmR, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, ConfirmR.h * 0.5f);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f));
		Ui()->DoLabel(&ConfirmR, Localize("Add"), TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		if(Ui()->DoButtonLogic(&s_ConfirmAddBtn, 0, &ConfirmR, BUTTONFLAG_LEFT) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
			AddCustomTab(m_BrowserCustomCategoryInput.GetString());
		else if(Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
			m_AddingBrowserCustomCategory = false;
	}
}

template<typename F>
bool CMenus::PrintHighlighted(const char *pName, F &&PrintFn)
{
	const char *pStr = g_Config.m_BrFilterString;
	char aFilterStr[sizeof(g_Config.m_BrFilterString)];
	char aFilterStrTrimmed[sizeof(g_Config.m_BrFilterString)];
	while((pStr = str_next_token(pStr, IServerBrowser::SEARCH_EXCLUDE_TOKEN, aFilterStr, sizeof(aFilterStr))))
	{
		str_copy(aFilterStrTrimmed, str_utf8_skip_whitespaces(aFilterStr));
		str_utf8_trim_right(aFilterStrTrimmed);
		// highlight the parts that matches
		const char *pFilteredStr;
		int FilterLen = str_length(aFilterStrTrimmed);
		if(aFilterStrTrimmed[0] == '"' && aFilterStrTrimmed[FilterLen - 1] == '"')
		{
			aFilterStrTrimmed[FilterLen - 1] = '\0';
			pFilteredStr = str_comp(pName, &aFilterStrTrimmed[1]) == 0 ? pName : nullptr;
			FilterLen -= 2;
		}
		else
		{
			const char *pFilteredStrEnd;
			pFilteredStr = str_utf8_find_nocase(pName, aFilterStrTrimmed, &pFilteredStrEnd);
			if(pFilteredStr != nullptr && pFilteredStrEnd != nullptr)
				FilterLen = pFilteredStrEnd - pFilteredStr;
		}
		if(pFilteredStr)
		{
			PrintFn(pFilteredStr, FilterLen);
			return true;
		}
	}
	return false;
}

CTeeRenderInfo CMenus::GetTeeRenderInfo(vec2 Size, const char *pSkinName, bool CustomSkinColors, int CustomSkinColorBody, int CustomSkinColorFeet) const
{
	CTeeRenderInfo TeeInfo;
	TeeInfo.Apply(GameClient()->m_Skins.Find(pSkinName));
	TeeInfo.ApplyColors(CustomSkinColors, CustomSkinColorBody, CustomSkinColorFeet);
	TeeInfo.m_Size = std::min(Size.x, Size.y);
	return TeeInfo;
}

void CMenus::ConchainFriendlistUpdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	CMenus *pThis = ((CMenus *)pUserData);
	if(pResult->NumArguments() >= 1 && (pThis->Client()->State() == IClient::STATE_OFFLINE || pThis->Client()->State() == IClient::STATE_ONLINE))
	{
		pThis->FriendlistOnUpdate();
		pThis->Client()->ServerBrowserUpdate();
	}
}

void CMenus::ConchainFavoritesUpdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments() >= 1 && g_Config.m_UiPage == PAGE_FAVORITES)
		((CMenus *)pUserData)->ServerBrowser()->Refresh(IServerBrowser::TYPE_FAVORITES);
}

void CMenus::ConchainCommunitiesUpdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	CMenus *pThis = static_cast<CMenus *>(pUserData);
	if(pResult->NumArguments() >= 1 && (g_Config.m_UiPage == PAGE_INTERNET || g_Config.m_UiPage == PAGE_FAVORITES || (g_Config.m_UiPage >= PAGE_FAVORITE_COMMUNITY_1 && g_Config.m_UiPage <= PAGE_FAVORITE_COMMUNITY_5)))
	{
		pThis->UpdateCommunityCache(true);
		pThis->Client()->ServerBrowserUpdate();
	}
}

void CMenus::ConchainUiPageUpdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	CMenus *pThis = static_cast<CMenus *>(pUserData);
	if(pResult->NumArguments() >= 1)
	{
		if(g_Config.m_UiPage >= PAGE_FAVORITE_COMMUNITY_1 && g_Config.m_UiPage <= PAGE_FAVORITE_COMMUNITY_5 &&
			(size_t)(g_Config.m_UiPage - PAGE_FAVORITE_COMMUNITY_1) >= pThis->ServerBrowser()->FavoriteCommunities().size())
		{
			// Reset page to internet when there is no favorite community for this page.
			g_Config.m_UiPage = PAGE_INTERNET;
		}

		pThis->SetMenuPage(g_Config.m_UiPage);
	}
}

void CMenus::UpdateCommunityCache(bool Force)
{
	if(g_Config.m_UiPage >= PAGE_FAVORITE_COMMUNITY_1 && g_Config.m_UiPage <= PAGE_FAVORITE_COMMUNITY_5 &&
		(size_t)(g_Config.m_UiPage - PAGE_FAVORITE_COMMUNITY_1) >= ServerBrowser()->FavoriteCommunities().size())
	{
		// Reset page to internet when there is no favorite community for this page,
		// i.e. when favorite community is removed via console while the page is open.
		// This also updates the community cache because the page is changed.
		SetMenuPage(PAGE_INTERNET);
	}
	else
	{
		ServerBrowser()->CommunityCache().Update(Force);
	}
}
