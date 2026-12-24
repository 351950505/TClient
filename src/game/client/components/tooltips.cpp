#include "tooltips.h"

#include <base/time.h>

#include <engine/shared/config.h>

#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>

CTooltips::CTooltips()
{
	CTooltips::OnReset();
}

void CTooltips::OnReset()
{
	m_HoverTime = -1;
	m_Tooltips.clear();
	ClearActiveTooltip();
}

void CTooltips::SetActiveTooltip(CTooltip &Tooltip)
{
	m_ActiveTooltip.emplace(Tooltip);
}

inline void CTooltips::ClearActiveTooltip()
{
	m_ActiveTooltip.reset();
	m_PreviousTooltip.reset();
}

// TClient
void CTooltips::SetFadeTime(const void *pId, float Time)
{
	uintptr_t Id = reinterpret_cast<uintptr_t>(pId);
	const auto It = m_Tooltips.find(Id);
	if(It != m_Tooltips.end())
	{
		It->second.m_FadeTime = Time;
	}
}

void CTooltips::DoToolTip(const void *pId, const CUIRect *pNearRect, const char *pText, float WidthHint)
{
	uintptr_t Id = reinterpret_cast<uintptr_t>(pId);
	const auto &[Entry, WasInserted] = m_Tooltips.emplace(Id, CTooltip{
									  pId,
									  *pNearRect,
									  pText,
									  WidthHint,
									  false});
	CTooltip &Tooltip = Entry->second;

	if(!WasInserted)
	{
		Tooltip.m_Rect = *pNearRect; // update in case of window resize
		Tooltip.m_pText = pText; // update in case of language change
		Tooltip.m_WidthHint = WidthHint;
	}

	Tooltip.m_OnScreen = true;

	if(Ui()->HotItem() == Tooltip.m_pId)
	{
		SetActiveTooltip(Tooltip);
	}
}

