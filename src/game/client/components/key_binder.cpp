/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "key_binder.h"

#include <base/color.h>

#include <engine/font_icons.h>

#include <game/client/components/binds.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>

bool CKeyBinder::OnInput(const IInput::CEvent &Event)
{
	if(!m_TakeKey)
	{
		return false;
	}

	if(Event.m_Flags & IInput::FLAG_RELEASE)
	{
		int ModifierCombination = CBinds::GetModifierMask(Input());
		if(ModifierCombination == CBinds::GetModifierMaskOfKey(Event.m_Key))
		{
			ModifierCombination = KeyModifier::NONE;
		}
		m_Key = {Event.m_Key, ModifierCombination};
		m_TakeKey = false;
	}
	return true;
}

CKeyBinder::CKeyReaderResult CKeyBinder::DoKeyReader(CButtonContainer *pReaderButton, CButtonContainer *pClearButton, const CUIRect *pRect, const CBindSlot &CurrentBind, bool Activate)
{
	CKeyReaderResult Result = {CurrentBind, false};

	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	CUIRect KeyReaderButton, ClearButton;
	pRect->VSplitRight(LiquidGlass ? std::max(pRect->h, TClientLiquidGlass::Px(24.0f)) : pRect->h, &KeyReaderButton, &ClearButton);

	int ClearButtonResult = 0;
	if(LiquidGlass)
	{
		const bool EmptyBind = Result.m_Bind == CBindSlot(KEY_UNKNOWN, KeyModifier::NONE);
		const bool ClearHot = !EmptyBind && (Ui()->HotItem() == pClearButton || Ui()->CheckActiveItem(pClearButton));
		const ColorRGBA ClearFill = ClearHot ? ColorRGBA(1.0f, 0.34f, 0.30f, 0.28f) : ColorRGBA(1.0f, 1.0f, 1.0f, EmptyBind ? 0.04f : 0.085f);
		const ColorRGBA ClearBorder = ClearHot ? ColorRGBA(1.0f, 0.42f, 0.38f, 0.45f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f);
		TClientLiquidGlass::DrawOutlinedPill(Graphics(), ClearButton, ClearFill, ClearBorder, IGraphics::CORNER_R, TClientLiquidGlass::Px(7.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
		TextRender()->TextColor(EmptyBind ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.26f) : (ClearHot ? ColorRGBA(1.0f, 0.86f, 0.84f, 0.98f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.72f)));
		Ui()->DoLabel(&ClearButton, FontIcon::TRASH, std::min(ClearButton.h * 0.50f, TClientLiquidGlass::Px(11.0f)), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->SetRenderFlags(0);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		ClearButtonResult = Ui()->DoButtonLogic(pClearButton, EmptyBind ? 1 : 0, &ClearButton, BUTTONFLAG_LEFT);
	}
	else
	{
		ClearButtonResult = Ui()->DoButton_FontIcon(
			pClearButton, FontIcon::TRASH,
			Result.m_Bind == CBindSlot(KEY_UNKNOWN, KeyModifier::NONE) ? 1 : 0,
			&ClearButton, BUTTONFLAG_LEFT, IGraphics::CORNER_R);
	}

	const int ButtonResult = Ui()->DoButtonLogic(pReaderButton, 0, &KeyReaderButton, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);
	if(ButtonResult == 1 || Activate)
	{
		m_pKeyReaderId = pReaderButton;
		m_TakeKey = true;
		m_Key = std::nullopt;
	}
	else if(ButtonResult == 2 || ClearButtonResult != 0)
	{
		Result.m_Bind = CBindSlot(KEY_UNKNOWN, KeyModifier::NONE);
	}

	if(m_pKeyReaderId == pReaderButton && m_Key.has_value())
	{
		if(m_Key.value().m_Key == KEY_ESCAPE)
		{
			Result.m_Aborted = true;
		}
		else
		{
			Result.m_Bind = m_Key.value();
		}
		m_pKeyReaderId = nullptr;
		m_Key = std::nullopt;
		Ui()->SetActiveItem(nullptr);
	}

	char aBuf[64];
	if(m_pKeyReaderId == pReaderButton && m_TakeKey)
	{
		str_copy(aBuf, Localize("Press a key…"));
	}
	else if(Result.m_Bind.m_Key == KEY_UNKNOWN)
	{
		aBuf[0] = '\0';
	}
	else
	{
		GameClient()->m_Binds.GetKeyBindName(Result.m_Bind.m_Key, Result.m_Bind.m_ModifierMask, aBuf, sizeof(aBuf));
	}

	if(LiquidGlass)
	{
		const bool Taking = m_pKeyReaderId == pReaderButton && m_TakeKey;
		const bool Hot = Ui()->HotItem() == pReaderButton || Ui()->CheckActiveItem(pReaderButton);
		const ColorRGBA Fill = Taking ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.28f) : ColorRGBA(1.0f, 1.0f, 1.0f, Hot ? 0.15f : 0.085f);
		const ColorRGBA Border = Taking ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f);
		TClientLiquidGlass::DrawOutlinedPill(Graphics(), KeyReaderButton, Fill, Border, IGraphics::CORNER_L, TClientLiquidGlass::Px(7.0f), TClientLiquidGlass::OnePhysicalPixel(Graphics()));
		CUIRect Label;
		KeyReaderButton.HMargin(1.0f, &Label);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		Ui()->DoLabel(&Label, aBuf, std::min(Label.h * CUi::ms_FontmodHeight, TClientLiquidGlass::Px(12.0f)), TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		const ColorRGBA Color = m_pKeyReaderId == pReaderButton && m_TakeKey ? ColorRGBA(0.0f, 1.0f, 0.0f, 0.4f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.5f * Ui()->ButtonColorMul(pReaderButton));
		KeyReaderButton.Draw(Color, IGraphics::CORNER_L, 5.0f);
		CUIRect Label;
		KeyReaderButton.HMargin(1.0f, &Label);
		Ui()->DoLabel(&Label, aBuf, Label.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
	}

	return Result;
}

bool CKeyBinder::IsActive() const
{
	return m_TakeKey;
}

bool CKeyBinder::AbortPendingKey()
{
	if(m_pKeyReaderId == nullptr)
		return false;
	m_Key = CBindSlot(KEY_ESCAPE, KeyModifier::NONE);
	m_TakeKey = false;
	return true;
}