void CTooltips::OnRender()
{
	if(m_ActiveTooltip.has_value())
	{
		CTooltip &Tooltip = m_ActiveTooltip.value();

		if(Ui()->HotItem() != Tooltip.m_pId || !Tooltip.m_Rect.Inside(Ui()->MousePos()))
		{
			Tooltip.m_OnScreen = false;
			ClearActiveTooltip();
			return;
		}
		if(!Tooltip.m_OnScreen)
			return;

		// Reset hover time if a different tooltip is active.
		// Only reset hover time when rendering, because multiple tooltips can be
		// activated in the same frame, but only the last one should be rendered.
		if(!m_PreviousTooltip.has_value() || m_PreviousTooltip.value().get().m_pText != Tooltip.m_pText)
			m_HoverTime = time_get();
		m_PreviousTooltip.emplace(Tooltip);

		// Delay tooltip until 1 second passed. Start fade-in in the last 0.25 seconds.
		float SecondsBeforeFadeIn = 0.75f;

		SecondsBeforeFadeIn = Tooltip.m_FadeTime;

		const float SecondsSinceActivation = (time_get() - m_HoverTime) / (float)time_freq();
		if(SecondsSinceActivation < SecondsBeforeFadeIn)
			return;
		constexpr float SecondsFadeIn = 0.25f;
		const float AlphaFactor = SecondsSinceActivation < SecondsBeforeFadeIn + SecondsFadeIn ? (SecondsSinceActivation - SecondsBeforeFadeIn) / SecondsFadeIn : 1.0f;

		const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
		const float FontSize = LiquidGlass ? TClientLiquidGlass::Px(12.0f) : 14.0f;
		const float Margin = LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 5.0f;
		const float PadX = LiquidGlass ? TClientLiquidGlass::Px(11.0f) : 5.0f;
		const float PadY = LiquidGlass ? TClientLiquidGlass::Px(6.5f) : 5.0f;

		const CUIRect *pScreen = Ui()->Screen();
		const float MaxTextW = std::max(FontSize * 2.0f, pScreen->w - 2.0f * (Margin + PadX));
		const float DefaultWrapW = LiquidGlass ? TClientLiquidGlass::Px(340.0f) : 340.0f;
		const float EffectiveLineWidth = Tooltip.m_WidthHint > 0.0f ? std::min(Tooltip.m_WidthHint, MaxTextW) : std::min(DefaultWrapW, MaxTextW);

		const STextBoundingBox BoundingBox = TextRender()->TextBoundingBox(FontSize, Tooltip.m_pText, -1, EffectiveLineWidth);
		CUIRect Rect;
		Rect.w = BoundingBox.m_W + 2.0f * PadX;
		Rect.h = BoundingBox.m_H + 2.0f * PadY;

		Rect.w = std::min(Rect.w, std::max(2.0f * PadX + FontSize, pScreen->w - 2.0f * Margin));
		Rect.h = std::min(Rect.h, std::max(2.0f * PadY + FontSize, pScreen->h - 2.0f * Margin));
		const float MaxX = std::max(Margin, pScreen->w - Rect.w - Margin);
		const float MaxY = std::max(Margin, pScreen->h - Rect.h - Margin);

		// Try the top side.
		if(Tooltip.m_Rect.y - Rect.h - Margin > pScreen->y)
		{
			Rect.x = std::clamp(Ui()->MouseX() - Rect.w / 2.0f, Margin, MaxX);
			Rect.y = Tooltip.m_Rect.y - Rect.h - Margin;
		}
		// Try the bottom side.
		else if(Tooltip.m_Rect.y + Tooltip.m_Rect.h + Margin + Rect.h < pScreen->h)
		{
			Rect.x = std::clamp(Ui()->MouseX() - Rect.w / 2.0f, Margin, MaxX);
			Rect.y = Tooltip.m_Rect.y + Tooltip.m_Rect.h + Margin;
		}
		// Try the right side.
		else if(Tooltip.m_Rect.x + Tooltip.m_Rect.w + Margin + Rect.w < pScreen->w)
		{
			Rect.x = Tooltip.m_Rect.x + Tooltip.m_Rect.w + Margin;
			Rect.y = std::clamp(Ui()->MouseY() - Rect.h / 2.0f, Margin, MaxY);
		}
		// Try the left side.
		else if(Tooltip.m_Rect.x - Rect.w - Margin > pScreen->x)
		{
			Rect.x = Tooltip.m_Rect.x - Rect.w - Margin;
			Rect.y = std::clamp(Ui()->MouseY() - Rect.h / 2.0f, Margin, MaxY);
		}
		else
		{
			Rect.x = std::clamp(Ui()->MouseX() - Rect.w / 2.0f, Margin, MaxX);
			Rect.y = std::clamp(Tooltip.m_Rect.y - Rect.h - Margin, Margin, MaxY);
		}

		if(LiquidGlass)
		{
			Rect.y += (1.0f - AlphaFactor) * TClientLiquidGlass::Px(2.5f);
			const float Rounding = std::min(TClientLiquidGlass::Px(10.0f), Rect.h * 0.5f);
			CUIRect Shadow = Rect;
			Shadow.y += TClientLiquidGlass::Px(2.0f);
			Shadow.Margin(-TClientLiquidGlass::Px(1.5f), &Shadow);
			const ColorRGBA ShadowCol(0.0f, 0.0f, 0.0f, 0.22f * AlphaFactor);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), Shadow, ShadowCol, ShadowCol, ShadowCol, ShadowCol, IGraphics::CORNER_ALL, Rounding + TClientLiquidGlass::Px(1.5f));

			const auto Colors = TClientLiquidGlass::SurfaceColors(TClientLiquidGlass::ESurface::POPOVER, g_Config.m_TcUiBackgroundOpacity);
			const ColorRGBA Top = Colors.m_Top.WithMultipliedAlpha(AlphaFactor);
			const ColorRGBA Bot = Colors.m_Bottom.WithMultipliedAlpha(AlphaFactor);
			TClientLiquidGlass::DrawRoundedGradient(Graphics(), Rect, Top, Top, Bot, Bot, IGraphics::CORNER_ALL, Rounding);
			TClientLiquidGlass::DrawRoundedBorder(Graphics(), Rect,
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.36f * AlphaFactor),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f * AlphaFactor),
				IGraphics::CORNER_ALL, Rounding, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
		}
		else
		{
			Rect.Draw(ColorRGBA(0.2f, 0.2f, 0.2f, 0.8f * AlphaFactor), IGraphics::CORNER_ALL, PadX);
		}
		Rect.VMargin(PadX, &Rect);
		Rect.HMargin(PadY, &Rect);

		CTextCursor Cursor;
		Cursor.SetPosition(Rect.TopLeft());
		Cursor.m_FontSize = FontSize;
		Cursor.m_LineWidth = std::max(FontSize, std::max(Rect.w, EffectiveLineWidth));
		if(Rect.w > FontSize)
			Cursor.m_LineWidth = std::min(EffectiveLineWidth, Rect.w + 1.0f);

		STextContainerIndex TextContainerIndex;
		const unsigned OldRenderFlags = TextRender()->GetRenderFlags();
		TextRender()->SetRenderFlags(OldRenderFlags | TEXT_RENDER_FLAG_ONE_TIME_USE);
		TextRender()->CreateTextContainer(TextContainerIndex, &Cursor, Tooltip.m_pText);
		TextRender()->SetRenderFlags(OldRenderFlags);

		if(TextContainerIndex.Valid())
		{
			ColorRGBA TextColor = LiquidGlass ? ColorRGBA(0.96f, 0.97f, 1.0f, 0.96f * AlphaFactor) : TextRender()->DefaultTextColor().WithMultipliedAlpha(AlphaFactor);
			ColorRGBA OutlineColor = LiquidGlass ? ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f) : TextRender()->DefaultTextOutlineColor().WithMultipliedAlpha(AlphaFactor);
			TextRender()->RenderTextContainer(TextContainerIndex, TextColor, OutlineColor);
		}

		TextRender()->DeleteTextContainer(TextContainerIndex);

		Tooltip.m_OnScreen = false;
	}
}
