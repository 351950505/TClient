/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */

#include "menus.h"

#include <base/color.h>
#include <base/dbg.h>
#include <base/fs.h>
#include <base/log.h>
#include <base/str.h>
#include <base/time.h>
#include <base/vmath.h>

#include <engine/client.h>
#include <engine/client/updater.h>
#include <engine/config.h>
#include <engine/editor.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/gfx/image_manipulation.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/binds.h>
#include <game/client/components/console.h>
#include <game/client/components/key_binder.h>
#include <game/client/components/menu_background.h>
#include <game/client/components/menus_checkbox_help.h>
#include <game/client/components/skins.h>
#include <game/client/components/sounds.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tclient/modern_ui.h>
#include <game/client/gameclient.h>
#include <game/client/render.h>
#include <game/client/ui_listbox.h>
#include <game/localization.h>
#include <game/version.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

using namespace std::chrono_literals;

ColorRGBA CMenus::ms_GuiColor;
ColorRGBA CMenus::ms_ColorTabbarInactiveOutgame;
ColorRGBA CMenus::ms_ColorTabbarActiveOutgame;
ColorRGBA CMenus::ms_ColorTabbarHoverOutgame;
ColorRGBA CMenus::ms_ColorTabbarInactive;
ColorRGBA CMenus::ms_ColorTabbarActive = ColorRGBA(0, 0, 0, 0.5f);
ColorRGBA CMenus::ms_ColorTabbarHover;
ColorRGBA CMenus::ms_ColorTabbarInactiveIngame;
ColorRGBA CMenus::ms_ColorTabbarActiveIngame;
ColorRGBA CMenus::ms_ColorTabbarHoverIngame;

float CMenus::ms_ButtonHeight = 25.0f;
float CMenus::ms_ListheaderHeight = 17.0f;

CMenus::CMenus()
{
	m_Popup = POPUP_NONE;
	m_MenuPage = 0;
	m_GamePage = PAGE_GAME;

	m_NeedRestartGraphics = false;
	m_NeedRestartSound = false;
	m_NeedSendinfo = false;
	m_NeedSendDummyinfo = false;
	m_MenuActive = true;
	m_ShowStart = true;

	str_copy(m_aCurrentDemoFolder, "demos");
	m_DemolistStorageType = IStorage::TYPE_ALL;

	m_DemoPlayerState = DEMOPLAYER_NONE;
	m_Dummy = false;

	for(SUIAnimator &Animator : m_aAnimatorsSettingsTab)
	{
		Animator.m_YOffset = -2.5f;
		Animator.m_HOffset = 5.0f;
		Animator.m_WOffset = 5.0f;
		Animator.m_RepositionLabel = true;
	}

	for(SUIAnimator &Animator : m_aAnimatorsBigPage)
	{
		Animator.m_YOffset = -5.0f;
		Animator.m_HOffset = 5.0f;
	}

	for(SUIAnimator &Animator : m_aAnimatorsSmallPage)
	{
		Animator.m_YOffset = -2.5f;
		Animator.m_HOffset = 2.5f;
	}

	m_PasswordInput.SetBuffer(g_Config.m_Password, sizeof(g_Config.m_Password));
	m_PasswordInput.SetHidden(true);
	m_BrowserCustomCategoryInput.SetBuffer(m_aBrowserCustomCategoryInput, sizeof(m_aBrowserCustomCategoryInput));
	m_BrowserFilterNameInput.SetBuffer(m_BrowserFilterDraft.m_aName, sizeof(m_BrowserFilterDraft.m_aName));
	m_BrowserFilterIncludeInput.SetBuffer(m_BrowserFilterDraft.m_aInclude, sizeof(m_BrowserFilterDraft.m_aInclude));
	m_BrowserFilterExcludeInput.SetBuffer(m_BrowserFilterDraft.m_aExclude, sizeof(m_BrowserFilterDraft.m_aExclude));
	m_BrowserFilterGametypeInput.SetBuffer(m_BrowserFilterDraft.m_aGametype, sizeof(m_BrowserFilterDraft.m_aGametype));
	m_BrowserFilterMaxPingInput.SetBuffer(m_aBrowserFilterMaxPingInput, sizeof(m_aBrowserFilterMaxPingInput));
	m_BrowserFilterMinPlayersInput.SetBuffer(m_aBrowserFilterMinPlayersInput, sizeof(m_aBrowserFilterMinPlayersInput));
	m_SettingsSearchInput.SetBuffer(m_aSettingsSearchInput, sizeof(m_aSettingsSearchInput));
	std::fill(std::begin(m_aSettingsSearchBestSubTabs), std::end(m_aSettingsSearchBestSubTabs), -1);
}

int CMenus::DoButton_Toggle(const void *pId, int Checked, const CUIRect *pRect, bool Active, const unsigned Flags)
{
	Graphics()->TextureSet(g_pData->m_aImages[IMAGE_GUIBUTTONS].m_Id);
	Graphics()->QuadsBegin();
	if(!Active)
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.5f);
	Graphics()->SelectSprite(Checked ? SPRITE_GUIBUTTON_ON : SPRITE_GUIBUTTON_OFF);
	IGraphics::CQuadItem QuadItem(pRect->x, pRect->y, pRect->w, pRect->h);
	Graphics()->QuadsDrawTL(&QuadItem, 1);
	if(Ui()->HotItem() == pId && Active)
	{
		Graphics()->SelectSprite(SPRITE_GUIBUTTON_HOVER);
		QuadItem = IGraphics::CQuadItem(pRect->x, pRect->y, pRect->w, pRect->h);
		Graphics()->QuadsDrawTL(&QuadItem, 1);
	}
	Graphics()->QuadsEnd();

	return Active ? Ui()->DoButtonLogic(pId, Checked, pRect, Flags) : 0;
}

int CMenus::DoButton_Menu(CButtonContainer *pButtonContainer, const char *pText, int Checked, const CUIRect *pRect, const unsigned Flags, const char *pImageName, int Corners, float Rounding, float FontFactor, ColorRGBA Color)
{
	CUIRect Text = *pRect;

	if(Checked != 0)
		Color = ColorRGBA(0.6f, 0.6f, 0.6f, 0.5f);
	else // TClient, why was this not here? ig they never use "checked" anywhere important
		Color.a *= Ui()->ButtonColorMul(pButtonContainer);

			const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
			const bool DisabledVisual = Checked < 0;
			if(LiquidGlass)
			{
				if(Ui()->IsRectClipped(*pRect, 6.0f))
				{
					Ui()->ObserveLabel(*pRect, pText);
					return Ui()->DoButtonLogic(pButtonContainer, Checked, pRect, Flags);
				}
				const bool Hot = !DisabledVisual && (Ui()->HotItem() == pButtonContainer || Ui()->CheckActiveItem(pButtonContainer));
				const CUIRect DrawRect = DisabledVisual ? *pRect : TClientLiquidGlass::ScaleRectCenter(*pRect, TClientLiquidGlass::SamplePressScale(pButtonContainer, Ui()->CheckActiveItem(pButtonContainer), Hot));
				Text = DrawRect;
				const float R = Corners == IGraphics::CORNER_ALL ? std::min(TClientLiquidGlass::Px(9.0f), DrawRect.h * 0.5f) : TClientLiquidGlass::Px(6.0f);
				if(DisabledVisual)
				{
					TClientLiquidGlass::DrawOutlinedPill(Graphics(), DrawRect,
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.045f),
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f),
						Corners, R, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				}
				else
				{
					TClientLiquidGlass::DrawPillButton(Graphics(), DrawRect, Hot, Checked > 0, g_Config.m_TcUiLiquidGlass, Corners, R);
				}
			}
			else
			{
				pRect->Draw(Color, Corners, Rounding);
			}

	if(pImageName)
	{
		CUIRect Image;
		pRect->VSplitRight(pRect->h * 4.0f, &Text, &Image); // always correct ratio for image

		// render image
		const CMenuImage *pImage = FindMenuImage(pImageName);
		if(pImage)
		{
			Graphics()->TextureSet(Ui()->HotItem() == pButtonContainer ? pImage->m_OrgTexture : pImage->m_GreyTexture);
			Graphics()->WrapClamp();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
			IGraphics::CQuadItem QuadItem(Image.x, Image.y, Image.w, Image.h);
			Graphics()->QuadsDrawTL(&QuadItem, 1);
			Graphics()->QuadsEnd();
			Graphics()->WrapNormal();
		}
	}

	Text.HMargin(pRect->h >= 20.0f ? 2.0f : 1.0f, &Text);
	Text.HMargin((Text.h * FontFactor) / 2.0f, &Text);
	const float LabelSize = LiquidGlass ? std::min(Text.h * CUi::ms_FontmodHeight, TClientLiquidGlass::Px(12.5f)) : Text.h * CUi::ms_FontmodHeight;
	if(LiquidGlass)
		TextRender()->TextColor(DisabledVisual ? ColorRGBA(0.886f, 0.910f, 0.949f, 0.44f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
	SLabelProperties LabelProps;
	LabelProps.m_MaxWidth = std::max(0.0f, Text.w - (LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 4.0f));
	LabelProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Text, pText, LabelSize, TEXTALIGN_MC, LabelProps);
	if(LiquidGlass)
		TextRender()->TextColor(TextRender()->DefaultTextColor());

	return Ui()->DoButtonLogic(pButtonContainer, Checked, pRect, Flags);
}

int CMenus::DoButton_MenuTab(CButtonContainer *pButtonContainer, const char *pText, int Checked, const CUIRect *pRect, int Corners, SUIAnimator *pAnimator, const ColorRGBA *pDefaultColor, const ColorRGBA *pActiveColor, const ColorRGBA *pHoverColor, float EdgeRounding, const CCommunityIcon *pCommunityIcon)
{
	const bool MouseInside = Ui()->HotItem() == pButtonContainer;
	CUIRect Rect = *pRect;

	if(pAnimator != nullptr)
	{
		auto Time = time_get_nanoseconds();

		if(pAnimator->m_Time + 100ms < Time)
		{
			pAnimator->m_Value = pAnimator->m_Active ? 1 : 0;
			pAnimator->m_Time = Time;
		}

		pAnimator->m_Active = Checked || MouseInside;

		if(pAnimator->m_Active)
			pAnimator->m_Value = std::clamp<float>(pAnimator->m_Value + (Time - pAnimator->m_Time).count() / (double)std::chrono::nanoseconds(100ms).count(), 0, 1);
		else
			pAnimator->m_Value = std::clamp<float>(pAnimator->m_Value - (Time - pAnimator->m_Time).count() / (double)std::chrono::nanoseconds(100ms).count(), 0, 1);

		Rect.w += pAnimator->m_Value * pAnimator->m_WOffset;
		Rect.h += pAnimator->m_Value * pAnimator->m_HOffset;
		Rect.x += pAnimator->m_Value * pAnimator->m_XOffset;
		Rect.y += pAnimator->m_Value * pAnimator->m_YOffset;

		pAnimator->m_Time = Time;
	}

	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(LiquidGlass)
	{
		// 页签只是面板上的一层薄片：平面填充即可。
		// 选中/悬停各叠一整块带描边高光的玻璃面，会把侧栏和胶囊条糊成一片灰。
		if(Checked)
			Rect.Draw(TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.22f), Corners, EdgeRounding);
		else if(MouseInside)
			Rect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), Corners, EdgeRounding);
	}
	else if(Checked)
	{
		ColorRGBA ColorMenuTab = ms_ColorTabbarActive;
		if(pActiveColor)
			ColorMenuTab = *pActiveColor;
		else
			ColorMenuTab = TClientModernUi::Accent(Rect.x, Rect.y).WithAlpha(0.35f);

		Rect.Draw(ColorMenuTab, Corners, EdgeRounding);
	}
	else
	{
		if(MouseInside)
		{
			ColorRGBA HoverColorMenuTab = ms_ColorTabbarHover;
			if(pHoverColor)
				HoverColorMenuTab = *pHoverColor;

			Rect.Draw(HoverColorMenuTab, Corners, EdgeRounding);
		}
		else
		{
			ColorRGBA ColorMenuTab = ms_ColorTabbarInactive;
			if(pDefaultColor)
				ColorMenuTab = *pDefaultColor;

			Rect.Draw(ColorMenuTab, Corners, EdgeRounding);
		}
	}

	if(pAnimator != nullptr)
	{
		if(pAnimator->m_RepositionLabel)
		{
			Rect.x += Rect.w - pRect->w + Rect.x - pRect->x;
			Rect.y += Rect.h - pRect->h + Rect.y - pRect->y;
		}

		if(!pAnimator->m_ScaleLabel)
		{
			Rect.w = pRect->w;
			Rect.h = pRect->h;
		}
	}

	if(pCommunityIcon)
	{
		CUIRect CommunityIcon;
		Rect.Margin(2.0f, &CommunityIcon);
		m_CommunityIcons.Render(pCommunityIcon, CommunityIcon, true);
	}
	else
	{
		CUIRect Label;
		Rect.HMargin(2.0f, &Label);
		Ui()->DoLabel(&Label, pText, Label.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
	}

	return Ui()->DoButtonLogic(pButtonContainer, Checked, pRect, BUTTONFLAG_LEFT);
}

int CMenus::DoButton_GridHeader(const void *pId, const char *pText, int Checked, const CUIRect *pRect, int Align)
{
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		if(Ui()->HotItem() == pId)
			pRect->Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, TClientLiquidGlass::Px(6.0f));
		CUIRect Temp;
		pRect->VMargin(TClientLiquidGlass::Px(5.0f), &Temp);
		TextRender()->TextColor(Checked ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass) : ColorRGBA(0.886f, 0.910f, 0.949f, 0.68f));
		Ui()->DoLabel(&Temp, pText, std::min(pRect->h * 0.56f, TClientLiquidGlass::Px(11.5f)), Align);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return Ui()->DoButtonLogic(pId, Checked, pRect, BUTTONFLAG_LEFT);
	}

	if(Checked == 2)
		pRect->Draw(ColorRGBA(1, 0.98f, 0.5f, 0.55f), IGraphics::CORNER_T, 5.0f);
	else if(Checked)
		pRect->Draw(ColorRGBA(1, 1, 1, 0.5f), IGraphics::CORNER_T, 5.0f);

	CUIRect Temp;
	pRect->VMargin(5.0f, &Temp);
	Ui()->DoLabel(&Temp, pText, pRect->h * CUi::ms_FontmodHeight, Align);
	return Ui()->DoButtonLogic(pId, Checked, pRect, BUTTONFLAG_LEFT);
}

int CMenus::DoButton_Favorite(const void *pButtonId, const void *pParentId, bool Checked, const CUIRect *pRect)
{
	if(Checked || (pParentId != nullptr && Ui()->HotItem() == pParentId) || Ui()->HotItem() == pButtonId)
	{
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
		const float Alpha = Ui()->HotItem() == pButtonId ? 0.2f : 0.0f;
		TextRender()->TextColor(Checked ? ColorRGBA(1.0f, 0.85f, 0.3f, 0.8f + Alpha) : ColorRGBA(0.5f, 0.5f, 0.5f, 0.8f + Alpha));
		SLabelProperties Props;
		Props.m_MaxWidth = pRect->w;
		Ui()->DoLabel(pRect, FontIcon::STAR, 12.0f, TEXTALIGN_MC, Props);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->SetRenderFlags(0);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
	}
	return Ui()->DoButtonLogic(pButtonId, 0, pRect, BUTTONFLAG_LEFT);
}

int CMenus::DoButton_CheckBox_Common(const void *pId, const char *pText, const char *pBoxText, const CUIRect *pRect, const unsigned Flags)
{
		if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
		{
			if(Ui()->IsRectClipped(*pRect, 6.0f))
			{
				Ui()->ObserveLabel(*pRect, pText);
				return Ui()->DoButtonLogic(pId, 0, pRect, Flags);
			}
			const bool Checkable = *pBoxText == 'X';
			const bool Indeterminate = *pBoxText == 'O';
			const bool IsNumericControl = (*pBoxText >= '0' && *pBoxText <= '9') || *pBoxText == '-';
			const bool IsSettingsRow = ((!m_ShowStart && m_MenuPage == PAGE_SETTINGS) || (Client()->State() == IClient::STATE_ONLINE && m_GamePage == PAGE_SETTINGS)) && pRect->w > TClientLiquidGlass::Px(130.0f);
			CUIRect WorkRect = *pRect;
			if(IsSettingsRow && !m_InIosGroupCard && (Ui()->HotItem() == pId || Ui()->CheckActiveItem(pId)))
			{
				CUIRect RowBg = *pRect;
				RowBg.VMargin(-TClientLiquidGlass::Px(6.0f), &RowBg);
				if(RowBg.h < TClientLiquidGlass::Px(24.0f))
					RowBg.HMargin(-(TClientLiquidGlass::Px(24.0f) - RowBg.h) * 0.5f, &RowBg);
				RowBg.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.075f), IGraphics::CORNER_ALL, TClientLiquidGlass::Px(8.0f));
			}
			CUIRect Label = WorkRect;
			const float ControlHeight = std::min(std::max(TClientLiquidGlass::Px(16.0f), WorkRect.h - TClientLiquidGlass::Px(3.0f)), TClientLiquidGlass::Px(20.0f));
			const float ControlWidth = IsNumericControl ? std::max(ControlHeight, TClientLiquidGlass::Px(32.0f)) : ControlHeight * 1.78f;
			CUIRect Control;
			Label.VSplitRight(ControlWidth, &Label, &Control);
			Label.VSplitRight(std::min(TClientLiquidGlass::Px(8.0f), Label.w), &Label, nullptr);

			if(IsNumericControl)
			{
				CUIRect Chip = Control;
				Chip.HMargin((Chip.h - ControlHeight) / 2.0f, &Chip);
				Chip.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_ALL, ControlHeight / 2.0f);
				Ui()->DoLabel(&Chip, pBoxText, std::min(Chip.h * 0.58f, TClientLiquidGlass::Px(12.0f)), TEXTALIGN_MC);
			}
			else
			{
				Control.HMargin((Control.h - ControlHeight) / 2.0f, &Control);
				const float KnobPad = ControlHeight * 0.105f;
				const float KnobSize = std::max(TClientLiquidGlass::Px(10.0f), ControlHeight - 2.0f * KnobPad);
				const bool Pressed = Ui()->CheckActiveItem(pId);

				static std::unordered_map<const void *, TClientLiquidGlass::SScalarSpring> s_ToggleSprings;
				static std::unordered_map<const void *, TClientLiquidGlass::SScalarSpring> s_StretchSprings;
				const float TargetPos = Checkable ? 1.0f : (Indeterminate ? 0.5f : 0.0f);
				const float AnimPos = s_ToggleSprings[pId].Sample(TargetPos, 300.0f, TClientLiquidGlass::ECurve::SPRING);
				const float StretchRatio = s_StretchSprings[pId].Sample(Pressed ? 1.28f : 1.0f, 180.0f, TClientLiquidGlass::ECurve::EASE);

				const ColorRGBA OffColor(0.47f, 0.49f, 0.55f, 0.38f * Ui()->ButtonColorMul(pId));
				const ColorRGBA OnColor(0.2039f, 0.7804f, 0.3490f, Ui()->ButtonColorMul(pId));
				const ColorRGBA TrackFill = Indeterminate ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.75f) : ColorRGBA(OffColor.r + (OnColor.r - OffColor.r) * AnimPos, OffColor.g + (OnColor.g - OffColor.g) * AnimPos, OffColor.b + (OnColor.b - OffColor.b) * AnimPos, OffColor.a + (OnColor.a - OffColor.a) * AnimPos);
				TClientLiquidGlass::DrawRoundedGradient(Graphics(), Control, TrackFill, TrackFill, TrackFill, TrackFill, IGraphics::CORNER_ALL, Control.h * 0.5f);

				CUIRect Knob;
				Knob.h = KnobSize;
				Knob.w = std::min(Control.w - 2.0f * KnobPad, KnobSize * StretchRatio);
				Knob.y = Control.y + (Control.h - Knob.h) / 2.0f;
				const float Travel = std::max(0.0f, Control.w - 2.0f * KnobPad - Knob.w);
				Knob.x = Control.x + KnobPad + Travel * std::clamp(AnimPos, 0.0f, 1.0f);
					CUIRect KnobShadow = Knob;
					KnobShadow.y += TClientLiquidGlass::Px(1.0f);
					const ColorRGBA ShadowCol(0.0f, 0.0f, 0.0f, Pressed ? 0.14f : 0.22f);
					TClientLiquidGlass::DrawRoundedGradient(Graphics(), KnobShadow, ShadowCol, ShadowCol, ShadowCol, ShadowCol, IGraphics::CORNER_ALL, KnobShadow.h * 0.5f);
					TClientLiquidGlass::DrawTransientGlassKnob(Graphics(), Knob, Pressed, TClientLiquidGlass::Px(1.25f));
				}

			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			SLabelProperties LabelProps;
			LabelProps.m_MaxWidth = Label.w;
			LabelProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&Label, pText, std::min(TClientLiquidGlass::Px(12.5f), std::max(TClientLiquidGlass::Px(10.5f), pRect->h * 0.60f)), TEXTALIGN_ML, LabelProps);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			return Ui()->DoButtonLogic(pId, 0, pRect, Flags);
		}

	CUIRect Box, Label;
	pRect->VSplitLeft(pRect->h, &Box, &Label);
	Label.VSplitLeft(5.0f, nullptr, &Label);

	Box.Margin(2.0f, &Box);
	Box.Draw(ColorRGBA(1, 1, 1, 0.25f * Ui()->ButtonColorMul(pId)), IGraphics::CORNER_ALL, 3.0f);

	const bool Checkable = *pBoxText == 'X';
	if(Checkable)
	{
		TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT);
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->TextColor(TClientModernUi::Accent(Box.x, Box.y));
		Ui()->DoLabel(&Box, FontIcon::XMARK, Box.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
	}
	else
	{
		Ui()->DoLabel(&Box, pBoxText, Box.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
	}

	TextRender()->SetRenderFlags(0);
	Ui()->DoLabel(&Label, pText, Box.h * CUi::ms_FontmodHeight, TEXTALIGN_ML);

	return Ui()->DoButtonLogic(pId, 0, pRect, Flags);
}

bool CMenus::DoLine_RadioMenu(CUIRect &View, const char *pLabel, std::vector<CButtonContainer> &vButtonContainers, const std::vector<const char *> &vLabels, const std::vector<int> &vValues, int &Value)
{
	dbg_assert(vButtonContainers.size() == vValues.size(), "vButtonContainers and vValues must have the same size");
	dbg_assert(vButtonContainers.size() == vLabels.size(), "vButtonContainers and vLabels must have the same size");
	const int N = vButtonContainers.size();
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float Spacing = LiquidGlass ? TClientLiquidGlass::Px(3.0f) : 2.0f;
	const float ButtonHeight = LiquidGlass ? TClientLiquidGlass::Px(26.0f) : 20.0f;
	CUIRect Label, Buttons;
	View.HSplitTop(Spacing, nullptr, &View);
	View.HSplitTop(ButtonHeight, &Buttons, &View);
	Buttons.VSplitMid(&Label, &Buttons, LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f);
	Buttons.HMargin(LiquidGlass ? TClientLiquidGlass::Px(2.0f) : 2.0f, &Buttons);
	if(LiquidGlass)
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
	SLabelProperties RadioProps;
	RadioProps.m_MaxWidth = Label.w;
	RadioProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Label, pLabel, LiquidGlass ? TClientLiquidGlass::Px(12.5f) : 13.0f, TEXTALIGN_ML, RadioProps);
	if(LiquidGlass)
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	const float W = Buttons.w / N;
	bool Pressed = false;
	for(int i = 0; i < N; ++i)
	{
		CUIRect Button;
		Buttons.VSplitLeft(W, &Button, &Buttons);
		int Corner = IGraphics::CORNER_NONE;
		if(i == 0)
			Corner = IGraphics::CORNER_L;
		if(i == N - 1)
			Corner = IGraphics::CORNER_R;
		if(DoButton_Menu(&vButtonContainers[i], vLabels[i], vValues[i] == Value, &Button, BUTTONFLAG_LEFT, nullptr, Corner))
		{
			Pressed = true;
			Value = vValues[i];
		}
	}
	return Pressed;
}

ColorHSLA CMenus::DoLine_ColorPicker(CButtonContainer *pResetId, const float LineSize, const float LabelSize, const float BottomMargin, CUIRect *pMainRect, const char *pText, unsigned int *pColorValue, const ColorRGBA DefaultColor, bool CheckBoxSpacing, int *pCheckBoxValue, bool Alpha)
{
	CUIRect Section, ColorPickerButton, ResetButton, Label;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float ActualLine = LiquidGlass ? std::max(LineSize, TClientLiquidGlass::Px(26.0f)) : LineSize;

	pMainRect->HSplitTop(ActualLine, &Section, pMainRect);
	pMainRect->HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(3.0f) : BottomMargin, nullptr, pMainRect);

	if(LiquidGlass && ((!m_ShowStart && m_MenuPage == PAGE_SETTINGS) || (Client()->State() == IClient::STATE_ONLINE && m_GamePage == PAGE_SETTINGS)) && Section.w > TClientLiquidGlass::Px(130.0f) && !m_InIosGroupCard && (Ui()->HotItem() == pColorValue || Ui()->CheckActiveItem(pColorValue)))
	{
		CUIRect RowBg = Section;
		RowBg.VMargin(-TClientLiquidGlass::Px(6.0f), &RowBg);
		RowBg.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.075f), IGraphics::CORNER_ALL, TClientLiquidGlass::Px(8.0f));
	}

	Section.VSplitRight(LiquidGlass ? TClientLiquidGlass::Px(54.0f) : 60.0f, &Section, &ResetButton);
	Section.VSplitRight(LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 8.0f, &Section, nullptr);
	Section.VSplitRight(LiquidGlass ? TClientLiquidGlass::Px(24.0f) : Section.h, &Section, &ColorPickerButton);
	Section.VSplitRight(LiquidGlass ? TClientLiquidGlass::Px(6.0f) : 8.0f, &Label, nullptr);

	if(pCheckBoxValue != nullptr)
	{
		Label.Margin(2.0f, &Label);
		if(DoButton_CheckBox(pCheckBoxValue, pText, *pCheckBoxValue, &Label))
			*pCheckBoxValue ^= 1;
	}
	else if(CheckBoxSpacing)
	{
		Label.VSplitLeft(LiquidGlass ? 0.0f : (Label.h + 5.0f), nullptr, &Label);
	}
	if(pCheckBoxValue == nullptr)
	{
		if(LiquidGlass)
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		SLabelProperties Props;
		Props.m_MaxWidth = Label.w;
		Props.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&Label, pText, LiquidGlass ? TClientLiquidGlass::Px(12.5f) : LabelSize, TEXTALIGN_ML, Props);
		if(LiquidGlass)
			TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	ColorPickerButton.HMargin((ColorPickerButton.h - (LiquidGlass ? TClientLiquidGlass::Px(22.0f) : ColorPickerButton.h)) * 0.5f, &ColorPickerButton);
	const ColorHSLA PickedColor = DoButton_ColorPicker(&ColorPickerButton, pColorValue, Alpha);

	ResetButton.HMargin(LiquidGlass ? TClientLiquidGlass::Px(1.5f) : 2.0f, &ResetButton);
	if(DoButton_Menu(pResetId, Localize("Reset"), 0, &ResetButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.1f, ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f)))
	{
		*pColorValue = color_cast<ColorHSLA>(DefaultColor).Pack(Alpha);
	}

	return PickedColor;
}

ColorHSLA CMenus::DoButton_ColorPicker(const CUIRect *pRect, unsigned int *pHslaColor, bool Alpha)
{
	ColorHSLA HslaColor = ColorHSLA(*pHslaColor, Alpha);

	ColorRGBA Outline = ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f);
	Outline.a *= Ui()->ButtonColorMul(pHslaColor);

	CUIRect Rect;
	pRect->Margin(3.0f, &Rect);

	pRect->Draw(Outline, IGraphics::CORNER_ALL, 4.0f);
	Rect.Draw(color_cast<ColorRGBA>(HslaColor), IGraphics::CORNER_ALL, 4.0f);

	if(Ui()->DoButtonLogic(pHslaColor, 0, pRect, BUTTONFLAG_LEFT))
	{
		m_ColorPickerPopupContext.m_pHslaColor = pHslaColor;
		m_ColorPickerPopupContext.m_HslaColor = HslaColor;
		m_ColorPickerPopupContext.m_HsvaColor = color_cast<ColorHSVA>(HslaColor);
		m_ColorPickerPopupContext.m_RgbaColor = color_cast<ColorRGBA>(m_ColorPickerPopupContext.m_HsvaColor);
		m_ColorPickerPopupContext.m_Alpha = Alpha;
		Ui()->ShowPopupColorPicker(Ui()->MouseX(), Ui()->MouseY(), &m_ColorPickerPopupContext);
	}
	else if(Ui()->IsPopupOpen(&m_ColorPickerPopupContext) && m_ColorPickerPopupContext.m_pHslaColor == pHslaColor)
	{
		HslaColor = color_cast<ColorHSLA>(m_ColorPickerPopupContext.m_HsvaColor);
	}

	return HslaColor;
}

int CMenus::DoButton_CheckBoxAutoVMarginAndSet(const void *pId, const char *pText, int *pValue, CUIRect *pRect, float VMargin)
{
	CUIRect CheckBoxRect;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float RowH = LiquidGlass ? std::max(VMargin, TClientLiquidGlass::Px(m_InIosGroupCard ? 28.0f : 25.0f)) : VMargin;
	pRect->HSplitTop(RowH, &CheckBoxRect, pRect);
	if(LiquidGlass)
	{
		pRect->HSplitTop(TClientLiquidGlass::Px(m_InIosGroupCard ? 4.0f : 3.0f), nullptr, pRect);
	}

	int Logic = DoButton_CheckBox_Common(pId, pText, *pValue ? "X" : "", &CheckBoxRect, BUTTONFLAG_LEFT);

	if(Logic)
		*pValue ^= 1;

	DoToolTipCheckBoxHelp(pId, &CheckBoxRect, pValue);

	return Logic;
}

void CMenus::DrawIosSettingsRowFrame(const void *pId, const CUIRect &Rect, const ColorRGBA *pBadgeColor, const char *pBadgeIcon, bool DrawSeparator) const
{
	TClientLiquidGlass::SetLastRowFrameId(pId);
	const bool Hot = pId != nullptr && (Ui()->HotItem() == pId || Ui()->CheckActiveItem(pId));
	if(Hot)
		Rect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.085f), IGraphics::CORNER_ALL, TClientLiquidGlass::Px(10.0f));
	if(DrawSeparator && Rect.w > TClientLiquidGlass::Px(28.0f))
	{
		TClientLiquidGlass::DrawIosRowSeparator(Graphics(), Rect);
	}
	if(pBadgeColor && pBadgeIcon)
	{
		CUIRect Badge;
		const float Side = std::min(Rect.h - TClientLiquidGlass::Px(4.0f), TClientLiquidGlass::Px(22.0f));
		Badge.w = Side;
		Badge.h = Side;
		Badge.x = Rect.x + TClientLiquidGlass::Px(8.0f);
		Badge.y = Rect.y + (Rect.h - Side) * 0.5f;
		TClientLiquidGlass::DrawIosRowBadge(Badge, *pBadgeColor);
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		Ui()->DoLabel(&Badge, pBadgeIcon, Side * 0.54f, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->SetRenderFlags(0);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
	}
}

void CMenus::DoToolTipCheckBoxHelp(const void *pId, const CUIRect *pRect, const int *pValue)
{
	// 只在 TClient 和 ME 设置页显示悬停说明，其余页面复选框保持原样
	if(g_Config.m_UiSettingsPage != SETTINGS_TCLIENT && g_Config.m_UiSettingsPage != SETTINGS_ME)
		return;
	const char *pHelp = FindCheckBoxHelpText(pValue);
	if(pHelp)
		GameClient()->m_Tooltips.DoToolTip(pId, pRect, TCLocalize(pHelp));
}

int CMenus::DoButton_CheckBox(const void *pId, const char *pText, int Checked, const CUIRect *pRect)
{
	return DoButton_CheckBox_Common(pId, pText, Checked ? "X" : "", pRect, BUTTONFLAG_LEFT);
}

int CMenus::DoButton_CheckBox_Number(const void *pId, const char *pText, int Checked, const CUIRect *pRect)
{
	char aBuf[16];
	str_format(aBuf, sizeof(aBuf), "%d", Checked);
	return DoButton_CheckBox_Common(pId, pText, aBuf, pRect, BUTTONFLAG_LEFT | BUTTONFLAG_RIGHT);
}

void CMenus::RenderMenubar(CUIRect Box, IClient::EClientState ClientState)
{
	CUIRect Button;

	int NewPage = -1;
	int ActivePage = -1;
	if(ClientState == IClient::STATE_OFFLINE)
	{
		ActivePage = m_MenuPage;
	}
	else if(ClientState == IClient::STATE_ONLINE)
	{
		ActivePage = m_GamePage;
	}
	else
	{
		dbg_assert_failed("Client state %d is invalid for RenderMenubar", ClientState);
	}

	// First render buttons aligned from right side so remaining
	// width is known when rendering buttons from left side.
	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);

	Box.VSplitRight(33.0f, &Box, &Button);
	static CButtonContainer s_QuitButton;
	ColorRGBA QuitColor(1, 0, 0, 0.5f);
	if(DoButton_MenuTab(&s_QuitButton, FontIcon::POWER_OFF, 0, &Button, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_QUIT], nullptr, nullptr, &QuitColor, 10.0f))
	{
		if(GameClient()->Editor()->HasUnsavedData() || (GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmQuitTime && g_Config.m_ClConfirmQuitTime >= 0) || m_MenusIngameTouchControls.UnsavedChanges() || GameClient()->m_TouchControls.HasEditingChanges())
		{
			m_Popup = POPUP_QUIT;
		}
		else
		{
			Client()->Quit();
		}
	}
	GameClient()->m_Tooltips.DoToolTip(&s_QuitButton, &Button, Localize("Quit"));

	Box.VSplitRight(10.0f, &Box, nullptr);
	Box.VSplitRight(33.0f, &Box, &Button);
	static CButtonContainer s_SettingsButton;
	if(DoButton_MenuTab(&s_SettingsButton, FontIcon::GEAR, ActivePage == PAGE_SETTINGS, &Button, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_SETTINGS]))
	{
		NewPage = PAGE_SETTINGS;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_SettingsButton, &Button, Localize("Settings"));

	Box.VSplitRight(10.0f, &Box, nullptr);
	Box.VSplitRight(33.0f, &Box, &Button);
	static CButtonContainer s_EditorButton;
	if(DoButton_MenuTab(&s_EditorButton, FontIcon::PEN_TO_SQUARE, 0, &Button, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_EDITOR]))
	{
		g_Config.m_ClEditor = 1;
	}
	GameClient()->m_Tooltips.DoToolTip(&s_EditorButton, &Button, Localize("Editor"));

	if(ClientState == IClient::STATE_OFFLINE)
	{
		Box.VSplitRight(10.0f, &Box, nullptr);
		Box.VSplitRight(33.0f, &Box, &Button);
		static CButtonContainer s_DemoButton;
		if(DoButton_MenuTab(&s_DemoButton, FontIcon::CLAPPERBOARD, ActivePage == PAGE_DEMOS, &Button, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_DEMOBUTTON]))
		{
			NewPage = PAGE_DEMOS;
		}
		GameClient()->m_Tooltips.DoToolTip(&s_DemoButton, &Button, Localize("Demos"));
		Box.VSplitRight(10.0f, &Box, nullptr);

		Box.VSplitLeft(33.0f, &Button, &Box);

		bool GotNewsOrUpdate = false;

#if defined(CONF_AUTOUPDATE)
		int State = Updater()->GetCurrentState();
		bool NeedUpdate = str_comp(Client()->LatestVersion(), "0");
		if(State == IUpdater::CLEAN && NeedUpdate)
		{
			GotNewsOrUpdate = true;
		}
#endif

		GotNewsOrUpdate |= (bool)g_Config.m_UiUnreadNews;

		ColorRGBA HomeButtonColorAlert(0, 1, 0, 0.25f);
		ColorRGBA HomeButtonColorAlertHover(0, 1, 0, 0.5f);
		ColorRGBA *pHomeButtonColor = nullptr;
		ColorRGBA *pHomeButtonColorHover = nullptr;

		const char *pHomeScreenButtonLabel = FontIcon::HOUSE;
		if(GotNewsOrUpdate)
		{
			pHomeScreenButtonLabel = FontIcon::NEWSPAPER;
			pHomeButtonColor = &HomeButtonColorAlert;
			pHomeButtonColorHover = &HomeButtonColorAlertHover;
		}

		static CButtonContainer s_StartButton;
		if(DoButton_MenuTab(&s_StartButton, pHomeScreenButtonLabel, false, &Button, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_HOME], pHomeButtonColor, pHomeButtonColor, pHomeButtonColorHover, 10.0f))
		{
			m_ShowStart = true;
		}
		GameClient()->m_Tooltips.DoToolTip(&s_StartButton, &Button, Localize("Main menu"));

		const float BrowserButtonWidth = 75.0f;
		Box.VSplitLeft(10.0f, nullptr, &Box);
		Box.VSplitLeft(BrowserButtonWidth, &Button, &Box);
		static CButtonContainer s_InternetButton;
		if(DoButton_MenuTab(&s_InternetButton, FontIcon::EARTH_AMERICAS, ActivePage == PAGE_INTERNET, &Button, IGraphics::CORNER_T, &m_aAnimatorsBigPage[BIG_TAB_INTERNET]))
		{
			NewPage = PAGE_INTERNET;
		}
		GameClient()->m_Tooltips.DoToolTip(&s_InternetButton, &Button, Localize("Internet"));

		Box.VSplitLeft(BrowserButtonWidth, &Button, &Box);
		static CButtonContainer s_LanButton;
		if(DoButton_MenuTab(&s_LanButton, FontIcon::NETWORK_WIRED, ActivePage == PAGE_LAN, &Button, IGraphics::CORNER_T, &m_aAnimatorsBigPage[BIG_TAB_LAN]))
		{
			NewPage = PAGE_LAN;
		}
		GameClient()->m_Tooltips.DoToolTip(&s_LanButton, &Button, Localize("LAN"));

		Box.VSplitLeft(BrowserButtonWidth, &Button, &Box);
		static CButtonContainer s_FavoritesButton;
		if(DoButton_MenuTab(&s_FavoritesButton, FontIcon::STAR, ActivePage == PAGE_FAVORITES, &Button, IGraphics::CORNER_T, &m_aAnimatorsBigPage[BIG_TAB_FAVORITES]))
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
		static_assert(std::size(s_aFavoriteCommunityButtons) == (size_t)BIT_TAB_FAVORITE_COMMUNITY_5 - BIT_TAB_FAVORITE_COMMUNITY_1 + 1);
		static_assert(std::size(s_aFavoriteCommunityButtons) == (size_t)IServerBrowser::TYPE_FAVORITE_COMMUNITY_5 - IServerBrowser::TYPE_FAVORITE_COMMUNITY_1 + 1);
		for(const CCommunity *pCommunity : ServerBrowser()->FavoriteCommunities())
		{
			if(Box.w < BrowserButtonWidth)
				break;
			Box.VSplitLeft(BrowserButtonWidth, &Button, &Box);
			const int Page = PAGE_FAVORITE_COMMUNITY_1 + FavoriteCommunityIndex;
			if(DoButton_MenuTab(&s_aFavoriteCommunityButtons[FavoriteCommunityIndex], FontIcon::ELLIPSIS, ActivePage == Page, &Button, IGraphics::CORNER_T, &m_aAnimatorsBigPage[BIT_TAB_FAVORITE_COMMUNITY_1 + FavoriteCommunityIndex], nullptr, nullptr, nullptr, 10.0f, m_CommunityIcons.Find(pCommunity->Id())))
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
	}
	else
	{
		TextRender()->SetRenderFlags(0);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

		// online menus
		Box.VSplitLeft(90.0f, &Button, &Box);
		static CButtonContainer s_GameButton;
		if(DoButton_MenuTab(&s_GameButton, Localize("Game"), ActivePage == PAGE_GAME, &Button, IGraphics::CORNER_TL))
			NewPage = PAGE_GAME;

		Box.VSplitLeft(90.0f, &Button, &Box);
		static CButtonContainer s_PlayersButton;
		if(DoButton_MenuTab(&s_PlayersButton, Localize("Players"), ActivePage == PAGE_PLAYERS, &Button, IGraphics::CORNER_NONE))
			NewPage = PAGE_PLAYERS;

		Box.VSplitLeft(130.0f, &Button, &Box);
		static CButtonContainer s_ServerInfoButton;
		if(DoButton_MenuTab(&s_ServerInfoButton, Localize("Server info"), ActivePage == PAGE_SERVER_INFO, &Button, IGraphics::CORNER_NONE))
			NewPage = PAGE_SERVER_INFO;

		Box.VSplitLeft(90.0f, &Button, &Box);
		static CButtonContainer s_NetworkButton;
		if(DoButton_MenuTab(&s_NetworkButton, Localize("Browser"), ActivePage == PAGE_NETWORK, &Button, IGraphics::CORNER_NONE))
			NewPage = PAGE_NETWORK;

		if(GameClient()->m_GameInfo.m_Race)
		{
			Box.VSplitLeft(90.0f, &Button, &Box);
			static CButtonContainer s_GhostButton;
			if(DoButton_MenuTab(&s_GhostButton, Localize("Ghost"), ActivePage == PAGE_GHOST, &Button, IGraphics::CORNER_NONE))
				NewPage = PAGE_GHOST;
		}

		Box.VSplitLeft(100.0f, &Button, &Box);
		Box.VSplitLeft(4.0f, nullptr, &Box);
		static CButtonContainer s_CallVoteButton;
		if(DoButton_MenuTab(&s_CallVoteButton, Localize("Call vote"), ActivePage == PAGE_CALLVOTE, &Button, IGraphics::CORNER_TR))
		{
			NewPage = PAGE_CALLVOTE;
			m_ControlPageOpening = true;
		}

		if(Box.w >= 10.0f + 33.0f + 10.0f)
		{
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);

			Box.VSplitRight(10.0f, &Box, nullptr);
			Box.VSplitRight(33.0f, &Box, &Button);
			static CButtonContainer s_DemoButton;
			if(DoButton_MenuTab(&s_DemoButton, FontIcon::CLAPPERBOARD, ActivePage == PAGE_DEMOS, &Button, IGraphics::CORNER_T, &m_aAnimatorsSmallPage[SMALL_TAB_DEMOBUTTON]))
			{
				NewPage = PAGE_DEMOS;
			}
			GameClient()->m_Tooltips.DoToolTip(&s_DemoButton, &Button, Localize("Demos"));
			Box.VSplitRight(10.0f, &Box, nullptr);

			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		}
	}

	if(NewPage != -1)
	{
		if(ClientState == IClient::STATE_OFFLINE)
			SetMenuPage(NewPage);
		else
			m_GamePage = NewPage;
	}
}

	void CMenus::RenderIngameLiquidGlassBar(CUIRect Bar)
	{
		TClientLiquidGlass::DrawIngameSurface(Graphics(), Bar, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(20.0f));
		Bar.Margin(TClientLiquidGlass::Px(6.0f), &Bar);

		struct SIngameTab
		{
			int m_Page;
			const char *m_pLabel;
		};
		SIngameTab aTabs[8];
		int NumTabs = 0;
		aTabs[NumTabs++] = {PAGE_GAME, Localize("Game")};
		aTabs[NumTabs++] = {PAGE_PLAYERS, Localize("Players")};
		aTabs[NumTabs++] = {PAGE_SERVER_INFO, Localize("Server info")};
		aTabs[NumTabs++] = {PAGE_CALLVOTE, Localize("Call vote")};
		aTabs[NumTabs++] = {PAGE_NETWORK, Localize("Browser")};
		if(GameClient()->m_GameInfo.m_Race)
			aTabs[NumTabs++] = {PAGE_GHOST, Localize("Ghost")};
		aTabs[NumTabs++] = {PAGE_DEMOS, Localize("Demos")};
		aTabs[NumTabs++] = {PAGE_SETTINGS, Localize("Settings")};

		// 右侧：返回对局、编辑器、退出游戏
		CUIRect RightGroup, QuitBtn, EditorBtn, ResumeBtn;
		Bar.VSplitRight(TClientLiquidGlass::Px(32.0f), &Bar, &QuitBtn);
		Bar.VSplitRight(TClientLiquidGlass::Px(5.0f), &Bar, nullptr);
		Bar.VSplitRight(TClientLiquidGlass::Px(32.0f), &Bar, &EditorBtn);
		Bar.VSplitRight(TClientLiquidGlass::Px(6.0f), &Bar, nullptr);
		const char *pResumeLabel = Localize("Close");
		const float ResumeW = std::max(TClientLiquidGlass::Px(64.0f), TextRender()->TextWidth(TClientLiquidGlass::Px(12.0f), pResumeLabel) + TClientLiquidGlass::Px(22.0f));
		Bar.VSplitRight(ResumeW, &Bar, &ResumeBtn);
		Bar.VSplitRight(TClientLiquidGlass::Px(8.0f), &Bar, nullptr);

		static CButtonContainer s_ResumeButton, s_IngameEditorButton, s_IngameQuitButton;
		{
			const bool Hot = Ui()->HotItem() == &s_ResumeButton || Ui()->CheckActiveItem(&s_ResumeButton);
			const CUIRect DrawR = TClientLiquidGlass::ScaleRectCenter(ResumeBtn, TClientLiquidGlass::SamplePressScale(&s_ResumeButton, Ui()->CheckActiveItem(&s_ResumeButton), Hot));
				TClientLiquidGlass::DrawAccent(Graphics(), DrawR, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, DrawR.h * 0.5f);
				TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.98f));
				Ui()->DoLabel(&DrawR, pResumeLabel, TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			if(Ui()->DoButtonLogic(&s_ResumeButton, 0, &ResumeBtn, BUTTONFLAG_LEFT))
				SetActive(false);
		}
		{
			const bool Hot = Ui()->HotItem() == &s_IngameEditorButton || Ui()->CheckActiveItem(&s_IngameEditorButton);
			TClientLiquidGlass::DrawPillButton(Graphics(), EditorBtn, Hot, false, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, EditorBtn.h * 0.5f);
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.88f));
			Ui()->DoLabel(&EditorBtn, FontIcon::PEN_TO_SQUARE, TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			if(Ui()->DoButtonLogic(&s_IngameEditorButton, 0, &EditorBtn, BUTTONFLAG_LEFT))
				g_Config.m_ClEditor = 1;
			GameClient()->m_Tooltips.DoToolTip(&s_IngameEditorButton, &EditorBtn, Localize("Editor"));
		}
		{
			const bool Hot = Ui()->HotItem() == &s_IngameQuitButton || Ui()->CheckActiveItem(&s_IngameQuitButton);
			const ColorRGBA QuitFill = Hot ? ColorRGBA(1.0f, 0.27f, 0.23f, 0.42f) : ColorRGBA(1.0f, 0.27f, 0.23f, 0.24f);
			const ColorRGBA QuitBorder = ColorRGBA(1.0f, 0.42f, 0.38f, Hot ? 0.55f : 0.32f);
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), QuitBtn, QuitFill, QuitBorder, IGraphics::CORNER_ALL, QuitBtn.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
			TextRender()->TextColor(ColorRGBA(1.0f, 0.82f, 0.80f, 0.96f));
			Ui()->DoLabel(&QuitBtn, FontIcon::POWER_OFF, TClientLiquidGlass::Px(12.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			TextRender()->SetRenderFlags(0);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			if(Ui()->DoButtonLogic(&s_IngameQuitButton, 0, &QuitBtn, BUTTONFLAG_LEFT))
			{
				if(GameClient()->Editor()->HasUnsavedData() || (GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmQuitTime && g_Config.m_ClConfirmQuitTime >= 0) || m_MenusIngameTouchControls.UnsavedChanges() || GameClient()->m_TouchControls.HasEditingChanges())
					m_Popup = POPUP_QUIT;
				else
					Client()->Quit();
			}
			GameClient()->m_Tooltips.DoToolTip(&s_IngameQuitButton, &QuitBtn, Localize("Quit"));
		}

		// 左侧：分段滑动镜片页签条
		const float FontSz = TClientLiquidGlass::Px(12.0f);
		float TotalTabW = TClientLiquidGlass::Px(6.0f);
		float aTabWidths[8] = {};
		for(int i = 0; i < NumTabs; ++i)
		{
			aTabWidths[i] = TextRender()->TextWidth(FontSz, aTabs[i].m_pLabel) + TClientLiquidGlass::Px(22.0f);
			TotalTabW += aTabWidths[i];
		}
		CUIRect SegPill = Bar;
		if(TotalTabW < SegPill.w)
			SegPill.w = TotalTabW;
		else if(TotalTabW > SegPill.w && TotalTabW > 0.0f)
		{
			const float Scale = (SegPill.w - TClientLiquidGlass::Px(6.0f)) / std::max(1.0f, TotalTabW - TClientLiquidGlass::Px(6.0f));
			for(int i = 0; i < NumTabs; ++i)
				aTabWidths[i] *= Scale;
		}
		TClientLiquidGlass::DrawSegPill(Graphics(), SegPill);
		CUIRect SegInner = SegPill;
		SegInner.Margin(TClientLiquidGlass::Px(3.0f), &SegInner);

		CUIRect aTabRects[8];
		int ActiveIdx = 0;
		for(int i = 0; i < NumTabs; ++i)
		{
			SegInner.VSplitLeft(i == NumTabs - 1 ? SegInner.w : aTabWidths[i], &aTabRects[i], &SegInner);
			if(m_GamePage == aTabs[i].m_Page)
				ActiveIdx = i;
		}
		{
			static TClientLiquidGlass::SLensAnimator s_IngameNavLens;
			bool Stretching = false;
			CUIRect TargetLens = aTabRects[ActiveIdx];
			TargetLens.Margin(TClientLiquidGlass::Px(0.5f), &TargetLens);
			const CUIRect Lens = s_IngameNavLens.Sample(m_GamePage, TargetLens, &Stretching);
			TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
		}
		static CButtonContainer s_aIngameNavButtons[8];
		for(int i = 0; i < NumTabs; ++i)
		{
			const bool Sel = m_GamePage == aTabs[i].m_Page;
			if(Ui()->DoButtonLogic(&s_aIngameNavButtons[i], Sel, &aTabRects[i], BUTTONFLAG_LEFT))
			{
				m_GamePage = aTabs[i].m_Page;
				if(m_GamePage == PAGE_CALLVOTE)
					m_ControlPageOpening = true;
			}
			if(!Sel && Ui()->HotItem() == &s_aIngameNavButtons[i])
				aTabRects[i].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, aTabRects[i].h * 0.5f);
			TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.76f));
			Ui()->DoLabel(&aTabRects[i], aTabs[i].m_pLabel, FontSz, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}

	void CMenus::RenderLiquidGlassChrome(CUIRect Screen)
	{
		// 左上角玩家胶囊：宽度按玩家名与战队文字实际长度自适应，紧凑精致对齐原稿
		const char *pSubLabel = g_Config.m_PlayerClan[0] != '\0' ? g_Config.m_PlayerClan : Localize("Player");
		const float NameW = TextRender()->TextWidth(TClientLiquidGlass::Px(12.0f), g_Config.m_PlayerName);
		const float SubW = TextRender()->TextWidth(TClientLiquidGlass::Px(10.0f), pSubLabel) + TClientLiquidGlass::Px(11.0f);
		CUIRect Player;
		Player.x = Screen.x + TClientLiquidGlass::Px(20.0f);
		Player.y = Screen.y + TClientLiquidGlass::Px(14.0f);
		Player.w = std::clamp(TClientLiquidGlass::Px(56.0f) + std::max(NameW, SubW), TClientLiquidGlass::Px(128.0f), std::min(TClientLiquidGlass::Px(215.0f), Screen.w * 0.34f));
		Player.h = TClientLiquidGlass::Px(39.0f);
		TClientLiquidGlass::DrawSurface(Graphics(), Player, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, Player.h / 2.0f);

			CUIRect AvatarRing, Avatar;
			AvatarRing.w = TClientLiquidGlass::Px(28.0f);
			AvatarRing.h = AvatarRing.w;
			AvatarRing.x = Player.x + TClientLiquidGlass::Px(5.5f);
			AvatarRing.y = Player.y + (Player.h - AvatarRing.h) / 2.0f;

			// 分拆点击区：左侧圆形皮肤头像跳转「设置 -> Tee」，右侧玩家名字区域跳转「设置 -> 玩家」
			static CButtonContainer s_AvatarChip, s_PlayerChip;
			const float SplitX = AvatarRing.x + AvatarRing.w + TClientLiquidGlass::Px(4.0f);
			CUIRect AvatarHit{Player.x, Player.y, SplitX - Player.x, Player.h};
			CUIRect NameHit{SplitX, Player.y, std::max(0.0f, Player.x + Player.w - SplitX), Player.h};
			const bool AvatarHot = Ui()->HotItem() == &s_AvatarChip || Ui()->CheckActiveItem(&s_AvatarChip);
			const bool NameHot = Ui()->HotItem() == &s_PlayerChip || Ui()->CheckActiveItem(&s_PlayerChip);

			if(NameHot)
			{
				CUIRect NameGlow = NameHit;
				NameGlow.Margin(TClientLiquidGlass::Px(3.0f), &NameGlow);
				NameGlow.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f), IGraphics::CORNER_R, NameGlow.h * 0.5f);
			}

			const CUIRect AvatarDraw = TClientLiquidGlass::ScaleRectCenter(AvatarRing, TClientLiquidGlass::SamplePressScale(&s_AvatarChip, Ui()->CheckActiveItem(&s_AvatarChip), AvatarHot));
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), AvatarDraw,
				AvatarHot ? ColorRGBA(0.30f, 0.40f, 0.52f, 0.94f) : ColorRGBA(0.24f, 0.32f, 0.42f, 0.85f),
				AvatarHot ? TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass).WithAlpha(0.95f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.78f),
				IGraphics::CORNER_ALL, AvatarDraw.w * 0.5f, TClientLiquidGlass::Px(1.5f));
			Avatar = AvatarDraw;
			Avatar.Margin(TClientLiquidGlass::Px(2.0f), &Avatar);
			{
				CTeeRenderInfo TeeInfo;
				TeeInfo.Apply(GameClient()->m_Skins.Find(g_Config.m_ClPlayerSkin));
				TeeInfo.ApplyColors(g_Config.m_ClPlayerUseCustomColor, g_Config.m_ClPlayerColorBody, g_Config.m_ClPlayerColorFeet);
				TeeInfo.m_Size = Avatar.w * 1.15f;
				const CAnimState *pIdle = CAnimState::GetIdle();
				vec2 OffsetToMid;
				CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdle, &TeeInfo, OffsetToMid);
				RenderTools()->RenderTee(pIdle, &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), vec2(Avatar.x + Avatar.w * 0.5f, Avatar.y + Avatar.h * 0.5f + OffsetToMid.y));
			}

			CUIRect PlayerText = Player;
			PlayerText.x = AvatarRing.x + AvatarRing.w + TClientLiquidGlass::Px(8.0f);
			PlayerText.w = std::max(0.0f, Player.x + Player.w - PlayerText.x - TClientLiquidGlass::Px(12.0f));
			PlayerText.HMargin(TClientLiquidGlass::Px(6.5f), &PlayerText);
			CUIRect PlayerName, PlayerSub, StatusDot;
			PlayerText.HSplitTop(PlayerText.h * 0.55f, &PlayerName, &PlayerSub);
			TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, NameHot ? 1.0f : 0.96f));
			{
				SLabelProperties NameProps;
				NameProps.m_MaxWidth = PlayerName.w;
				NameProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&PlayerName, g_Config.m_PlayerName, TClientLiquidGlass::Px(12.0f), TEXTALIGN_ML, NameProps);
			}
			PlayerSub.VSplitLeft(TClientLiquidGlass::Px(5.5f), &StatusDot, &PlayerSub);
			PlayerSub.VSplitLeft(TClientLiquidGlass::Px(4.5f), nullptr, &PlayerSub);
			StatusDot.h = StatusDot.w;
			StatusDot.y = PlayerSub.y + (PlayerSub.h - StatusDot.h) * 0.5f;
			StatusDot.Draw(ColorRGBA(0.2039f, 0.7804f, 0.3490f, 1.0f), IGraphics::CORNER_ALL, StatusDot.h * 0.5f);
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.68f));
				{
					SLabelProperties SubProps;
					SubProps.m_MaxWidth = PlayerSub.w;
					SubProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&PlayerSub, pSubLabel, TClientLiquidGlass::Px(10.0f), TEXTALIGN_ML, SubProps);
				}
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());

			if(Ui()->DoButtonLogic(&s_AvatarChip, 0, &AvatarHit, BUTTONFLAG_LEFT))
			{
				m_ShowStart = false;
				SetMenuPage(PAGE_SETTINGS);
				g_Config.m_UiSettingsPage = SETTINGS_TEE;
			}
			GameClient()->m_Tooltips.DoToolTip(&s_AvatarChip, &AvatarHit, Localize("Tee"));

			if(Ui()->DoButtonLogic(&s_PlayerChip, 0, &NameHit, BUTTONFLAG_LEFT))
			{
				m_ShowStart = false;
				SetMenuPage(PAGE_SETTINGS);
				g_Config.m_UiSettingsPage = SETTINGS_PLAYER;
			}
			GameClient()->m_Tooltips.DoToolTip(&s_PlayerChip, &NameHit, Localize("Player"));

				// 右上角胶囊：紧凑包住圆形功能图标按钮（新闻 / 回放 / 编辑器 / 退出），停留在新闻或回放页时高亮当前位置
				const float CircleSide = TClientLiquidGlass::Px(28.0f);
				const float DockGap = TClientLiquidGlass::Px(5.0f);
				const float DockPad = TClientLiquidGlass::Px(5.5f);
				CUIRect Actions, Button;
				Actions.h = TClientLiquidGlass::Px(39.0f);
				Actions.w = DockPad * 2.0f + 4.0f * CircleSide + 3.0f * DockGap;
				Actions.x = Screen.x + Screen.w - Actions.w - TClientLiquidGlass::Px(20.0f);
				Actions.y = Screen.y + TClientLiquidGlass::Px(14.0f);
				TClientLiquidGlass::DrawSurface(Graphics(), Actions, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, Actions.h / 2.0f);
				Actions.HMargin(TClientLiquidGlass::Px(5.5f), &Actions);
				Actions.VMargin(DockPad, &Actions);

			auto DrawCircleIconBtn = [&](CButtonContainer *pId, const char *pIcon, const CUIRect &Rect, bool Danger = false, bool Selected = false, bool UnreadDot = false) -> bool {
				const bool Hot = Ui()->HotItem() == pId || Ui()->CheckActiveItem(pId);
				const CUIRect DrawR = TClientLiquidGlass::ScaleRectCenter(Rect, TClientLiquidGlass::SamplePressScale(pId, Ui()->CheckActiveItem(pId), Hot));
				const ColorRGBA AccentCol = TClientLiquidGlass::Accent(g_Config.m_TcUiLiquidGlass);
				const ColorRGBA Bg = Selected
					? AccentCol.WithAlpha(Hot ? 0.36f : 0.28f)
					: ((Danger && Hot) ? ColorRGBA(1.0f, 0.231f, 0.188f, 0.30f) : ColorRGBA(1.0f, 1.0f, 1.0f, Hot ? 0.18f : 0.09f));
				DrawR.Draw(Bg, IGraphics::CORNER_ALL, DrawR.h * 0.5f);
				if(Selected)
				{
					TClientLiquidGlass::DrawRoundedBorder(Graphics(), DrawR,
						AccentCol.WithAlpha(0.85f),
						AccentCol.WithAlpha(0.45f),
						IGraphics::CORNER_ALL, DrawR.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
				}
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
				TextRender()->TextColor((Danger && Hot) ? ColorRGBA(1.0f, 0.412f, 0.380f, 1.0f) : ColorRGBA(1.0f, 1.0f, 1.0f, Selected ? 1.0f : 0.94f));
				Ui()->DoLabel(&DrawR, pIcon, TClientLiquidGlass::Px(12.5f), TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->SetRenderFlags(0);
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
				if(UnreadDot)
				{
					const float DotSize = TClientLiquidGlass::Px(5.5f);
					const CUIRect Dot{DrawR.x + DrawR.w - DotSize - TClientLiquidGlass::Px(2.0f), DrawR.y + TClientLiquidGlass::Px(2.0f), DotSize, DotSize};
					Dot.Draw(ColorRGBA(0.2039f, 0.7804f, 0.3490f, 1.0f), IGraphics::CORNER_ALL, DotSize * 0.5f);
				}
				return Ui()->DoButtonLogic(pId, 0, &Rect, BUTTONFLAG_LEFT) != 0;
			};

			const bool NewsSelected = !m_ShowStart && m_MenuPage == PAGE_NEWS;
			const bool DemosSelected = !m_ShowStart && m_MenuPage == PAGE_DEMOS;

			Actions.VSplitLeft(CircleSide, &Button, &Actions);
			Actions.VSplitLeft(DockGap, nullptr, &Actions);
			static CButtonContainer s_NewsButton;
			if(DrawCircleIconBtn(&s_NewsButton, FontIcon::NEWSPAPER, Button, false, NewsSelected, g_Config.m_UiUnreadNews != 0))
			{
				m_ShowStart = false;
				SetMenuPage(PAGE_NEWS);
			}
			GameClient()->m_Tooltips.DoToolTip(&s_NewsButton, &Button, Localize("News"));

			Actions.VSplitLeft(CircleSide, &Button, &Actions);
			Actions.VSplitLeft(DockGap, nullptr, &Actions);
			static CButtonContainer s_DemoButton;
			if(DrawCircleIconBtn(&s_DemoButton, FontIcon::CLAPPERBOARD, Button, false, DemosSelected))
			{
				m_ShowStart = false;
				SetMenuPage(PAGE_DEMOS);
			}
			GameClient()->m_Tooltips.DoToolTip(&s_DemoButton, &Button, Localize("Demos"));

		Actions.VSplitLeft(CircleSide, &Button, &Actions);
		Actions.VSplitLeft(DockGap, nullptr, &Actions);
		static CButtonContainer s_EditorButton;
		if(DrawCircleIconBtn(&s_EditorButton, FontIcon::PEN_TO_SQUARE, Button))
		{
			g_Config.m_ClEditor = 1;
			Input()->MouseModeRelative();
		}
		GameClient()->m_Tooltips.DoToolTip(&s_EditorButton, &Button, Localize("Editor"));

		Actions.VSplitLeft(CircleSide, &Button, &Actions);
		static CButtonContainer s_QuitButton;
		if(DrawCircleIconBtn(&s_QuitButton, FontIcon::POWER_OFF, Button, true))
		{
			if(GameClient()->Editor()->HasUnsavedData() || (GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmQuitTime && g_Config.m_ClConfirmQuitTime >= 0) || m_MenusIngameTouchControls.UnsavedChanges() || GameClient()->m_TouchControls.HasEditingChanges())
				ShowQuitPopup();
			else
				Client()->Quit();
		}
		GameClient()->m_Tooltips.DoToolTip(&s_QuitButton, &Button, Localize("Quit"));

		const bool IsBrowser = m_MenuPage >= PAGE_INTERNET && m_MenuPage <= PAGE_FAVORITE_COMMUNITY_5;

			const char *apTabLabels[3] = {TCLocalize("Home"), TCLocalize("Server list"), Localize("Settings")};
			const float TabFontSize = TClientLiquidGlass::Px(12.0f);
			float MaxTabLabelW = 0.0f;
			for(const char *pLabel : apTabLabels)
				MaxTabLabelW = std::max(MaxTabLabelW, TextRender()->TextWidth(TabFontSize, pLabel));

			CUIRect Bottom;
			Bottom.w = std::min(std::max(TClientLiquidGlass::Px(252.0f), (MaxTabLabelW + TClientLiquidGlass::Px(22.0f)) * 3.0f + TClientLiquidGlass::Px(7.0f)), std::max(TClientLiquidGlass::Px(160.0f), Screen.w - TClientLiquidGlass::Px(24.0f)));
			Bottom.h = TClientLiquidGlass::Px(40.0f);
			Bottom.x = Screen.x + (Screen.w - Bottom.w) / 2.0f;
			Bottom.y = Screen.y + Screen.h - Bottom.h - TClientLiquidGlass::Px(16.0f);
			TClientLiquidGlass::DrawSurface(Graphics(), Bottom, TClientLiquidGlass::ESurface::DOCK, IGraphics::CORNER_ALL, Bottom.h / 2.0f);
			Bottom.Margin(TClientLiquidGlass::Px(3.5f), &Bottom);
			// 底部导航按原稿：选中项是白色半透明「镜片」，三个紧凑等宽胶囊，360ms spring-bouncy 滑动
			CUIRect aTabs[3];
			const float TabWidth = Bottom.w / 3.0f;
			Bottom.VSplitLeft(TabWidth, &aTabs[0], &Bottom);
			Bottom.VSplitLeft(TabWidth, &aTabs[1], &Bottom);
			aTabs[2] = Bottom;
			static CButtonContainer s_aTabs[3];
			const bool BrowserSelected = !m_ShowStart && IsBrowser;
			const bool aTabSelected[3] = {m_ShowStart, BrowserSelected, !m_ShowStart && m_MenuPage == PAGE_SETTINGS};
			const int ActiveTabIndex = aTabSelected[0] ? 0 : (aTabSelected[1] ? 1 : (aTabSelected[2] ? 2 : -1));
			if(ActiveTabIndex >= 0)
			{
				CUIRect TargetLens = aTabs[ActiveTabIndex];
				TargetLens.Margin(TClientLiquidGlass::Px(1.5f), &TargetLens);
				static TClientLiquidGlass::SLensAnimator s_BottomNavLens;
				bool Stretching = false;
				const CUIRect Lens = s_BottomNavLens.Sample(ActiveTabIndex, TargetLens, &Stretching);
				TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
			}
			int NextTab = -1;
			for(int TabIndex = 0; TabIndex < 3; ++TabIndex)
			{
				const bool Clicked = Ui()->DoButtonLogic(&s_aTabs[TabIndex], aTabSelected[TabIndex], &aTabs[TabIndex], BUTTONFLAG_LEFT) != 0;
				if(!aTabSelected[TabIndex] && Ui()->HotItem() == &s_aTabs[TabIndex])
				{
					CUIRect Hover = aTabs[TabIndex];
					Hover.Margin(TClientLiquidGlass::Px(1.5f), &Hover);
					Hover.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, Hover.h / 2.0f);
				}
				TextRender()->TextColor(aTabSelected[TabIndex] ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
				SLabelProperties TabProps;
				TabProps.m_MaxWidth = std::max(0.0f, aTabs[TabIndex].w - TClientLiquidGlass::Px(8.0f));
				TabProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&aTabs[TabIndex], apTabLabels[TabIndex], TabFontSize, TEXTALIGN_MC, TabProps);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				if(Clicked)
					NextTab = TabIndex;
			}
		if(NextTab == 0)
		{
			m_ShowStart = true;
		}
		else if(NextTab == 1)
		{
			m_ShowStart = false;
			if(!IsBrowser)
				SetMenuPage(PAGE_INTERNET);
		}
		else if(NextTab == 2)
		{
			m_ShowStart = false;
			SetMenuPage(PAGE_SETTINGS);
		}

		if(m_ShowStart && Screen.w > TClientLiquidGlass::Px(500.0f))
		{
			CUIRect Version, ConsoleButton;
			Version.w = TClientLiquidGlass::Px(80.0f);
			Version.h = TClientLiquidGlass::Px(16.0f);
			Version.x = Screen.x + Screen.w - TClientLiquidGlass::Px(112.0f);
			Version.y = Screen.y + Screen.h - TClientLiquidGlass::Px(25.0f);
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.82f));
			Ui()->DoLabel(&Version, GAME_RELEASE_VERSION, TClientLiquidGlass::Px(10.0f), TEXTALIGN_MR);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			ConsoleButton.w = TClientLiquidGlass::Px(26.0f);
			ConsoleButton.h = TClientLiquidGlass::Px(26.0f);
			ConsoleButton.x = Screen.x + Screen.w - TClientLiquidGlass::Px(30.0f);
			ConsoleButton.y = Screen.y + Screen.h - TClientLiquidGlass::Px(30.0f);
			static CButtonContainer s_ConsoleButton;
			if(Ui()->DoButton_FontIcon(&s_ConsoleButton, FontIcon::TERMINAL, 0, &ConsoleButton, BUTTONFLAG_LEFT))
				GameClient()->m_GameConsole.Toggle(CGameConsole::CONSOLETYPE_LOCAL);
			GameClient()->m_Tooltips.DoToolTip(&s_ConsoleButton, &ConsoleButton, Localize("Console"));
		}
	}

void CMenus::RenderLoadingDirect(const char *pCaption, const char *pContent, std::optional<float> Progress)
{
	// TODO: not supported right now due to separate render thread

	// make sure that we don't render for each little thing we load
	// because that will slow down loading if we have vsync
	// make sure we otherwise update the progressbar if we have one for a smoother animation
	const std::chrono::nanoseconds Now = time_get_nanoseconds();

	/* Limit FPS to something reasonable. Ideally the values would just be stored and the rendering would be on a **consistent** timer with 60Hz
	 * Waiting for calls of this function makes the rendering stutter, which you can notice with the background
	 */
	int RefreshRate = g_Config.m_GfxVsync || !Progress.has_value() ? 60 : (in_range(g_Config.m_GfxRefreshRate, 1, 300) ? g_Config.m_GfxRefreshRate : 300);
	if(RefreshRate > 0 && Now - m_LoadingState.m_LastRender < std::chrono::nanoseconds(1s) / RefreshRate)
		return;

	// need up date this here to get correct
	ms_GuiColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_UiColor, true));

	Ui()->MapScreen();

	if(GameClient()->m_MenuBackground.IsLoading())
	{
		// Avoid rendering while loading the menu background as this would otherwise
		// cause the regular menu background to be rendered for a few frames while
		// the menu background is not loaded yet.
		return;
	}
	if(!GameClient()->m_MenuBackground.Render())
	{
		RenderBackground();
	}

	m_LoadingState.m_LastRender = Now;

	const bool OutgameGlass = TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	TClientLiquidGlass::SetFrameActive(OutgameGlass);
	TClientLiquidGlass::SetFrameAspect(Graphics()->ScreenAspect(), OutgameGlass);

	CUIRect Box;
	Ui()->Screen()->Margin(160.0f, &Box);

	Graphics()->TextureClear();
	Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 15.0f);
	Box.Margin(20.0f, &Box);

	CUIRect Label;
	Box.HSplitTop(24.0f, &Label, &Box);
	Ui()->DoLabel(&Label, pCaption, 24.0f, TEXTALIGN_MC);

	Box.HSplitTop(20.0f, nullptr, &Box);
	Box.HSplitTop(24.0f, &Label, &Box);
	Ui()->DoLabel(&Label, pContent, 20.0f, TEXTALIGN_MC);

	if(Progress.has_value())
	{
		CUIRect ProgressBar;
		Box.HSplitBottom(30.0f, &Box, nullptr);
		Box.HSplitBottom(25.0f, &Box, &ProgressBar);
		ProgressBar.VMargin(20.0f, &ProgressBar);
		Ui()->RenderProgressBar(ProgressBar, std::clamp(Progress.value(), 0.0f, 1.0f));
	}

	TClientLiquidGlass::SetFrameActive(false);

	Graphics()->SetColor(1.0, 1.0, 1.0, 1.0);

	Client()->UpdateAndSwap();
}

void CMenus::RenderLoading(const char *pCaption, const char *pContent, int IncreaseCounter)
{
	// does not support multithreading

	const int CurLoadRenderCount = m_LoadingState.m_Current;
	m_LoadingState.m_Current += IncreaseCounter;
	dbg_assert(m_LoadingState.m_Current <= m_LoadingState.m_Total, "Invalid progress for RenderLoading");
	RenderLoadingDirect(pCaption, pContent, m_LoadingState.m_Total > 0 ? std::make_optional(CurLoadRenderCount / (float)m_LoadingState.m_Total) : std::nullopt);
}

void CMenus::FinishLoading()
{
	m_LoadingState.m_Current = 0;
	m_LoadingState.m_Total = 0;
}

void CMenus::RenderNews(CUIRect MainView)
{
	GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_NEWS);

	g_Config.m_UiUnreadNews = false;

		if(TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
			TClientLiquidGlass::DrawSurface(Graphics(), MainView, TClientLiquidGlass::ESurface::PANEL, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(22.0f));
	else
		MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);

	MainView.HSplitTop(10.0f, nullptr, &MainView);
	MainView.VSplitLeft(15.0f, nullptr, &MainView);

	CUIRect Label;

	const char *pStr = Client()->News();
	char aLine[256];
	while((pStr = str_next_token(pStr, "\n", aLine, sizeof(aLine))))
	{
		const int Len = str_length(aLine);
		if(Len > 0 && aLine[0] == '|' && aLine[Len - 1] == '|')
		{
			MainView.HSplitTop(30.0f, &Label, &MainView);
			aLine[Len - 1] = '\0';
			Ui()->DoLabel(&Label, aLine + 1, 20.0f, TEXTALIGN_ML);
		}
		else
		{
			MainView.HSplitTop(20.0f, &Label, &MainView);
			Ui()->DoLabel(&Label, aLine, 15.f, TEXTALIGN_ML);
		}
	}
}

void CMenus::OnInterfacesInit(CGameClient *pClient)
{
	CComponentInterfaces::OnInterfacesInit(pClient);
	m_MenusIngameTouchControls.OnInterfacesInit(pClient);
	m_MenusSettingsControls.OnInterfacesInit(pClient);
	m_MenusStart.OnInterfacesInit(pClient);
	m_CommunityIcons.OnInterfacesInit(pClient);
}

void CMenus::OnInit()
{
	if(g_Config.m_ClShowWelcome)
	{
		m_Popup = POPUP_LANGUAGE;
		m_CreateDefaultFavoriteCommunities = true;
	}

	if(g_Config.m_UiPage >= PAGE_FAVORITE_COMMUNITY_1 && g_Config.m_UiPage <= PAGE_FAVORITE_COMMUNITY_5 &&
		(size_t)(g_Config.m_UiPage - PAGE_FAVORITE_COMMUNITY_1) >= ServerBrowser()->FavoriteCommunities().size())
	{
		// Reset page to internet when there is no favorite community for this page.
		g_Config.m_UiPage = PAGE_INTERNET;
	}

	if(g_Config.m_ClSkipStartMenu)
	{
		m_ShowStart = false;
	}
	m_MenuPage = g_Config.m_UiPage;

	m_RefreshButton.Init(Ui(), -1);
	m_ConnectButton.Init(Ui(), -1);

	Console()->Chain("add_favorite", ConchainFavoritesUpdate, this);
	Console()->Chain("remove_favorite", ConchainFavoritesUpdate, this);
	Console()->Chain("add_friend", ConchainFriendlistUpdate, this);
	Console()->Chain("remove_friend", ConchainFriendlistUpdate, this);

	Console()->Chain("add_excluded_community", ConchainCommunitiesUpdate, this);
	Console()->Chain("remove_excluded_community", ConchainCommunitiesUpdate, this);
	Console()->Chain("add_excluded_country", ConchainCommunitiesUpdate, this);
	Console()->Chain("remove_excluded_country", ConchainCommunitiesUpdate, this);
	Console()->Chain("add_excluded_type", ConchainCommunitiesUpdate, this);
	Console()->Chain("remove_excluded_type", ConchainCommunitiesUpdate, this);

	Console()->Chain("ui_page", ConchainUiPageUpdate, this);

	Console()->Chain("snd_enable", ConchainUpdateMusicState, this);
	Console()->Chain("snd_enable_music", ConchainUpdateMusicState, this);
	Console()->Chain("cl_background_entities", ConchainBackgroundEntities, this);

	Console()->Chain("cl_assets_entities", ConchainAssetsEntities, this);
	Console()->Chain("cl_asset_game", ConchainAssetGame, this);
	Console()->Chain("cl_asset_emoticons", ConchainAssetEmoticons, this);
	Console()->Chain("cl_asset_particles", ConchainAssetParticles, this);
	Console()->Chain("cl_asset_hud", ConchainAssetHud, this);
	Console()->Chain("cl_asset_extras", ConchainAssetExtras, this);

	Console()->Chain("demo_play", ConchainDemoPlay, this);
	Console()->Chain("demo_speed", ConchainDemoSpeed, this);

	m_TextureBlob = Graphics()->LoadTexture("blob.png", IStorage::TYPE_ALL);

	// setup load amount
	m_LoadingState.m_Current = 0;
	m_LoadingState.m_Total = g_pData->m_NumImages + GameClient()->ComponentCount();
	if(!g_Config.m_ClThreadsoundloading)
		m_LoadingState.m_Total += g_pData->m_NumSounds;

	m_IsInit = true;

	// load menu images
	m_vMenuImages.clear();
	Storage()->ListDirectory(IStorage::TYPE_ALL, "menuimages", MenuImageScan, this);

	m_CommunityIcons.Load();

	// Quad for the direction arrows above the player
	m_DirectionQuadContainerIndex = Graphics()->CreateQuadContainer(false);
	Graphics()->QuadContainerAddSprite(m_DirectionQuadContainerIndex, 0.f, 0.f, 22.f);
	Graphics()->QuadContainerUpload(m_DirectionQuadContainerIndex);
}

void CMenus::ConchainBackgroundEntities(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments())
	{
		CMenus *pSelf = (CMenus *)pUserData;
		if(str_comp(g_Config.m_ClBackgroundEntities, pSelf->GameClient()->m_Background.MapName()) != 0)
			pSelf->GameClient()->m_Background.LoadBackground();
	}
}

void CMenus::ConchainUpdateMusicState(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	auto *pSelf = (CMenus *)pUserData;
	if(pResult->NumArguments())
		pSelf->UpdateMusicState();
}

void CMenus::UpdateMusicState()
{
	const bool ShouldPlay = Client()->State() == IClient::STATE_OFFLINE && g_Config.m_SndEnable && g_Config.m_SndMusic;
	if(ShouldPlay && !GameClient()->m_Sounds.IsPlaying(SOUND_MENU))
		GameClient()->m_Sounds.Enqueue(CSounds::CHN_MUSIC, SOUND_MENU);
	else if(!ShouldPlay && GameClient()->m_Sounds.IsPlaying(SOUND_MENU))
		GameClient()->m_Sounds.Stop(SOUND_MENU);
	if(!ShouldPlay)
		GameClient()->m_MapSounds.StopAll();
}

void CMenus::PopupMessage(const char *pTitle, const char *pMessage, const char *pButtonLabel, int NextPopup, FPopupButtonCallback pfnButtonCallback)
{
	// reset active item
	Ui()->SetActiveItem(nullptr);

	str_copy(m_aPopupTitle, pTitle);
	str_copy(m_aPopupMessage, pMessage);
	str_copy(m_aPopupButtons[BUTTON_CONFIRM].m_aLabel, pButtonLabel);
	m_aPopupButtons[BUTTON_CONFIRM].m_NextPopup = NextPopup;
	m_aPopupButtons[BUTTON_CONFIRM].m_pfnCallback = pfnButtonCallback;
	m_Popup = POPUP_MESSAGE;
}

void CMenus::PopupConfirm(const char *pTitle, const char *pMessage, const char *pConfirmButtonLabel, const char *pCancelButtonLabel,
	FPopupButtonCallback pfnConfirmButtonCallback, int ConfirmNextPopup, FPopupButtonCallback pfnCancelButtonCallback, int CancelNextPopup)
{
	// reset active item
	Ui()->SetActiveItem(nullptr);

	str_copy(m_aPopupTitle, pTitle);
	str_copy(m_aPopupMessage, pMessage);
	str_copy(m_aPopupButtons[BUTTON_CONFIRM].m_aLabel, pConfirmButtonLabel);
	m_aPopupButtons[BUTTON_CONFIRM].m_NextPopup = ConfirmNextPopup;
	m_aPopupButtons[BUTTON_CONFIRM].m_pfnCallback = pfnConfirmButtonCallback;
	str_copy(m_aPopupButtons[BUTTON_CANCEL].m_aLabel, pCancelButtonLabel);
	m_aPopupButtons[BUTTON_CANCEL].m_NextPopup = CancelNextPopup;
	m_aPopupButtons[BUTTON_CANCEL].m_pfnCallback = pfnCancelButtonCallback;
	m_Popup = POPUP_CONFIRM;
}

void CMenus::PopupWarning(const char *pTopic, const char *pBody, const char *pButton, std::chrono::nanoseconds Duration)
{
	// no multiline support for console
	std::string BodyStr = pBody;
	std::replace(BodyStr.begin(), BodyStr.end(), '\n', ' ');
	log_warn("client", "%s: %s", pTopic, BodyStr.c_str());

	Ui()->SetActiveItem(nullptr);

	str_copy(m_aMessageTopic, pTopic);
	str_copy(m_aMessageBody, pBody);
	str_copy(m_aMessageButton, pButton);
	m_Popup = POPUP_WARNING;
	SetActive(true);

	m_PopupWarningDuration = Duration;
	m_PopupWarningLastTime = time_get_nanoseconds();
}

bool CMenus::CanDisplayWarning() const
{
	return m_Popup == POPUP_NONE;
}

void CMenus::Render()
{
	Ui()->MapScreen();
	Ui()->SetMouseSlow(false);

	static int s_Frame = 0;
	if(s_Frame == 0)
	{
		RefreshBrowserTab(true);
		s_Frame++;
	}
	else if(s_Frame == 1)
	{
		UpdateMusicState();
		s_Frame++;
	}
	else
	{
		m_CommunityIcons.Update();
	}

	// Initially add DDNet as favorite community and select its tab.
	// This must be delayed until the DDNet info is available.
	if(m_CreateDefaultFavoriteCommunities &&
		ServerBrowser()->DDNetInfoAvailable())
	{
		m_CreateDefaultFavoriteCommunities = false;
		if(ServerBrowser()->Community(IServerBrowser::COMMUNITY_DDNET) != nullptr)
		{
			ServerBrowser()->FavoriteCommunitiesFilter().Clear();
			ServerBrowser()->FavoriteCommunitiesFilter().Add(IServerBrowser::COMMUNITY_DDNET);
			SetMenuPage(PAGE_FAVORITE_COMMUNITY_1);
			ServerBrowser()->Refresh(IServerBrowser::TYPE_FAVORITE_COMMUNITY_1);
		}
	}
	if(m_JoinTutorial.m_Queued && m_Popup == POPUP_NONE)
	{
		const char *pAddr = ServerBrowser()->GetTutorialServer();
		if(pAddr)
		{
			Client()->Connect(pAddr);
		}
		else
		{
			m_Popup = POPUP_JOIN_TUTORIAL;
		}
		m_JoinTutorial.m_Queued = false;
	}

	// Determine the client state once before rendering because it can change
	// while rendering which causes frames with broken user interface.
	const IClient::EClientState ClientState = Client()->State();

	if(ClientState == IClient::STATE_ONLINE || ClientState == IClient::STATE_DEMOPLAYBACK)
	{
		ms_ColorTabbarInactive = ms_ColorTabbarInactiveIngame;
		ms_ColorTabbarActive = ms_ColorTabbarActiveIngame;
		ms_ColorTabbarHover = ms_ColorTabbarHoverIngame;
	}
	else
	{
		if(!GameClient()->m_MenuBackground.Render())
		{
			RenderBackground();
		}
		ms_ColorTabbarInactive = ms_ColorTabbarInactiveOutgame;
		ms_ColorTabbarActive = ms_ColorTabbarActiveOutgame;
		ms_ColorTabbarHover = ms_ColorTabbarHoverOutgame;
	}

	ms_ColorTabbarActive.a *= g_Config.m_TcUiBackgroundOpacity / 100.0f;
	ms_ColorTabbarInactive.a *= g_Config.m_TcUiBackgroundOpacity / 100.0f;
	CUIRect Screen = *Ui()->Screen();
	if(Client()->State() != IClient::STATE_DEMOPLAYBACK || m_Popup != POPUP_NONE)
	{
		Screen.Margin(10.0f, &Screen);
	}

	switch(ClientState)
	{
	case IClient::STATE_QUITTING:
	case IClient::STATE_RESTARTING:
		// Render nothing except menu background. This should not happen for more than one frame.
		return;

	case IClient::STATE_CONNECTING:
		RenderPopupConnecting(Screen);
		break;

	case IClient::STATE_LOADING:
		RenderPopupLoading(Screen);
		break;

			case IClient::STATE_OFFLINE:
				if(TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, ClientState, g_Config.m_ClEditor != 0))
				{
					// 全屏只做极轻晕影压暗，让背后的蓝天白云和暖月清晰透进来；
					// 同时全程清除默认文字黑描边，恢复 Apple 风格的锐利清晰字体。
					TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
						const CUIRect FullScreen = *Ui()->Screen();
						const float Dim = std::clamp(1.0f - g_Config.m_TcUiBackgroundOpacity / 100.0f, 0.0f, 1.0f);
						Graphics()->DrawRect(FullScreen.x, FullScreen.y, FullScreen.w, FullScreen.h,
							ColorRGBA(0.02f, 0.03f, 0.05f, 0.04f + 0.08f * Dim),
							IGraphics::CORNER_NONE, 0.0f);

					if(m_Popup != POPUP_NONE)
					{
						RenderPopupFullscreen(Screen);
						TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
						break;
					}

					const bool IsBrowser = !m_ShowStart && m_MenuPage >= PAGE_INTERNET && m_MenuPage <= PAGE_FAVORITE_COMMUNITY_5;
					CUIRect MainView = Screen;
					const float ChromeTop = TClientLiquidGlass::Px(68.0f);
					const float ChromeBottom = TClientLiquidGlass::Px(70.0f);
					MainView.y += ChromeTop;
					MainView.h = std::max(0.0f, MainView.h - ChromeTop - ChromeBottom);
					MainView.VMargin(std::min(TClientLiquidGlass::Px(18.0f), MainView.w * 0.028f), &MainView);

					// 规范 §4.3 ③：页面切换 380ms spring-smooth 从 scale 0.97 + 下移 10px 回到 1.0
					const int ScreenKey = m_ShowStart ? 0 : (IsBrowser ? 1 : m_MenuPage + 10);
					static int s_LastScreenKey = -1;
					static std::chrono::nanoseconds s_ScreenSwitchTime{0};
					if(s_LastScreenKey != ScreenKey)
					{
						s_LastScreenKey = ScreenKey;
						s_ScreenSwitchTime = time_get_nanoseconds();
					}
					const double ScreenElapsedMs = std::chrono::duration<double, std::milli>(time_get_nanoseconds() - s_ScreenSwitchTime).count();
					if(ScreenElapsedMs < 380.0)
					{
						const float K = TClientLiquidGlass::EvaluateCurve(TClientLiquidGlass::ECurve::SPRING_SMOOTH, static_cast<float>(ScreenElapsedMs / 380.0));
						const float Scale = 0.97f + 0.03f * K;
						const float OffsetY = TClientLiquidGlass::Px(10.0f) * (1.0f - K);
						MainView = TClientLiquidGlass::ScaleRectCenter(MainView, Scale);
						MainView.y += OffsetY;
					}

					if(m_ShowStart)
					{
						m_MenusStart.RenderStartMenu(MainView);
					}
					else if(m_MenuPage == PAGE_NEWS)
					{
						RenderNews(MainView);
					}
					else if(IsBrowser)
					{
						RenderServerbrowser(MainView);
					}
					else if(m_MenuPage == PAGE_DEMOS)
					{
						RenderDemoBrowser(MainView);
					}
					else if(m_MenuPage == PAGE_SETTINGS)
					{
						RenderSettings(MainView);
					}
					else
					{
						dbg_assert_failed("Invalid m_MenuPage: %d", m_MenuPage);
					}
					RenderLiquidGlassChrome(Screen);
					TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
				}
			else if(m_Popup != POPUP_NONE)
			{
				RenderPopupFullscreen(Screen);
			}
			else if(m_ShowStart)
			{
				m_MenusStart.RenderStartMenu(Screen);
			}
			else
			{
				CUIRect TabBar, MainView;
				Screen.HSplitTop(24.0f, &TabBar, &MainView);

				if(m_MenuPage == PAGE_NEWS)
				{
					RenderNews(MainView);
				}
				else if(m_MenuPage >= PAGE_INTERNET && m_MenuPage <= PAGE_FAVORITE_COMMUNITY_5)
				{
					RenderServerbrowser(MainView);
				}
				else if(m_MenuPage == PAGE_DEMOS)
				{
					RenderDemoBrowser(MainView);
				}
				else if(m_MenuPage == PAGE_SETTINGS)
				{
					RenderSettings(MainView);
				}
				else
				{
					dbg_assert_failed("Invalid m_MenuPage: %d", m_MenuPage);
				}

				RenderMenubar(TabBar, ClientState);
			}
			break;

	case IClient::STATE_ONLINE:
		if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, ClientState, g_Config.m_ClEditor != 0))
		{
			TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
				const CUIRect FullScreen = *Ui()->Screen();
				const float ScrimAlpha = (m_Popup == POPUP_NONE && m_GamePage == PAGE_GAME) ? 0.08f : 0.16f;
				Graphics()->DrawRect(FullScreen.x, FullScreen.y, FullScreen.w, FullScreen.h,
					ColorRGBA(0.02f, 0.03f, 0.05f, ScrimAlpha), IGraphics::CORNER_NONE, 0.0f);

			if(m_Popup != POPUP_NONE)
			{
				RenderPopupFullscreen(Screen);
				TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
				break;
			}

				// 避让顶部居中的灵动岛安全区，悬浮控制条置于下方居中位置；
				// 常规对局页保持 860px 聚焦宽度，切到服务器列表/设置页平滑展开至 1060px（360ms 弹簧缓动）。
				const bool WideIngamePage = (m_GamePage == PAGE_NETWORK || m_GamePage == PAGE_SETTINGS);
				const float TargetShellW = std::min(TClientLiquidGlass::Px(WideIngamePage ? 1060.0f : 860.0f), FullScreen.w * (WideIngamePage ? 0.94f : 0.92f));
				static float s_EscShellAnimFromW = 0.0f;
				static float s_EscShellAnimToW = 0.0f;
				static std::chrono::nanoseconds s_EscShellWidthTime{0};
				if(s_EscShellAnimToW <= 0.0f)
				{
					s_EscShellAnimFromW = TargetShellW;
					s_EscShellAnimToW = TargetShellW;
					s_EscShellWidthTime = time_get_nanoseconds();
				}
				else if(std::abs(s_EscShellAnimToW - TargetShellW) > 0.5f)
				{
					const double PrevElapsed = std::chrono::duration<double, std::milli>(time_get_nanoseconds() - s_EscShellWidthTime).count();
					const float PrevK = TClientLiquidGlass::EvaluateCurve(TClientLiquidGlass::ECurve::SPRING_SMOOTH, static_cast<float>(std::clamp(PrevElapsed / 360.0, 0.0, 1.0)));
					s_EscShellAnimFromW = s_EscShellAnimFromW + (s_EscShellAnimToW - s_EscShellAnimFromW) * PrevK;
					s_EscShellAnimToW = TargetShellW;
					s_EscShellWidthTime = time_get_nanoseconds();
				}
				const double WidthElapsedMs = std::chrono::duration<double, std::milli>(time_get_nanoseconds() - s_EscShellWidthTime).count();
				const float WidthK = TClientLiquidGlass::EvaluateCurve(TClientLiquidGlass::ECurve::SPRING_SMOOTH, static_cast<float>(std::clamp(WidthElapsedMs / 360.0, 0.0, 1.0)));
				const float ShellW = s_EscShellAnimFromW + (s_EscShellAnimToW - s_EscShellAnimFromW) * WidthK;
				CUIRect EscBar;
			EscBar.w = ShellW;
			EscBar.h = TClientLiquidGlass::Px(44.0f);
			EscBar.x = FullScreen.x + (FullScreen.w - EscBar.w) * 0.5f;
			EscBar.y = FullScreen.y + TClientLiquidGlass::Px(52.0f);

			CUIRect MainView;
			MainView.x = EscBar.x;
			MainView.w = EscBar.w;
			MainView.y = EscBar.y + EscBar.h + TClientLiquidGlass::Px(10.0f);
			MainView.h = std::max(0.0f, FullScreen.h - MainView.y - TClientLiquidGlass::Px(22.0f));

			static int s_LastIngamePage = -1;
			static std::chrono::nanoseconds s_IngameSwitchTime{0};
			if(s_LastIngamePage != m_GamePage)
			{
				s_LastIngamePage = m_GamePage;
				s_IngameSwitchTime = time_get_nanoseconds();
			}
			const double ElapsedMs = std::chrono::duration<double, std::milli>(time_get_nanoseconds() - s_IngameSwitchTime).count();
			if(ElapsedMs < 300.0)
			{
				const float K = TClientLiquidGlass::EvaluateCurve(TClientLiquidGlass::ECurve::SPRING_SMOOTH, static_cast<float>(ElapsedMs / 300.0));
				MainView = TClientLiquidGlass::ScaleRectCenter(MainView, 0.978f + 0.022f * K);
				MainView.y += TClientLiquidGlass::Px(8.0f) * (1.0f - K);
			}

			if(m_GamePage == PAGE_GAME)
			{
				RenderGame(MainView);
				RenderIngameHint();
			}
			else if(m_GamePage == PAGE_PLAYERS)
			{
				RenderPlayers(MainView);
			}
			else if(m_GamePage == PAGE_SERVER_INFO)
			{
				RenderServerInfo(MainView);
			}
			else if(m_GamePage == PAGE_NETWORK)
			{
				RenderInGameNetwork(MainView);
			}
			else if(m_GamePage == PAGE_GHOST)
			{
				RenderGhost(MainView);
			}
			else if(m_GamePage == PAGE_CALLVOTE)
			{
				RenderServerControl(MainView);
			}
			else if(m_GamePage == PAGE_DEMOS)
			{
				RenderDemoBrowser(MainView);
			}
			else if(m_GamePage == PAGE_SETTINGS)
			{
				RenderSettings(MainView);
			}
			else
			{
				dbg_assert_failed("Invalid m_GamePage: %d", m_GamePage);
			}

			RenderIngameLiquidGlassBar(EscBar);
			TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
			break;
		}
		if(m_Popup != POPUP_NONE)
		{
			RenderPopupFullscreen(Screen);
		}
		else
		{
			CUIRect TabBar, MainView;
			Screen.HSplitTop(24.0f, &TabBar, &MainView);

			if(m_GamePage == PAGE_GAME)
			{
				RenderGame(MainView);
				RenderIngameHint();
			}
			else if(m_GamePage == PAGE_PLAYERS)
			{
				RenderPlayers(MainView);
			}
			else if(m_GamePage == PAGE_SERVER_INFO)
			{
				RenderServerInfo(MainView);
			}
			else if(m_GamePage == PAGE_NETWORK)
			{
				RenderInGameNetwork(MainView);
			}
			else if(m_GamePage == PAGE_GHOST)
			{
				RenderGhost(MainView);
			}
			else if(m_GamePage == PAGE_CALLVOTE)
			{
				RenderServerControl(MainView);
			}
			else if(m_GamePage == PAGE_DEMOS)
			{
				RenderDemoBrowser(MainView);
			}
			else if(m_GamePage == PAGE_SETTINGS)
			{
				RenderSettings(MainView);
			}
			else
			{
				dbg_assert_failed("Invalid m_GamePage: %d", m_GamePage);
			}

			RenderMenubar(TabBar, ClientState);
		}
		break;

	case IClient::STATE_DEMOPLAYBACK:
		if(m_Popup != POPUP_NONE)
		{
			RenderPopupFullscreen(Screen);
		}
		else
		{
			RenderDemoPlayer(Screen);
		}
		break;
	}

	Ui()->RenderPopupMenus();

	// Prevent UI elements from being hovered while a key reader is active
	if(GameClient()->m_KeyBinder.IsActive())
	{
		Ui()->SetHotItem(nullptr);
	}

	// Handle this escape hotkey after popup menus
	if(!m_ShowStart && ClientState == IClient::STATE_OFFLINE && Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
	{
		m_ShowStart = true;
	}
}

void CMenus::RenderPopupFullscreen(CUIRect Screen)
{
	char aBuf[1536];
	const char *pTitle = "";
	const char *pExtraText = "";
	const char *pButtonText = "";
	bool TopAlign = false;

	ColorRGBA BgColor = ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f);
	if(m_Popup == POPUP_MESSAGE || m_Popup == POPUP_CONFIRM)
	{
		pTitle = m_aPopupTitle;
		pExtraText = m_aPopupMessage;
		TopAlign = true;
	}
	else if(m_Popup == POPUP_DISCONNECTED)
	{
		pTitle = Localize("Disconnected");
		pExtraText = Client()->ErrorString();
		pButtonText = Localize("Ok");
		if(Client()->ReconnectTime() > 0)
		{
			str_format(aBuf, sizeof(aBuf), Localize("Reconnect in %d sec"), (int)((Client()->ReconnectTime() - time_get()) / time_freq()) + 1);
			pTitle = Client()->ErrorString();
			pExtraText = aBuf;
			pButtonText = Localize("Abort");
		}
	}
	else if(m_Popup == POPUP_RENAME_DEMO)
	{
		dbg_assert(m_DemolistSelectedIndex >= 0, "m_DemolistSelectedIndex invalid for POPUP_RENAME_DEMO");
		pTitle = m_vpFilteredDemos[m_DemolistSelectedIndex]->m_IsDir ? Localize("Rename folder") : Localize("Rename demo");
	}
#if defined(CONF_VIDEORECORDER)
	else if(m_Popup == POPUP_RENDER_DEMO)
	{
		pTitle = Localize("Render demo");
	}
	else if(m_Popup == POPUP_RENDER_DONE)
	{
		pTitle = Localize("Render complete");
	}
#endif
	else if(m_Popup == POPUP_PASSWORD)
	{
		pTitle = Localize("Password incorrect");
		pButtonText = Localize("Try again");
	}
	else if(m_Popup == POPUP_RESTART)
	{
		pTitle = Localize("Restart");
		pExtraText = Localize("Are you sure that you want to restart?");
	}
	else if(m_Popup == POPUP_QUIT)
	{
		pTitle = Localize("Quit");
		pExtraText = Localize("Are you sure that you want to quit?");
	}
	else if(m_Popup == POPUP_FIRST_LAUNCH)
	{
		pTitle = Localize("Welcome to DDNet");
		str_format(aBuf, sizeof(aBuf), "%s\n\n%s\n\n%s\n\n%s",
			Localize("DDraceNetwork is a cooperative online game where the goal is for you and your group of tees to reach the finish line of the map. As a newcomer you should start on Novice servers, which host the easiest maps. Consider the ping to choose a server close to you."),
			Localize("Use k key to kill (restart), q to pause and watch other players. See settings for other key binds."),
			Localize("It's recommended that you check the settings to adjust them to your liking before joining a server."),
			Localize("Please enter your nickname below."));
		pExtraText = aBuf;
		pButtonText = Localize("Ok");
		TopAlign = true;
	}
	else if(m_Popup == POPUP_JOIN_TUTORIAL)
	{
		pTitle = Localize("Joining Tutorial server");
	}
	else if(m_Popup == POPUP_POINTS)
	{
		pTitle = Localize("Existing Player");
		if(Client()->InfoState() == IClient::EInfoState::SUCCESS && Client()->Points() > 50)
		{
			str_format(aBuf, sizeof(aBuf), Localize("Your nickname '%s' is already used (%d points). Do you still want to use it?"), Client()->PlayerName(), Client()->Points());
			pExtraText = aBuf;
			TopAlign = true;
		}
		else
		{
			pExtraText = Localize("Checking for existing player with your name");
		}
	}
	else if(m_Popup == POPUP_WARNING)
	{
		BgColor = ColorRGBA(0.5f, 0.0f, 0.0f, 0.7f);
		pTitle = m_aMessageTopic;
		pExtraText = m_aMessageBody;
		pButtonText = m_aMessageButton;
		TopAlign = true;
	}
	else if(m_Popup == POPUP_SAVE_SKIN)
	{
		pTitle = Localize("Save skin");
		pExtraText = Localize("Are you sure you want to save your skin? If a skin with this name already exists, it will be replaced.");
	}
	else if(m_Popup == POPUP_LANGUAGE)
	{
		pTitle = Localize("Language");
	}

	CUIRect Box, Part;
	Box = Screen;
	const bool GlassPopup = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(GlassPopup)
	{
		float ModalCssW = 440.0f;
		float ModalCssH = 224.0f;
		if(m_Popup == POPUP_PASSWORD)
		{
			ModalCssW = 448.0f;
			ModalCssH = 288.0f;
		}
		else if(m_Popup == POPUP_WARNING)
		{
			ModalCssW = 472.0f;
			ModalCssH = 256.0f;
		}
		else if(m_Popup == POPUP_SAVE_SKIN)
		{
			ModalCssW = 460.0f;
			ModalCssH = 256.0f;
		}
		else if(m_Popup == POPUP_RENAME_DEMO || m_Popup == POPUP_POINTS || m_Popup == POPUP_JOIN_TUTORIAL)
		{
			ModalCssW = 456.0f;
			ModalCssH = 228.0f;
		}
#if defined(CONF_VIDEORECORDER)
		else if(m_Popup == POPUP_RENDER_DEMO)
		{
			ModalCssW = 520.0f;
			ModalCssH = 336.0f;
		}
		else if(m_Popup == POPUP_RENDER_DONE)
		{
			ModalCssW = 480.0f;
			ModalCssH = 264.0f;
		}
#endif
		else if(m_Popup == POPUP_LANGUAGE)
		{
			ModalCssW = 560.0f;
			ModalCssH = 440.0f;
		}
		else if(m_Popup == POPUP_FIRST_LAUNCH)
		{
			ModalCssW = 620.0f;
			ModalCssH = 464.0f;
		}
		const float Margin = TClientLiquidGlass::Px(32.0f);
		const float ModalW = std::min(TClientLiquidGlass::Px(ModalCssW), std::max(0.0f, Screen.w - Margin));
		const float ModalH = std::min(TClientLiquidGlass::Px(ModalCssH), std::max(0.0f, Screen.h - Margin));
		Box = {Screen.x + (Screen.w - ModalW) * 0.5f, Screen.y + (Screen.h - ModalH) * 0.5f, ModalW, ModalH};
	}
	else if(m_Popup != POPUP_FIRST_LAUNCH)
	{
		Box.Margin(150.0f, &Box);
	}

	// Background
	if(GlassPopup)
	{
		Ui()->Screen()->Draw(ColorRGBA(4.0f / 255.0f, 6.0f / 255.0f, 12.0f / 255.0f, 0.42f), IGraphics::CORNER_NONE, 0.0f);
		const float CardRadius = TClientLiquidGlass::Px(24.0f);
		if(TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
			TClientLiquidGlass::DrawIngameSurface(Graphics(), Box, TClientLiquidGlass::ESurface::POPOVER, IGraphics::CORNER_ALL, CardRadius);
		else
			TClientLiquidGlass::DrawSurface(Graphics(), Box, TClientLiquidGlass::ESurface::POPOVER, IGraphics::CORNER_ALL, CardRadius);
		if(m_Popup == POPUP_WARNING)
		{
			TClientLiquidGlass::DrawRoundedBorder(Graphics(), Box,
				ColorRGBA(1.0f, 0.27f, 0.23f, 0.78f),
				ColorRGBA(1.0f, 0.27f, 0.23f, 0.36f),
				IGraphics::CORNER_ALL, CardRadius, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
		}
	}
	else
		Box.Draw(BgColor, IGraphics::CORNER_ALL, 15.0f);

	auto DoGlassModalPrimaryBtn = [&](CButtonContainer *pId, const char *pLabel, const CUIRect &BtnRect, bool Danger = false, bool Disabled = false) -> bool {
		const bool Hot = !Disabled && (Ui()->HotItem() == pId || Ui()->CheckActiveItem(pId));
		const CUIRect DrawR = Disabled ? BtnRect : TClientLiquidGlass::ScaleRectCenter(BtnRect, TClientLiquidGlass::SamplePressScale(pId, Ui()->CheckActiveItem(pId), Hot));
		if(Disabled)
		{
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), DrawR,
				ColorRGBA(0.502f, 0.525f, 0.588f, 0.14f),
				ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f),
				IGraphics::CORNER_ALL, DrawR.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.42f));
		}
		else if(Danger)
		{
			TClientLiquidGlass::DrawOutlinedPill(Graphics(), DrawR,
				ColorRGBA(0.84f, 0.22f, 0.19f, Hot ? 0.95f : 0.88f),
				ColorRGBA(1.0f, 0.45f, 0.42f, 0.60f),
				IGraphics::CORNER_ALL, DrawR.h * 0.5f, TClientLiquidGlass::OnePhysicalPixel(Graphics()));
			TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
		}
		else
		{
			TClientLiquidGlass::DrawAccent(Graphics(), DrawR, g_Config.m_TcUiLiquidGlass, IGraphics::CORNER_ALL, DrawR.h * 0.5f);
			if(Hot)
				TClientLiquidGlass::DrawHoverSpecular(Graphics(), DrawR, DrawR.h * 0.5f, 0.9f);
			TextRender()->TextColor(TClientLiquidGlass::TextColorOnAccent(g_Config.m_TcUiLiquidGlass, 0.98f));
		}
		SLabelProperties ModalBtnProps;
		ModalBtnProps.m_MaxWidth = std::max(0.0f, DrawR.w - TClientLiquidGlass::Px(10.0f));
		ModalBtnProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&DrawR, pLabel, TClientLiquidGlass::Px(12.5f), TEXTALIGN_MC, ModalBtnProps);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return !Disabled && Ui()->DoButtonLogic(pId, 0, &BtnRect, BUTTONFLAG_LEFT) != 0;
	};

	// Title
	{
		CUIRect Title;
		Box.HSplitTop(GlassPopup ? TClientLiquidGlass::Px(20.0f) : 20.0f, nullptr, &Box);
		Box.HSplitTop(GlassPopup ? TClientLiquidGlass::Px(24.0f) : 24.0f, &Title, &Box);
		Box.HSplitTop(GlassPopup ? TClientLiquidGlass::Px(10.0f) : 20.0f, nullptr, &Box);
		Title.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 20.0f, &Title);

		if(GlassPopup && m_Popup == POPUP_WARNING)
			TextRender()->TextColor(ColorRGBA(1.0f, 0.48f, 0.45f, 1.0f));
		const float TitleFontSize = GlassPopup ? TClientLiquidGlass::Px(18.0f) : 24.0f;
		if(TextRender()->TextWidth(TitleFontSize, pTitle) > Title.w)
			Ui()->DoLabel(&Title, pTitle, TitleFontSize, TEXTALIGN_ML, {.m_MaxWidth = Title.w});
		else
			Ui()->DoLabel(&Title, pTitle, TitleFontSize, TEXTALIGN_MC);
		if(GlassPopup && m_Popup == POPUP_WARNING)
			TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	// Extra text (optional)
	if(m_Popup != POPUP_JOIN_TUTORIAL)
	{
		CUIRect ExtraText;
		float ExtraH = 24.0f;
		if(GlassPopup)
		{
			if(m_Popup == POPUP_FIRST_LAUNCH)
				ExtraH = TClientLiquidGlass::Px(196.0f);
			else if(m_Popup == POPUP_WARNING)
				ExtraH = TClientLiquidGlass::Px(116.0f);
			else if(m_Popup == POPUP_MESSAGE || m_Popup == POPUP_CONFIRM || m_Popup == POPUP_DISCONNECTED || m_Popup == POPUP_POINTS)
				ExtraH = TClientLiquidGlass::Px(84.0f);
			else if(m_Popup == POPUP_SAVE_SKIN)
				ExtraH = TClientLiquidGlass::Px(50.0f);
			else if(m_Popup == POPUP_PASSWORD)
				ExtraH = TClientLiquidGlass::Px(34.0f);
			else if(m_Popup == POPUP_QUIT || m_Popup == POPUP_RESTART)
				ExtraH = TClientLiquidGlass::Px(32.0f);
			else if(pExtraText[0] == '\0')
				ExtraH = 0.0f;
			else
				ExtraH = TClientLiquidGlass::Px(42.0f);
		}
		Box.HSplitTop(ExtraH, &ExtraText, &Box);
		ExtraText.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 20.0f, &ExtraText);
		if(pExtraText[0] != '\0')
		{
			const float ExtraTextFontSize = GlassPopup ? TClientLiquidGlass::Px(m_Popup == POPUP_FIRST_LAUNCH ? 12.0f : 13.0f) : (m_Popup == POPUP_FIRST_LAUNCH ? 16.0f : 20.0f);
			if(GlassPopup)
				TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.84f));

			if(TopAlign)
				Ui()->DoLabel(&ExtraText, pExtraText, ExtraTextFontSize, TEXTALIGN_TL, {.m_MaxWidth = ExtraText.w});
			else if(TextRender()->TextWidth(ExtraTextFontSize, pExtraText) > ExtraText.w)
				Ui()->DoLabel(&ExtraText, pExtraText, ExtraTextFontSize, GlassPopup ? TEXTALIGN_MC : TEXTALIGN_ML, {.m_MaxWidth = ExtraText.w});
			else
				Ui()->DoLabel(&ExtraText, pExtraText, ExtraTextFontSize, TEXTALIGN_MC);

			if(GlassPopup)
				TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}

	if(m_Popup == POPUP_MESSAGE || m_Popup == POPUP_CONFIRM)
	{
		CUIRect ButtonBar;
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.0f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Box, &ButtonBar);
		ButtonBar.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 100.0f, &ButtonBar);

		if(m_Popup == POPUP_MESSAGE)
		{
			static CButtonContainer s_ButtonConfirm;
			if(GlassPopup)
			{
				if(DoGlassModalPrimaryBtn(&s_ButtonConfirm, m_aPopupButtons[BUTTON_CONFIRM].m_aLabel, ButtonBar) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
				{
					m_Popup = m_aPopupButtons[BUTTON_CONFIRM].m_NextPopup;
					(this->*m_aPopupButtons[BUTTON_CONFIRM].m_pfnCallback)();
				}
			}
			else if(DoButton_Menu(&s_ButtonConfirm, m_aPopupButtons[BUTTON_CONFIRM].m_aLabel, 0, &ButtonBar) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
			{
				m_Popup = m_aPopupButtons[BUTTON_CONFIRM].m_NextPopup;
				(this->*m_aPopupButtons[BUTTON_CONFIRM].m_pfnCallback)();
			}
		}
		else if(m_Popup == POPUP_CONFIRM)
		{
			CUIRect CancelButton, ConfirmButton;
			ButtonBar.VSplitMid(&CancelButton, &ConfirmButton, GlassPopup ? TClientLiquidGlass::Px(12.0f) : 40.0f);

			static CButtonContainer s_ButtonCancel;
			if(DoButton_Menu(&s_ButtonCancel, m_aPopupButtons[BUTTON_CANCEL].m_aLabel, 0, &CancelButton) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
			{
				m_Popup = m_aPopupButtons[BUTTON_CANCEL].m_NextPopup;
				(this->*m_aPopupButtons[BUTTON_CANCEL].m_pfnCallback)();
			}

			static CButtonContainer s_ButtonConfirm;
			if(GlassPopup)
			{
				if(DoGlassModalPrimaryBtn(&s_ButtonConfirm, m_aPopupButtons[BUTTON_CONFIRM].m_aLabel, ConfirmButton) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
				{
					m_Popup = m_aPopupButtons[BUTTON_CONFIRM].m_NextPopup;
					(this->*m_aPopupButtons[BUTTON_CONFIRM].m_pfnCallback)();
				}
			}
			else if(DoButton_Menu(&s_ButtonConfirm, m_aPopupButtons[BUTTON_CONFIRM].m_aLabel, 0, &ConfirmButton) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
			{
				m_Popup = m_aPopupButtons[BUTTON_CONFIRM].m_NextPopup;
				(this->*m_aPopupButtons[BUTTON_CONFIRM].m_pfnCallback)();
			}
		}
	}
	else if(m_Popup == POPUP_QUIT || m_Popup == POPUP_RESTART)
	{
		CUIRect Yes, No;
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);

		// additional info
		Box.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 20.f, &Box);
		const float WarnFont = GlassPopup ? TClientLiquidGlass::Px(12.5f) : 20.0f;
		if(GameClient()->Editor()->HasUnsavedData())
		{
			str_format(aBuf, sizeof(aBuf), "%s\n\n%s", Localize("There's an unsaved map in the editor, you might want to save it."), Localize("Continue anyway?"));
			Ui()->DoLabel(&Box, aBuf, WarnFont, GlassPopup ? TEXTALIGN_MC : TEXTALIGN_ML, {.m_MaxWidth = Box.w});
		}
		else if(GameClient()->m_TouchControls.HasEditingChanges() || m_MenusIngameTouchControls.UnsavedChanges())
		{
			str_format(aBuf, sizeof(aBuf), "%s\n\n%s", Localize("There's an unsaved change in the touch controls editor, you might want to save it."), Localize("Continue anyway?"));
			Ui()->DoLabel(&Box, aBuf, WarnFont, GlassPopup ? TEXTALIGN_MC : TEXTALIGN_ML, {.m_MaxWidth = Box.w});
		}

		// buttons
		if(GlassPopup)
		{
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
			Part.VSplitMid(&No, &Yes, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Part.VMargin(80.0f, &Part);
			Part.VSplitMid(&No, &Yes);
			Yes.VMargin(20.0f, &Yes);
			No.VMargin(20.0f, &No);
		}

		static CButtonContainer s_ButtonAbort;
		if(DoButton_Menu(&s_ButtonAbort, Localize("No"), 0, &No) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
			m_Popup = POPUP_NONE;

		static CButtonContainer s_ButtonTryAgain;
		bool Confirmed = false;
		if(GlassPopup)
		{
			Confirmed = DoGlassModalPrimaryBtn(&s_ButtonTryAgain, Localize("Yes"), Yes, m_Popup == POPUP_QUIT) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER);
		}
		else
		{
			Confirmed = DoButton_Menu(&s_ButtonTryAgain, Localize("Yes"), 0, &Yes) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER);
		}
		if(Confirmed)
		{
			if(m_Popup == POPUP_RESTART)
			{
				m_Popup = POPUP_NONE;
				Client()->Restart();
			}
			else
			{
				m_Popup = POPUP_NONE;
				Client()->Quit();
			}
		}
	}
	else if(m_Popup == POPUP_PASSWORD)
	{
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.0f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Box, &Part);
		Part.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 100.0f, &Part);

		CUIRect TryAgain, Abort;
		Part.VSplitMid(&Abort, &TryAgain, GlassPopup ? TClientLiquidGlass::Px(12.0f) : 40.0f);

		static CButtonContainer s_ButtonAbort;
		if(DoButton_Menu(&s_ButtonAbort, Localize("Abort"), 0, &Abort) ||
			Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		{
			m_Popup = POPUP_NONE;
		}

		char aAddr[NETADDR_MAXSTRSIZE];
		net_addr_str(&Client()->ServerAddress(), aAddr, sizeof(aAddr), true);

		static CButtonContainer s_ButtonTryAgain;
		const bool TryAgainClicked = GlassPopup
			? (DoGlassModalPrimaryBtn(&s_ButtonTryAgain, Localize("Try again"), TryAgain) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
			: (DoButton_Menu(&s_ButtonTryAgain, Localize("Try again"), 0, &TryAgain) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER));
		if(TryAgainClicked)
		{
			Client()->Connect(aAddr, g_Config.m_Password);
		}

		const float RowGap = GlassPopup ? TClientLiquidGlass::Px(12.0f) : 32.0f;
		const float RowH = GlassPopup ? TClientLiquidGlass::Px(28.0f) : 24.0f;
		const float LabelW = GlassPopup ? TClientLiquidGlass::Px(82.0f) : 100.0f;
		const float FieldGap = GlassPopup ? TClientLiquidGlass::Px(10.0f) : 20.0f;
		const float FieldFont = GlassPopup ? TClientLiquidGlass::Px(12.5f) : 18.0f;
		const float EditFont = GlassPopup ? TClientLiquidGlass::Px(12.0f) : 12.0f;

		Box.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 60.0f, &Box);
		Box.HSplitBottom(RowGap, &Box, nullptr);
		Box.HSplitBottom(RowH, &Box, &Part);

		CUIRect Label, TextBox;
		Part.VSplitLeft(LabelW, &Label, &TextBox);
		TextBox.VSplitLeft(FieldGap, nullptr, &TextBox);
		Ui()->DoLabel(&Label, Localize("Password"), FieldFont, TEXTALIGN_ML);
		Ui()->DoClearableEditBox(&m_PasswordInput, &TextBox, EditFont);

		Box.HSplitBottom(RowGap, &Box, nullptr);
		Box.HSplitBottom(RowH, &Box, &Part);

		CUIRect Address;
		Part.VSplitLeft(LabelW, &Label, &Address);
		Address.VSplitLeft(FieldGap, nullptr, &Address);
		Ui()->DoLabel(&Label, Localize("Address"), FieldFont, TEXTALIGN_ML);
		Ui()->DoLabel(&Address, aAddr, FieldFont, TEXTALIGN_ML, {.m_MaxWidth = Address.w, .m_EllipsisAtEnd = true});

		const CServerBrowser::CServerEntry *pEntry = ServerBrowser()->Find(Client()->ServerAddress());
		if(pEntry != nullptr && pEntry->m_GotInfo)
		{
			const CCommunity *pCommunity = ServerBrowser()->Community(pEntry->m_Info.m_aCommunityId);
			const CCommunityIcon *pIcon = pCommunity == nullptr ? nullptr : m_CommunityIcons.Find(pCommunity->Id());

			Box.HSplitBottom(RowGap, &Box, nullptr);
			Box.HSplitBottom(RowH, &Box, &Part);

			CUIRect Name;
			Part.VSplitLeft(LabelW, &Label, &Name);
			Name.VSplitLeft(FieldGap, nullptr, &Name);
			if(pIcon != nullptr)
			{
				CUIRect Icon;
				static char s_CommunityTooltipButtonId;
				Name.VSplitLeft(2.5f * Name.h, &Icon, &Name);
				m_CommunityIcons.Render(pIcon, Icon, true);
				Ui()->DoButtonLogic(&s_CommunityTooltipButtonId, 0, &Icon, BUTTONFLAG_NONE);
				GameClient()->m_Tooltips.DoToolTip(&s_CommunityTooltipButtonId, &Icon, pCommunity->Name());
			}

			Ui()->DoLabel(&Label, Localize("Name"), FieldFont, TEXTALIGN_ML);
			Ui()->DoLabel(&Name, pEntry->m_Info.m_aName, FieldFont, TEXTALIGN_ML, {.m_MaxWidth = Name.w, .m_EllipsisAtEnd = true});
		}
	}
	else if(m_Popup == POPUP_LANGUAGE)
	{
		CUIRect Button;
		if(!GlassPopup)
			Screen.Margin(150.0f, &Box);
		Box.HSplitTop(GlassPopup ? TClientLiquidGlass::Px(8.0f) : 20.0f, nullptr, &Box);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.0f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Box, &Button);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(14.0f) : 20.0f, &Box, nullptr);
		Box.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 20.0f, &Box);
		const bool Activated = RenderLanguageSelection(Box);
		Button.VMargin(GlassPopup ? TClientLiquidGlass::Px(90.0f) : 120.0f, &Button);

		static CButtonContainer s_Button;
		const bool OkClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_Button, Localize("Ok"), Button)
			: DoButton_Menu(&s_Button, Localize("Ok"), 0, &Button) != 0;
		if(OkClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || Activated)
			m_Popup = POPUP_FIRST_LAUNCH;
	}
	else if(m_Popup == POPUP_RENAME_DEMO)
	{
		CUIRect Label, TextBox, Ok, Abort;

		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);
		if(GlassPopup)
		{
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
			Part.VSplitMid(&Abort, &Ok, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Part.VMargin(80.0f, &Part);
			Part.VSplitMid(&Abort, &Ok);
			Ok.VMargin(20.0f, &Ok);
			Abort.VMargin(20.0f, &Abort);
		}

		static CButtonContainer s_ButtonAbort;
		if(DoButton_Menu(&s_ButtonAbort, Localize("Abort"), 0, &Abort) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
			m_Popup = POPUP_NONE;

		static CButtonContainer s_ButtonOk;
		const bool OkClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_ButtonOk, Localize("Ok"), Ok)
			: DoButton_Menu(&s_ButtonOk, Localize("Ok"), 0, &Ok) != 0;
		if(OkClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			m_Popup = POPUP_NONE;
			// rename demo
			char aBufOld[IO_MAX_PATH_LENGTH];
			str_format(aBufOld, sizeof(aBufOld), "%s/%s", m_aCurrentDemoFolder, m_vpFilteredDemos[m_DemolistSelectedIndex]->m_aFilename);
			char aBufNew[IO_MAX_PATH_LENGTH];
			str_format(aBufNew, sizeof(aBufNew), "%s/%s", m_aCurrentDemoFolder, m_DemoRenameInput.GetString());
			if(!m_vpFilteredDemos[m_DemolistSelectedIndex]->m_IsDir && !str_endswith(aBufNew, ".demo"))
				str_append(aBufNew, ".demo");

			if(str_comp(aBufOld, aBufNew) == 0)
			{
				// Nothing to rename, also same capitalization
			}
			else if(!str_valid_filename(m_DemoRenameInput.GetString()))
			{
				PopupMessage(Localize("Error"), Localize("This name cannot be used for files and folders"), Localize("Ok"), POPUP_RENAME_DEMO);
			}
			else if(str_utf8_comp_nocase(aBufOld, aBufNew) != 0 && // Allow renaming if it only changes capitalization to support case-insensitive filesystems
				Storage()->FileExists(aBufNew, m_vpFilteredDemos[m_DemolistSelectedIndex]->m_StorageType))
			{
				PopupMessage(Localize("Error"), Localize("A demo with this name already exists"), Localize("Ok"), POPUP_RENAME_DEMO);
			}
			else if(Storage()->FolderExists(aBufNew, m_vpFilteredDemos[m_DemolistSelectedIndex]->m_StorageType))
			{
				PopupMessage(Localize("Error"), Localize("A folder with this name already exists"), Localize("Ok"), POPUP_RENAME_DEMO);
			}
			else if(Storage()->RenameFile(aBufOld, aBufNew, m_vpFilteredDemos[m_DemolistSelectedIndex]->m_StorageType))
			{
				str_copy(m_aCurrentDemoSelectionName, m_DemoRenameInput.GetString());
				if(!m_vpFilteredDemos[m_DemolistSelectedIndex]->m_IsDir)
					fs_split_file_extension(m_DemoRenameInput.GetString(), m_aCurrentDemoSelectionName, sizeof(m_aCurrentDemoSelectionName));
				DemolistPopulate();
				DemolistOnUpdate(false);
			}
			else
			{
				PopupMessage(Localize("Error"), m_vpFilteredDemos[m_DemolistSelectedIndex]->m_IsDir ? Localize("Unable to rename the folder") : Localize("Unable to rename the demo"), Localize("Ok"), POPUP_RENAME_DEMO);
			}
		}

		if(GlassPopup)
		{
			Box.VMargin(TClientLiquidGlass::Px(22.0f), &Box);
			Box.HSplitTop(TClientLiquidGlass::Px(14.0f), nullptr, &Box);
			Box.HSplitTop(TClientLiquidGlass::Px(30.0f), &Part, &Box);
			Part.VSplitLeft(TClientLiquidGlass::Px(96.0f), &Label, &TextBox);
			TextBox.VSplitLeft(TClientLiquidGlass::Px(10.0f), nullptr, &TextBox);
			Ui()->DoLabel(&Label, Localize("New name:"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
			Ui()->DoEditBox(&m_DemoRenameInput, &TextBox, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Box.HSplitBottom(60.f, &Box, &Part);
			Box.HSplitBottom(24.f, &Box, &Part);

			Part.VSplitLeft(60.0f, nullptr, &Label);
			Label.VSplitLeft(120.0f, nullptr, &TextBox);
			TextBox.VSplitLeft(20.0f, nullptr, &TextBox);
			TextBox.VSplitRight(60.0f, &TextBox, nullptr);
			Ui()->DoLabel(&Label, Localize("New name:"), 18.0f, TEXTALIGN_ML);
			Ui()->DoEditBox(&m_DemoRenameInput, &TextBox, 12.0f);
		}
	}
#if defined(CONF_VIDEORECORDER)
	else if(m_Popup == POPUP_RENDER_DEMO)
	{
		CUIRect Row, Ok, Abort;
		Box.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 60.0f, &Box);
		Box.HMargin(GlassPopup ? TClientLiquidGlass::Px(12.0f) : 20.0f, &Box);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Box, &Row);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(16.0f) : 40.0f, &Box, nullptr);
		if(GlassPopup)
		{
			Row.VSplitMid(&Abort, &Ok, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Row.VMargin(40.0f, &Row);
			Row.VSplitMid(&Abort, &Ok, 40.0f);
		}

		static CButtonContainer s_ButtonAbort;
		if(DoButton_Menu(&s_ButtonAbort, Localize("Abort"), 0, &Abort) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		{
			m_DemoRenderInput.Clear();
			m_Popup = POPUP_NONE;
		}

		static CButtonContainer s_ButtonOk;
		const bool OkClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_ButtonOk, Localize("Ok"), Ok)
			: DoButton_Menu(&s_ButtonOk, Localize("Ok"), 0, &Ok) != 0;
		if(OkClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			m_Popup = POPUP_NONE;
			// render video
			char aVideoPath[IO_MAX_PATH_LENGTH];
			str_format(aVideoPath, sizeof(aVideoPath), "videos/%s", m_DemoRenderInput.GetString());
			if(!str_endswith(aVideoPath, ".mp4"))
				str_append(aVideoPath, ".mp4");

			if(!str_valid_filename(m_DemoRenderInput.GetString()))
			{
				PopupMessage(Localize("Error"), Localize("This name cannot be used for files and folders"), Localize("Ok"), POPUP_RENDER_DEMO);
			}
			else if(Storage()->FolderExists(aVideoPath, IStorage::TYPE_SAVE))
			{
				PopupMessage(Localize("Error"), Localize("A folder with this name already exists"), Localize("Ok"), POPUP_RENDER_DEMO);
			}
			else if(Storage()->FileExists(aVideoPath, IStorage::TYPE_SAVE))
			{
				char aMessage[128 + IO_MAX_PATH_LENGTH];
				str_format(aMessage, sizeof(aMessage), Localize("File '%s' already exists, do you want to overwrite it?"), m_DemoRenderInput.GetString());
				PopupConfirm(Localize("Replace video"), aMessage, Localize("Yes"), Localize("No"), &CMenus::PopupConfirmDemoReplaceVideo, POPUP_NONE, &CMenus::DefaultButtonCallback, POPUP_RENDER_DEMO);
			}
			else
			{
				PopupConfirmDemoReplaceVideo();
			}
		}

		const float CheckRowH = GlassPopup ? TClientLiquidGlass::Px(24.0f) : 20.0f;
		const float CheckGap = GlassPopup ? TClientLiquidGlass::Px(10.0f) : 10.0f;
		const float ColGap = GlassPopup ? TClientLiquidGlass::Px(14.0f) : 20.0f;
		const float IconSide = GlassPopup ? TClientLiquidGlass::Px(22.0f) : 20.0f;
		const float IconGap = GlassPopup ? TClientLiquidGlass::Px(6.0f) : 5.0f;
		const float TextFont = GlassPopup ? TClientLiquidGlass::Px(12.0f) : 12.8f;

		CUIRect ShowChatCheckbox, UseSoundsCheckbox;
		Box.HSplitBottom(CheckRowH, &Box, &Row);
		Box.HSplitBottom(CheckGap, &Box, nullptr);
		Row.VSplitMid(&ShowChatCheckbox, &UseSoundsCheckbox, ColGap);

		if(DoButton_CheckBox(&g_Config.m_ClVideoShowChat, Localize("Show chat"), g_Config.m_ClVideoShowChat, &ShowChatCheckbox))
			g_Config.m_ClVideoShowChat ^= 1;

		if(DoButton_CheckBox(&g_Config.m_ClVideoSndEnable, Localize("Use sounds"), g_Config.m_ClVideoSndEnable, &UseSoundsCheckbox))
			g_Config.m_ClVideoSndEnable ^= 1;

		CUIRect ShowHudButton;
		Box.HSplitBottom(CheckRowH, &Box, &Row);
		Row.VSplitMid(&Row, &ShowHudButton, ColGap);

		if(DoButton_CheckBox(&g_Config.m_ClVideoShowhud, Localize("Show ingame HUD"), g_Config.m_ClVideoShowhud, &ShowHudButton))
			g_Config.m_ClVideoShowhud ^= 1;

		// slowdown
		CUIRect SlowDownButton;
		Row.VSplitLeft(IconSide, &SlowDownButton, &Row);
		Row.VSplitLeft(IconGap, nullptr, &Row);
		static CButtonContainer s_SlowDownButton;
		if(Ui()->DoButton_FontIcon(&s_SlowDownButton, FontIcon::BACKWARD, 0, &SlowDownButton, BUTTONFLAG_LEFT))
			m_Speed = std::clamp(m_Speed - 1, 0, (int)(std::size(DEMO_SPEEDS) - 1));

		// paused
		CUIRect PausedButton;
		Row.VSplitLeft(IconSide, &PausedButton, &Row);
		Row.VSplitLeft(IconGap, nullptr, &Row);
		static CButtonContainer s_PausedButton;
		if(Ui()->DoButton_FontIcon(&s_PausedButton, FontIcon::PAUSE, 0, &PausedButton, BUTTONFLAG_LEFT))
			m_StartPaused ^= 1;

		// fastforward
		CUIRect FastForwardButton;
		Row.VSplitLeft(IconSide, &FastForwardButton, &Row);
		Row.VSplitLeft(GlassPopup ? TClientLiquidGlass::Px(8.0f) : 8.0f, nullptr, &Row);
		static CButtonContainer s_FastForwardButton;
		if(Ui()->DoButton_FontIcon(&s_FastForwardButton, FontIcon::FORWARD, 0, &FastForwardButton, BUTTONFLAG_LEFT))
			m_Speed = std::clamp(m_Speed + 1, 0, (int)(std::size(DEMO_SPEEDS) - 1));

		// speed meter
		char aBuffer[128];
		const char *pPaused = m_StartPaused ? Localize("(paused)") : "";
		str_format(aBuffer, sizeof(aBuffer), "%s: ×%g %s", Localize("Speed"), DEMO_SPEEDS[m_Speed], pPaused);
		Ui()->DoLabel(&Row, aBuffer, TextFont, TEXTALIGN_ML);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(14.0f) : 16.0f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(28.0f) : 24.0f, &Box, &Row);

		CUIRect Label, TextBox;
		Row.VSplitLeft(GlassPopup ? TClientLiquidGlass::Px(96.0f) : 110.0f, &Label, &TextBox);
		TextBox.VSplitLeft(GlassPopup ? TClientLiquidGlass::Px(10.0f) : 10.0f, nullptr, &TextBox);
		Ui()->DoLabel(&Label, Localize("Video name:"), TextFont, TEXTALIGN_ML);
		Ui()->DoEditBox(&m_DemoRenderInput, &TextBox, TextFont);

		// Warn about disconnect if online
		if(Client()->State() == IClient::STATE_ONLINE)
		{
			Box.HSplitBottom(CheckGap, &Box, nullptr);
			Box.HSplitBottom(CheckRowH, &Box, &Row);
			SLabelProperties LabelProperties;
			LabelProperties.SetColor(ColorRGBA(1.0f, 0.42f, 0.38f, 1.0f));
			Ui()->DoLabel(&Row, Localize("You will be disconnected from the server."), TextFont, TEXTALIGN_MC, LabelProperties);
		}
	}
	else if(m_Popup == POPUP_RENDER_DONE)
	{
		CUIRect Ok, OpenFolder;

		char aFilePath[IO_MAX_PATH_LENGTH];
		char aSaveFolder[IO_MAX_PATH_LENGTH];
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, "videos", aSaveFolder, sizeof(aSaveFolder));
		str_format(aFilePath, sizeof(aFilePath), "%s/%s.mp4", aSaveFolder, m_DemoRenderInput.GetString());

		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);
		if(GlassPopup)
		{
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
			Part.VSplitMid(&OpenFolder, &Ok, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Part.VMargin(80.0f, &Part);
			Part.VSplitMid(&OpenFolder, &Ok);
			Ok.VMargin(20.0f, &Ok);
			OpenFolder.VMargin(20.0f, &OpenFolder);
		}

		static CButtonContainer s_ButtonOpenFolder;
		if(DoButton_Menu(&s_ButtonOpenFolder, Localize("Videos directory"), 0, &OpenFolder))
		{
			Client()->ViewFile(aSaveFolder);
		}

		static CButtonContainer s_ButtonOk;
		const bool OkClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_ButtonOk, Localize("Ok"), Ok)
			: DoButton_Menu(&s_ButtonOk, Localize("Ok"), 0, &Ok) != 0;
		if(OkClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			m_Popup = POPUP_NONE;
			m_DemoRenderInput.Clear();
		}

		if(GlassPopup)
		{
			Box.VMargin(TClientLiquidGlass::Px(22.0f), &Box);
			Box.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &Box);
			Part = Box;
		}
		else
		{
			Box.HSplitBottom(160.f, &Box, &Part);
			Part.VMargin(20.0f, &Part);
		}

		str_format(aBuf, sizeof(aBuf), Localize("Video was saved to '%s'"), aFilePath);

		SLabelProperties MessageProps;
		MessageProps.m_MaxWidth = (int)Part.w;
		if(GlassPopup)
			TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.84f));
		Ui()->DoLabel(&Part, aBuf, GlassPopup ? TClientLiquidGlass::Px(12.5f) : 18.0f, TEXTALIGN_TL, MessageProps);
		if(GlassPopup)
			TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
#endif
	else if(m_Popup == POPUP_FIRST_LAUNCH)
	{
		CUIRect Label, TextBox, Skip, Join;

		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);
		if(GlassPopup)
		{
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
			Part.VSplitMid(&Skip, &Join, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Part.VMargin(80.0f, &Part);
			Part.VSplitMid(&Skip, &Join);
			Skip.VMargin(20.0f, &Skip);
			Join.VMargin(20.0f, &Join);
		}

		static CButtonContainer s_JoinTutorialButton;
		const bool JoinClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_JoinTutorialButton, Localize("Join Tutorial Server"), Join)
			: DoButton_Menu(&s_JoinTutorialButton, Localize("Join Tutorial Server"), 0, &Join) != 0;
		if(JoinClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			Client()->RequestDDNetInfo();
			m_Popup = g_Config.m_BrIndicateFinished ? POPUP_POINTS : POPUP_NONE;
			JoinTutorial();
		}

		static CButtonContainer s_SkipTutorialButton;
		if(DoButton_Menu(&s_SkipTutorialButton, Localize("Skip Tutorial"), 0, &Skip) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		{
			Client()->RequestDDNetInfo();
			m_JoinTutorial.m_Queued = false;
			m_Popup = g_Config.m_BrIndicateFinished ? POPUP_POINTS : POPUP_NONE;
		}

		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(14.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(38.0f) : 36.f, &Box, &Part);

		if(GlassPopup)
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
		else
			Part.VSplitLeft(30.0f, nullptr, &Part);
		str_format(aBuf, sizeof(aBuf), "%s\n(%s)",
			Localize("Show DDNet map finishes in server browser"),
			Localize("transmits your player name to info.ddnet.org"));

		if(DoButton_CheckBox(&g_Config.m_BrIndicateFinished, aBuf, g_Config.m_BrIndicateFinished, &Part))
			g_Config.m_BrIndicateFinished ^= 1;

		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(12.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(28.0f) : 24.f, &Box, &Part);

		if(GlassPopup)
		{
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
			Part.VSplitLeft(TClientLiquidGlass::Px(92.0f), &Label, &TextBox);
			TextBox.VSplitLeft(TClientLiquidGlass::Px(10.0f), nullptr, &TextBox);
		}
		else
		{
			Part.VSplitLeft(60.0f, nullptr, &Label);
			Label.VSplitLeft(100.0f, nullptr, &TextBox);
			TextBox.VSplitLeft(20.0f, nullptr, &TextBox);
			TextBox.VSplitRight(60.0f, &TextBox, nullptr);
		}
		Ui()->DoLabel(&Label, Localize("Nickname"), GlassPopup ? TClientLiquidGlass::Px(12.5f) : 16.0f, TEXTALIGN_ML);
		static CLineInput s_PlayerNameInput(g_Config.m_PlayerName, sizeof(g_Config.m_PlayerName));
		s_PlayerNameInput.SetEmptyText(Client()->PlayerName());
		Ui()->DoEditBox(&s_PlayerNameInput, &TextBox, GlassPopup ? TClientLiquidGlass::Px(12.0f) : 12.0f);
	}
	else if(m_Popup == POPUP_JOIN_TUTORIAL)
	{
		CUIRect ButtonBar, StatusLabel, ProgressLabel, ProgressIndicator;
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.0f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Box, &ButtonBar);
		ButtonBar.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 120.0f, &ButtonBar);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(14.0f) : 20.0f, &StatusLabel, nullptr);
		StatusLabel.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 20.0f, &StatusLabel);
		StatusLabel.HSplitMid(&StatusLabel, &ProgressLabel);
		ProgressLabel.VSplitLeft(GlassPopup ? TClientLiquidGlass::Px(36.0f) : 50.0f, &ProgressIndicator, &ProgressLabel);

		if(m_JoinTutorial.m_Status == CJoinTutorial::EStatus::REFRESHING)
		{
			if(ServerBrowser()->IsGettingServerlist() ||
				Client()->InfoState() == IClient::EInfoState::LOADING)
			{
				// Still refreshing
			}
			else if(ServerBrowser()->IsServerlistError() ||
				Client()->InfoState() == IClient::EInfoState::ERROR)
			{
				m_JoinTutorial.m_Status = CJoinTutorial::EStatus::SERVER_LIST_ERROR;
			}
			else
			{
				const char *pAddr = ServerBrowser()->GetTutorialServer();
				if(pAddr)
				{
					Client()->Connect(pAddr);
				}
				else
				{
					m_JoinTutorial.m_Status = CJoinTutorial::EStatus::NO_TUTORIAL_AVAILABLE;
				}
			}
		}

		const char *pStatusLabel = nullptr;
		switch(m_JoinTutorial.m_Status)
		{
		case CJoinTutorial::EStatus::REFRESHING:
			pStatusLabel = Localize("Getting server list from master server");
			break;
		case CJoinTutorial::EStatus::SERVER_LIST_ERROR:
			pStatusLabel = Localize("Could not get server list from master server");
			break;
		case CJoinTutorial::EStatus::NO_TUTORIAL_AVAILABLE:
			pStatusLabel = Localize("There are no Tutorial servers available");
			break;
		}
		const float TutFont = GlassPopup ? TClientLiquidGlass::Px(13.0f) : 20.0f;
		if(pStatusLabel != nullptr)
		{
			Ui()->DoLabel(&StatusLabel, pStatusLabel, TutFont, TEXTALIGN_ML, {.m_MaxWidth = StatusLabel.w});
		}

		const char *pProgressLabel = nullptr;
		bool ProgressDeterminate = true;
		const float LastStateChangeSeconds = std::chrono::duration_cast<std::chrono::duration<float>>(time_get_nanoseconds() - m_JoinTutorial.m_StateChange).count();
		constexpr float RefreshDelay = 5.0f;

		if(m_JoinTutorial.m_Status == CJoinTutorial::EStatus::REFRESHING)
		{
			pProgressLabel = Localize("Please wait…");
			ProgressDeterminate = false;
		}
		else if(!m_JoinTutorial.m_TryRefresh)
		{
			if(!m_JoinTutorial.m_TriedRefresh)
			{
				m_JoinTutorial.m_TryRefresh = true;
				m_JoinTutorial.m_StateChange = time_get_nanoseconds();
			}
			else if(m_JoinTutorial.m_LocalServerState == CJoinTutorial::ELocalServerState::NOT_TRIED)
			{
				m_JoinTutorial.m_LocalServerState = CJoinTutorial::ELocalServerState::TRY;
				m_JoinTutorial.m_StateChange = time_get_nanoseconds();
			}
		}

		if(m_JoinTutorial.m_TryRefresh)
		{
			if(LastStateChangeSeconds >= RefreshDelay)
			{
				// Activate internet tab before joining tutorial to make sure the server info
				// for the tutorial servers is available.
				GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_INTERNET);
				GameClient()->m_Menus.RefreshBrowserTab(true);
				m_JoinTutorial.m_Status = CJoinTutorial::EStatus::REFRESHING;
				m_JoinTutorial.m_TryRefresh = false;
				m_JoinTutorial.m_TriedRefresh = true;
				m_JoinTutorial.m_StateChange = time_get_nanoseconds();
			}
			else
			{
				pProgressLabel = Localize("Retrying…");
			}
		}

		const auto &&ShowFinalErrorMessage = [&]() {
			PopupMessage(Localize("Error joining Tutorial server"), Localize("Could not find a Tutorial server. Check your internet connection."), Localize("Ok"));
		};
		const auto &&RunServer = [&]() {
			char aMotd[256];
			str_copy(aMotd, "sv_motd \"");
			char *pDst = aMotd + str_length(aMotd);
			str_escape(&pDst, Localize("You're playing on a local server because no online Tutorial server could be found.\n\nYour record will only be saved locally."), aMotd + sizeof(aMotd) - 1);
			str_append(aMotd, "\"");
			if(GameClient()->m_LocalServer.RunServer({"sv_register 0", "sv_map Tutorial", aMotd}))
			{
				m_JoinTutorial.m_LocalServerState = CJoinTutorial::ELocalServerState::WAITING_START;
				m_JoinTutorial.m_StateChange = time_get_nanoseconds();
			}
			else
			{
				ShowFinalErrorMessage();
			}
		};
		if(m_JoinTutorial.m_LocalServerState == CJoinTutorial::ELocalServerState::TRY)
		{
			if(LastStateChangeSeconds >= RefreshDelay)
			{
				if(GameClient()->m_LocalServer.IsServerRunning())
				{
					GameClient()->m_LocalServer.KillServer();
					m_JoinTutorial.m_LocalServerState = CJoinTutorial::ELocalServerState::WAITING_STOP;
					m_JoinTutorial.m_StateChange = time_get_nanoseconds();
				}
				else
				{
					RunServer();
				}
			}
			else
			{
				pProgressLabel = Localize("Could not find online Tutorial server.\nStarting and connecting to local server…");
			}
		}
		else if(m_JoinTutorial.m_LocalServerState == CJoinTutorial::ELocalServerState::WAITING_STOP)
		{
			if(LastStateChangeSeconds >= 5.0f)
			{
				ShowFinalErrorMessage();
			}
			else
			{
				if(!GameClient()->m_LocalServer.IsServerRunning())
				{
					RunServer();
				}

				pProgressLabel = Localize("Waiting for local server to stop…");
				ProgressDeterminate = false;
			}
		}
		else if(m_JoinTutorial.m_LocalServerState == CJoinTutorial::ELocalServerState::WAITING_START)
		{
			if(LastStateChangeSeconds >= 5.0f)
			{
				ShowFinalErrorMessage();
			}
			else
			{
				if(LastStateChangeSeconds >= 2.0f &&
					GameClient()->m_LocalServer.IsServerRunning())
				{
					Client()->Connect("localhost");
				}

				pProgressLabel = Localize("Waiting for local server to start…");
				ProgressDeterminate = false;
			}
		}

		if(pProgressLabel != nullptr)
		{
			Ui()->RenderProgressSpinner(ProgressIndicator.Center(), GlassPopup ? TClientLiquidGlass::Px(10.0f) : 12.0f, {.m_Progress = ProgressDeterminate ? (LastStateChangeSeconds / RefreshDelay) : -1.0f});
			Ui()->DoLabel(&ProgressLabel, pProgressLabel, TutFont, TEXTALIGN_ML, {.m_MaxWidth = ProgressLabel.w});
		}

		static CButtonContainer s_Button;
		if(DoButton_Menu(&s_Button, Localize("Cancel"), 0, &ButtonBar) ||
			Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) ||
			Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			m_Popup = POPUP_NONE;
		}
	}
	else if(m_Popup == POPUP_POINTS)
	{
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.0f, &Box, nullptr);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Box, &Part);
		Part.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 120.0f, &Part);

		if(Client()->InfoState() == IClient::EInfoState::SUCCESS && Client()->Points() > 50)
		{
			CUIRect Yes, No;
			Part.VSplitMid(&No, &Yes, GlassPopup ? TClientLiquidGlass::Px(12.0f) : 40.0f);
			static CButtonContainer s_ButtonNo;
			if(DoButton_Menu(&s_ButtonNo, Localize("No"), 0, &No) ||
				Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
			{
				m_Popup = POPUP_FIRST_LAUNCH;
			}

			static CButtonContainer s_ButtonYes;
			const bool YesClicked = GlassPopup
				? DoGlassModalPrimaryBtn(&s_ButtonYes, Localize("Yes"), Yes)
				: DoButton_Menu(&s_ButtonYes, Localize("Yes"), 0, &Yes) != 0;
			if(YesClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
			{
				m_Popup = POPUP_NONE;
			}
		}
		else
		{
			static CButtonContainer s_Button;
			if(DoButton_Menu(&s_Button, Localize("Cancel"), 0, &Part) ||
				Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) ||
				Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) ||
				Client()->InfoState() == IClient::EInfoState::SUCCESS)
			{
				m_Popup = POPUP_NONE;
			}
			if(Client()->InfoState() == IClient::EInfoState::ERROR)
			{
				PopupMessage(Localize("Error checking player name"), Localize("Could not check for existing player with your name. Check your internet connection."), Localize("Ok"));
			}
		}
	}
	else if(m_Popup == POPUP_WARNING)
	{
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);
		Part.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 120.0f, &Part);

		static CButtonContainer s_Button;
		const bool AckClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_Button, pButtonText, Part, true)
			: DoButton_Menu(&s_Button, pButtonText, 0, &Part) != 0;
		if(AckClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || (m_PopupWarningDuration > 0s && time_get_nanoseconds() - m_PopupWarningLastTime >= m_PopupWarningDuration))
		{
			m_Popup = POPUP_NONE;
			SetActive(false);
		}
	}
	else if(m_Popup == POPUP_SAVE_SKIN)
	{
		CUIRect Label, TextBox, Yes, No;

		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);
		if(GlassPopup)
		{
			Part.VMargin(TClientLiquidGlass::Px(22.0f), &Part);
			Part.VSplitMid(&No, &Yes, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Part.VMargin(80.0f, &Part);
			Part.VSplitMid(&No, &Yes);
			Yes.VMargin(20.0f, &Yes);
			No.VMargin(20.0f, &No);
		}

		static CButtonContainer s_ButtonNo;
		if(DoButton_Menu(&s_ButtonNo, Localize("No"), 0, &No) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
			m_Popup = POPUP_NONE;

		static CButtonContainer s_ButtonYes;
		const bool YesClicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_ButtonYes, Localize("Yes"), Yes, false, m_SkinNameInput.IsEmpty())
			: DoButton_Menu(&s_ButtonYes, Localize("Yes"), m_SkinNameInput.IsEmpty() ? 1 : 0, &Yes) != 0;
		if(YesClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			if(!str_valid_filename(m_SkinNameInput.GetString()))
			{
				PopupMessage(Localize("Error"), Localize("This name cannot be used for files and folders"), Localize("Ok"), POPUP_SAVE_SKIN);
			}
			else if(CSkins7::IsSpecialSkin(m_SkinNameInput.GetString()))
			{
				PopupMessage(Localize("Error"), Localize("Unable to save the skin with a reserved name"), Localize("Ok"), POPUP_SAVE_SKIN);
			}
			else if(!GameClient()->m_Skins7.SaveSkinfile(m_SkinNameInput.GetString(), m_Dummy))
			{
				PopupMessage(Localize("Error"), Localize("Unable to save the skin"), Localize("Ok"), POPUP_SAVE_SKIN);
			}
			else
			{
				m_Popup = POPUP_NONE;
				m_SkinList7LastRefreshTime = std::nullopt;
			}
		}

		if(GlassPopup)
		{
			Box.VMargin(TClientLiquidGlass::Px(22.0f), &Box);
			Box.HSplitTop(TClientLiquidGlass::Px(10.0f), nullptr, &Box);
			Box.HSplitTop(TClientLiquidGlass::Px(30.0f), &Part, &Box);
			Part.VSplitLeft(TClientLiquidGlass::Px(76.0f), &Label, &TextBox);
			TextBox.VSplitLeft(TClientLiquidGlass::Px(10.0f), nullptr, &TextBox);
			Ui()->DoLabel(&Label, Localize("Name"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
			Ui()->DoClearableEditBox(&m_SkinNameInput, &TextBox, TClientLiquidGlass::Px(12.0f));
		}
		else
		{
			Box.HSplitBottom(60.f, &Box, &Part);
			Box.HSplitBottom(24.f, &Box, &Part);

			Part.VMargin(60.0f, &Label);
			Label.VSplitLeft(100.0f, &Label, &TextBox);
			TextBox.VSplitLeft(20.0f, nullptr, &TextBox);
			Ui()->DoLabel(&Label, Localize("Name"), 18.0f, TEXTALIGN_ML);
			Ui()->DoClearableEditBox(&m_SkinNameInput, &TextBox, 12.0f);
		}
	}
	else
	{
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(18.0f) : 20.f, &Box, &Part);
		Box.HSplitBottom(GlassPopup ? TClientLiquidGlass::Px(34.0f) : 24.f, &Box, &Part);
		Part.VMargin(GlassPopup ? TClientLiquidGlass::Px(22.0f) : 120.0f, &Part);

		static CButtonContainer s_Button;
		const bool Clicked = GlassPopup
			? DoGlassModalPrimaryBtn(&s_Button, pButtonText, Part, m_Popup == POPUP_DISCONNECTED && Client()->ReconnectTime() > 0)
			: DoButton_Menu(&s_Button, pButtonText, 0, &Part) != 0;
		if(Clicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
		{
			if(m_Popup == POPUP_DISCONNECTED && Client()->ReconnectTime() > 0)
				Client()->SetReconnectTime(0);
			m_Popup = POPUP_NONE;
		}
	}

	if(m_Popup == POPUP_NONE)
		Ui()->SetActiveItem(nullptr);
}

void CMenus::RenderPopupConnecting(CUIRect Screen)
{
	const bool GlassConn = TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float FontSize = GlassConn ? TClientLiquidGlass::Px(13.0f) : 20.0f;

	CUIRect Box, Label;
	if(GlassConn)
	{
		const float W = std::min(TClientLiquidGlass::Px(420.0f), Screen.w - TClientLiquidGlass::Px(32.0f));
		const float H = std::min(TClientLiquidGlass::Px(206.0f), Screen.h - TClientLiquidGlass::Px(32.0f));
		Box = {Screen.x + (Screen.w - W) * 0.5f, Screen.y + (Screen.h - H) * 0.5f, W, H};
		TClientLiquidGlass::DrawSurface(Graphics(), Box, TClientLiquidGlass::ESurface::POPOVER, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(24.0f));
		Box.Margin(TClientLiquidGlass::Px(20.0f), &Box);
	}
	else
	{
		Screen.Margin(150.0f, &Box);
		Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 15.0f);
		Box.Margin(20.0f, &Box);
	}

	Box.HSplitTop(GlassConn ? TClientLiquidGlass::Px(24.0f) : 24.0f, &Label, &Box);
	Ui()->DoLabel(&Label, Localize("Connecting to"), GlassConn ? TClientLiquidGlass::Px(18.0f) : 24.0f, TEXTALIGN_MC);

	Box.HSplitTop(GlassConn ? TClientLiquidGlass::Px(10.0f) : 20.0f, nullptr, &Box);
	Box.HSplitTop(GlassConn ? TClientLiquidGlass::Px(20.0f) : 24.0f, &Label, &Box);
	SLabelProperties Props;
	Props.m_MaxWidth = Label.w;
	Props.m_EllipsisAtEnd = true;
	if(GlassConn)
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.80f));
	Ui()->DoLabel(&Label, Client()->ConnectAddressString(), FontSize, TEXTALIGN_MC, Props);
	if(GlassConn)
		TextRender()->TextColor(TextRender()->DefaultTextColor());

	if(time_get() - Client()->StateStartTime() > time_freq())
	{
		const char *pConnectivityLabel = "";
		switch(Client()->UdpConnectivity(Client()->ConnectNetTypes()))
		{
		case IClient::CONNECTIVITY_UNKNOWN:
			break;
		case IClient::CONNECTIVITY_CHECKING:
			pConnectivityLabel = Localize("Trying to determine UDP connectivity…");
			break;
		case IClient::CONNECTIVITY_UNREACHABLE:
			pConnectivityLabel = Localize("UDP seems to be filtered.");
			break;
		case IClient::CONNECTIVITY_DIFFERING_UDP_TCP_IP_ADDRESSES:
			pConnectivityLabel = Localize("UDP and TCP IP addresses seem to be different. Try disabling VPN, proxy or network accelerators.");
			break;
		case IClient::CONNECTIVITY_REACHABLE:
			pConnectivityLabel = Localize("No answer from server yet.");
			break;
		}
		if(pConnectivityLabel[0] != '\0')
		{
			Box.HSplitTop(GlassConn ? TClientLiquidGlass::Px(12.0f) : 20.0f, nullptr, &Box);
			Box.HSplitTop(GlassConn ? TClientLiquidGlass::Px(34.0f) : 24.0f, &Label, &Box);
			SLabelProperties ConnectivityLabelProps;
			ConnectivityLabelProps.m_MaxWidth = Label.w;
			if(TextRender()->TextWidth(FontSize, pConnectivityLabel) > Label.w)
				Ui()->DoLabel(&Label, pConnectivityLabel, FontSize, TEXTALIGN_ML, ConnectivityLabelProps);
			else
				Ui()->DoLabel(&Label, pConnectivityLabel, FontSize, TEXTALIGN_MC);
		}
	}

	CUIRect Button;
	Box.HSplitBottom(GlassConn ? TClientLiquidGlass::Px(32.0f) : 24.0f, &Box, &Button);
	const float ConnBtnMargin = GlassConn ? std::min(TClientLiquidGlass::Px(90.0f), std::max(0.0f, (Button.w - TClientLiquidGlass::Px(132.0f)) * 0.5f)) : 100.0f;
	Button.VMargin(ConnBtnMargin, &Button);

	static CButtonContainer s_Button;
	if(DoButton_Menu(&s_Button, Localize("Abort"), 0, &Button) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
	{
		Client()->Disconnect();
		Ui()->SetActiveItem(nullptr);
		RefreshBrowserTab(true);
	}
}

void CMenus::RenderPopupLoading(CUIRect Screen)
{
	char aTitle[256];
	char aLabel1[128];
	char aLabel2[128];
	if(Client()->MapDownloadTotalsize() > 0)
	{
		const int64_t Now = time_get();
		if(Now - m_DownloadLastCheckTime >= time_freq())
		{
			if(m_DownloadLastCheckSize > Client()->MapDownloadAmount())
			{
				// map downloaded restarted
				m_DownloadLastCheckSize = 0;
			}

			// update download speed
			const float Diff = (Client()->MapDownloadAmount() - m_DownloadLastCheckSize) / ((int)((Now - m_DownloadLastCheckTime) / time_freq()));
			const float StartDiff = m_DownloadLastCheckSize - 0.0f;
			if(StartDiff + Diff > 0.0f)
				m_DownloadSpeed = (Diff / (StartDiff + Diff)) * (Diff / 1.0f) + (StartDiff / (Diff + StartDiff)) * m_DownloadSpeed;
			else
				m_DownloadSpeed = 0.0f;
			m_DownloadLastCheckTime = Now;
			m_DownloadLastCheckSize = Client()->MapDownloadAmount();
		}

		str_format(aTitle, sizeof(aTitle), "%s: %s", Localize("Downloading map"), Client()->MapDownloadName());

		str_format(aLabel1, sizeof(aLabel1), Localize("%d/%d KiB (%.1f KiB/s)"), Client()->MapDownloadAmount() / 1024, Client()->MapDownloadTotalsize() / 1024, m_DownloadSpeed / 1024.0f);

		const int SecondsLeft = std::max(1, m_DownloadSpeed > 0.0f ? static_cast<int>((Client()->MapDownloadTotalsize() - Client()->MapDownloadAmount()) / m_DownloadSpeed) : 1);
		const int MinutesLeft = SecondsLeft / 60;
		if(MinutesLeft > 0)
		{
			str_format(aLabel2, sizeof(aLabel2), MinutesLeft == 1 ? Localize("%i minute left") : Localize("%i minutes left"), MinutesLeft);
		}
		else
		{
			str_format(aLabel2, sizeof(aLabel2), SecondsLeft == 1 ? Localize("%i second left") : Localize("%i seconds left"), SecondsLeft);
		}
	}
	else
	{
		str_copy(aTitle, Localize("Connected"));
		switch(Client()->LoadingStateDetail())
		{
		case IClient::LOADING_STATE_DETAIL_INITIAL:
			str_copy(aLabel1, Localize("Getting game info"));
			break;
		case IClient::LOADING_STATE_DETAIL_LOADING_MAP:
			str_copy(aLabel1, Localize("Loading map file from storage"));
			break;
		case IClient::LOADING_STATE_DETAIL_LOADING_DEMO:
			str_copy(aLabel1, Localize("Loading demo file from storage"));
			break;
		case IClient::LOADING_STATE_DETAIL_SENDING_READY:
			str_copy(aLabel1, Localize("Requesting to join the game"));
			break;
		case IClient::LOADING_STATE_DETAIL_GETTING_READY:
			str_copy(aLabel1, Localize("Sending initial client info"));
			break;
		default:
			dbg_assert_failed("Invalid loading state %d for RenderPopupLoading", static_cast<int>(Client()->LoadingStateDetail()));
		}
		aLabel2[0] = '\0';
	}

	const bool GlassLoad = TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const float FontSize = GlassLoad ? TClientLiquidGlass::Px(13.0f) : 20.0f;

	CUIRect Box, Label;
	if(GlassLoad)
	{
		const float W = std::min(TClientLiquidGlass::Px(420.0f), Screen.w - TClientLiquidGlass::Px(32.0f));
		const float H = std::min(TClientLiquidGlass::Px(Client()->MapDownloadTotalsize() > 0 ? 236.0f : 206.0f), Screen.h - TClientLiquidGlass::Px(32.0f));
		Box = {Screen.x + (Screen.w - W) * 0.5f, Screen.y + (Screen.h - H) * 0.5f, W, H};
		TClientLiquidGlass::DrawSurface(Graphics(), Box, TClientLiquidGlass::ESurface::POPOVER, IGraphics::CORNER_ALL, TClientLiquidGlass::Px(24.0f));
		Box.Margin(TClientLiquidGlass::Px(20.0f), &Box);
	}
	else
	{
		Screen.Margin(150.0f, &Box);
		Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 15.0f);
		Box.Margin(20.0f, &Box);
	}

	Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(24.0f) : 24.0f, &Label, &Box);
	Ui()->DoLabel(&Label, aTitle, GlassLoad ? TClientLiquidGlass::Px(18.0f) : 24.0f, TEXTALIGN_MC);

	Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(10.0f) : 20.0f, nullptr, &Box);
	Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(20.0f) : 24.0f, &Label, &Box);
	if(GlassLoad)
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.80f));
	Ui()->DoLabel(&Label, aLabel1, FontSize, TEXTALIGN_MC);
	if(GlassLoad)
		TextRender()->TextColor(TextRender()->DefaultTextColor());

	if(aLabel2[0] != '\0')
	{
		Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(10.0f) : 20.0f, nullptr, &Box);
		Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(22.0f) : 24.0f, &Label, &Box);
		SLabelProperties ExtraTextProps;
		ExtraTextProps.m_MaxWidth = Label.w;
		if(TextRender()->TextWidth(FontSize, aLabel2) > Label.w)
			Ui()->DoLabel(&Label, aLabel2, FontSize, TEXTALIGN_ML, ExtraTextProps);
		else
			Ui()->DoLabel(&Label, aLabel2, FontSize, TEXTALIGN_MC);
	}

	if(Client()->MapDownloadTotalsize() > 0)
	{
		CUIRect ProgressBar;
		Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(12.0f) : 20.0f, nullptr, &Box);
		Box.HSplitTop(GlassLoad ? TClientLiquidGlass::Px(16.0f) : 24.0f, &ProgressBar, &Box);
		ProgressBar.VMargin(GlassLoad ? TClientLiquidGlass::Px(16.0f) : 20.0f, &ProgressBar);
		Ui()->RenderProgressBar(ProgressBar, Client()->MapDownloadAmount() / (float)Client()->MapDownloadTotalsize());
	}

	CUIRect Button;
	Box.HSplitBottom(GlassLoad ? TClientLiquidGlass::Px(32.0f) : 24.0f, &Box, &Button);
	const float LoadBtnMargin = GlassLoad ? std::min(TClientLiquidGlass::Px(90.0f), std::max(0.0f, (Button.w - TClientLiquidGlass::Px(132.0f)) * 0.5f)) : 100.0f;
	Button.VMargin(LoadBtnMargin, &Button);

	static CButtonContainer s_Button;
	if(DoButton_Menu(&s_Button, Localize("Abort"), 0, &Button) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
	{
		Client()->Disconnect();
		Ui()->SetActiveItem(nullptr);
		RefreshBrowserTab(true);
	}
}

#if defined(CONF_VIDEORECORDER)
void CMenus::PopupConfirmDemoReplaceVideo()
{
	char aBuf[IO_MAX_PATH_LENGTH];
	str_format(aBuf, sizeof(aBuf), "%s/%s.demo", m_aCurrentDemoFolder, m_aCurrentDemoSelectionName);
	char aVideoName[IO_MAX_PATH_LENGTH];
	str_copy(aVideoName, m_DemoRenderInput.GetString());
	const char *pError = Client()->DemoPlayer_Render(aBuf, m_DemolistStorageType, aVideoName, m_Speed, m_StartPaused);
	m_Speed = DEMO_SPEED_INDEX_DEFAULT;
	m_StartPaused = false;
	m_LastPauseChange = -1.0f;
	m_LastSpeedChange = -1.0f;
	if(pError)
	{
		m_DemoRenderInput.Clear();
		PopupMessage(Localize("Error loading demo"), pError, Localize("Ok"));
	}
}
#endif

void CMenus::SetActive(bool Active)
{
	if(Active != m_MenuActive)
	{
		Ui()->SetHotItem(nullptr);
		Ui()->SetActiveItem(nullptr);
	}
	m_MenuActive = Active;
	if(!m_MenuActive)
	{
		if(m_NeedSendinfo)
		{
			GameClient()->SendInfo(false);
			m_NeedSendinfo = false;
		}

		if(m_NeedSendDummyinfo)
		{
			GameClient()->SendDummyInfo(false);
			m_NeedSendDummyinfo = false;
		}

		if(Client()->State() == IClient::STATE_ONLINE)
		{
			GameClient()->OnRelease();
		}
	}
	else if(Client()->State() == IClient::STATE_DEMOPLAYBACK)
	{
		GameClient()->OnRelease();
	}
}

void CMenus::OnShutdown()
{
	m_CommunityIcons.Shutdown();
}

bool CMenus::OnCursorMove(float x, float y, IInput::ECursorType CursorType)
{
	if(!m_MenuActive)
		return false;

	Ui()->ConvertMouseMove(&x, &y, CursorType);
	Ui()->OnCursorMove(x, y);

	return true;
}

bool CMenus::OnInput(const IInput::CEvent &Event)
{
	// Escape key is always handled to activate/deactivate menu
	if((Event.m_Flags & IInput::FLAG_PRESS && Event.m_Key == KEY_ESCAPE) || IsActive())
	{
		Ui()->OnInput(Event);
		return true;
	}
	return false;
}

void CMenus::OnStateChange(int NewState, int OldState)
{
	// reset active item
	Ui()->SetActiveItem(nullptr);

	if(OldState == IClient::STATE_ONLINE || OldState == IClient::STATE_OFFLINE)
		TextRender()->DeleteTextContainer(m_MotdTextContainerIndex);

	if(NewState == IClient::STATE_OFFLINE)
	{
		if(OldState >= IClient::STATE_ONLINE && NewState < IClient::STATE_QUITTING)
			UpdateMusicState();
		m_Popup = POPUP_NONE;
		if(Client()->ErrorString() && Client()->ErrorString()[0] != 0)
		{
			if(str_find(Client()->ErrorString(), "password"))
			{
				m_Popup = POPUP_PASSWORD;
				m_PasswordInput.SelectAll();
				Ui()->SetActiveItem(&m_PasswordInput);
			}
			else
			{
				m_Popup = POPUP_DISCONNECTED;
			}
		}
	}
	else if(NewState == IClient::STATE_LOADING)
	{
		m_DownloadLastCheckTime = time_get();
		m_DownloadLastCheckSize = 0;
		m_DownloadSpeed = 0.0f;
	}
	else if(NewState == IClient::STATE_ONLINE || NewState == IClient::STATE_DEMOPLAYBACK)
	{
		if(m_Popup != POPUP_WARNING)
		{
			m_Popup = POPUP_NONE;
			SetActive(false);
		}
	}
}

void CMenus::OnWindowResize()
{
	TextRender()->DeleteTextContainer(m_MotdTextContainerIndex);
}

extern bool g_TClientResetIngameQuickSettings;

void CMenus::OnRender()
{
	const bool SearchSettingsIngame = Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK;
	if(!IsActive() || (!SearchSettingsIngame && m_ShowStart) || (SearchSettingsIngame ? m_GamePage : m_MenuPage) != PAGE_SETTINGS)
		CancelSettingsSearchReveal();
	if(!IsActive() || Client()->State() != IClient::STATE_ONLINE || m_GamePage != PAGE_SETTINGS)
		g_TClientResetIngameQuickSettings = true;

	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		SetActive(true);

	if(Client()->State() == IClient::STATE_ONLINE && GameClient()->m_ServerMode == CGameClient::SERVERMODE_PUREMOD)
	{
		Client()->Disconnect();
		SetActive(true);
		PopupMessage(Localize("Disconnected"), Localize("The server is running a non-standard tuning on a pure game type."), Localize("Ok"));
	}

	if(!IsActive())
	{
		if(Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		{
			SetActive(true);
		}
		else if(Client()->State() != IClient::STATE_DEMOPLAYBACK)
		{
			Ui()->ClearHotkeys();
			return;
		}
	}

	Ui()->StartCheck();
	UpdateColors();

	Ui()->Update();

	const bool OutgameGlass = TClientLiquidGlass::IsActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const bool LiquidGlassFrame = OutgameGlass || TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
		TClientLiquidGlass::SetFrameActive(LiquidGlassFrame);
		TClientLiquidGlass::SetFrameAspect(Graphics()->ScreenAspect(), OutgameGlass);
		if(LiquidGlassFrame)
			TClientLiquidGlass::SetFrameMousePos(Ui()->MousePos());

	if(IsActive())
		Ui()->DoBackButton();

	Render();

	if(IsActive())
	{
		Ui()->RenderBackButton();
		RenderTools()->RenderCursor(Ui()->MousePos(), 24.0f);
	}

	TClientLiquidGlass::SetFrameActive(false);

	// render debug information
	if(g_Config.m_Debug)
		Ui()->DebugRender(2.0f, Ui()->Screen()->h - 12.0f);

	if(Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		SetActive(false);

	Ui()->FinishCheck();
	Ui()->ClearHotkeys();
}

void CMenus::UpdateColors()
{
	ms_GuiColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_UiColor, true));

	ms_ColorTabbarInactiveOutgame = ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f);
	ms_ColorTabbarActiveOutgame = ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f);
	ms_ColorTabbarHoverOutgame = ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f);

	const float ColorIngameScaleI = 0.5f;
	const float ColorIngameScaleA = 0.2f;

	ms_ColorTabbarInactiveIngame = ColorRGBA(
		ms_GuiColor.r * ColorIngameScaleI,
		ms_GuiColor.g * ColorIngameScaleI,
		ms_GuiColor.b * ColorIngameScaleI,
		ms_GuiColor.a * 0.8f);

	ms_ColorTabbarActiveIngame = ColorRGBA(
		ms_GuiColor.r * ColorIngameScaleA,
		ms_GuiColor.g * ColorIngameScaleA,
		ms_GuiColor.b * ColorIngameScaleA,
		ms_GuiColor.a);

	ms_ColorTabbarHoverIngame = ColorRGBA(1.0f, 1.0f, 1.0f, 0.75f);
}

void CMenus::RenderBackground()
{
	const float ScreenHeight = 300.0f;
	const float ScreenWidth = ScreenHeight * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(ScreenWidth, ScreenHeight);

	// render background color
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();
	Graphics()->SetColor(ms_GuiColor.WithAlpha(1.0f));
	const IGraphics::CQuadItem BackgroundQuadItem = IGraphics::CQuadItem(0, 0, ScreenWidth, ScreenHeight);
	Graphics()->QuadsDrawTL(&BackgroundQuadItem, 1);
	Graphics()->QuadsEnd();

	// render the tiles
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();
	Graphics()->SetColor(0.0f, 0.0f, 0.0f, 0.045f);
	const float Size = 15.0f;
	const float OffsetTime = std::fmod(Client()->GlobalTime() * 0.15f, 2.0f);
	IGraphics::CQuadItem aCheckerItems[64];
	size_t NumCheckerItems = 0;
	const int NumItemsWidth = std::ceil(ScreenWidth / Size);
	const int NumItemsHeight = std::ceil(ScreenHeight / Size);
	for(int y = -2; y < NumItemsHeight; y++)
	{
		for(int x = 0; x < NumItemsWidth + 4; x += 2)
		{
			aCheckerItems[NumCheckerItems] = IGraphics::CQuadItem((x - 2 * OffsetTime + (y & 1)) * Size, (y + OffsetTime) * Size, Size, Size);
			NumCheckerItems++;
			if(NumCheckerItems == std::size(aCheckerItems))
			{
				Graphics()->QuadsDrawTL(aCheckerItems, NumCheckerItems);
				NumCheckerItems = 0;
			}
		}
	}
	if(NumCheckerItems != 0)
		Graphics()->QuadsDrawTL(aCheckerItems, NumCheckerItems);
	Graphics()->QuadsEnd();

	// render border fade
	Graphics()->TextureSet(m_TextureBlob);
	Graphics()->QuadsBegin();
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	const IGraphics::CQuadItem BlobQuadItem = IGraphics::CQuadItem(-100, -100, ScreenWidth + 200, ScreenHeight + 200);
	Graphics()->QuadsDrawTL(&BlobQuadItem, 1);
	Graphics()->QuadsEnd();

	// restore screen
	Ui()->MapScreen();
}

int CMenus::DoButton_CheckBox_Tristate(const void *pId, const char *pText, TRISTATE Checked, const CUIRect *pRect)
{
	switch(Checked)
	{
	case TRISTATE::NONE:
		return DoButton_CheckBox_Common(pId, pText, "", pRect, BUTTONFLAG_LEFT);
	case TRISTATE::SOME:
		return DoButton_CheckBox_Common(pId, pText, "O", pRect, BUTTONFLAG_LEFT);
	case TRISTATE::ALL:
		return DoButton_CheckBox_Common(pId, pText, "X", pRect, BUTTONFLAG_LEFT);
	default:
		dbg_assert_failed("Invalid tristate. Checked: %d", static_cast<int>(Checked));
	}
}

int CMenus::MenuImageScan(const char *pName, int IsDir, int DirType, void *pUser)
{
	const char *pExtension = ".png";
	CMenuImage MenuImage;
	CMenus *pSelf = static_cast<CMenus *>(pUser);
	if(IsDir || !str_endswith(pName, pExtension) || str_length(pName) - str_length(pExtension) >= (int)sizeof(MenuImage.m_aName))
		return 0;

	char aPath[IO_MAX_PATH_LENGTH];
	str_format(aPath, sizeof(aPath), "menuimages/%s", pName);

	CImageInfo Info;
	if(!pSelf->Graphics()->LoadPng(Info, aPath, DirType))
	{
		log_error("menus", "Failed to load menu image from '%s'", aPath);
		return 0;
	}
	if(Info.m_Format != CImageInfo::FORMAT_RGBA)
	{
		Info.Free();
		log_error("menus", "Failed to load menu image from '%s': must be an RGBA image", aPath);
		return 0;
	}

	MenuImage.m_OrgTexture = pSelf->Graphics()->LoadTextureRaw(Info, 0, aPath);

	ConvertToGrayscale(Info);
	MenuImage.m_GreyTexture = pSelf->Graphics()->LoadTextureRawMove(Info, 0, aPath);

	str_truncate(MenuImage.m_aName, sizeof(MenuImage.m_aName), pName, str_length(pName) - str_length(pExtension));
	pSelf->m_vMenuImages.push_back(MenuImage);

	pSelf->RenderLoading(Localize("Loading DDNet Client"), Localize("Loading menu images"), 0);

	return 0;
}

const CMenus::CMenuImage *CMenus::FindMenuImage(const char *pName)
{
	for(auto &Image : m_vMenuImages)
		if(str_comp(Image.m_aName, pName) == 0)
			return &Image;
	return nullptr;
}

void CMenus::SetMenuPage(int NewPage)
{
	const int OldPage = m_MenuPage;
	m_MenuPage = NewPage;
	if(NewPage >= PAGE_INTERNET && NewPage <= PAGE_FAVORITE_COMMUNITY_5)
	{
		g_Config.m_UiPage = NewPage;
		bool ForceRefresh = false;
		if(m_ForceRefreshLanPage && NewPage == PAGE_LAN)
		{
			ForceRefresh = true;
			m_ForceRefreshLanPage = false;
		}
		if(OldPage != NewPage || ForceRefresh)
		{
			RefreshBrowserTab(ForceRefresh);
		}
	}
}

void CMenus::RefreshBrowserTab(bool Force)
{
	if(g_Config.m_UiPage == PAGE_INTERNET)
	{
		if(Force || ServerBrowser()->GetCurrentType() != IServerBrowser::TYPE_INTERNET)
		{
			if(Force || ServerBrowser()->GetCurrentType() == IServerBrowser::TYPE_LAN)
			{
				Client()->RequestDDNetInfo();
			}
			ServerBrowser()->Refresh(IServerBrowser::TYPE_INTERNET);
			UpdateCommunityCache(true);
		}
	}
	else if(g_Config.m_UiPage == PAGE_LAN)
	{
		if(Force || ServerBrowser()->GetCurrentType() != IServerBrowser::TYPE_LAN)
		{
			ServerBrowser()->Refresh(IServerBrowser::TYPE_LAN);
			UpdateCommunityCache(true);
		}
	}
	else if(g_Config.m_UiPage == PAGE_FAVORITES)
	{
		if(Force || ServerBrowser()->GetCurrentType() != IServerBrowser::TYPE_FAVORITES)
		{
			if(Force || ServerBrowser()->GetCurrentType() == IServerBrowser::TYPE_LAN)
			{
				Client()->RequestDDNetInfo();
			}
			ServerBrowser()->Refresh(IServerBrowser::TYPE_FAVORITES);
			UpdateCommunityCache(true);
		}
	}
	else if(g_Config.m_UiPage >= PAGE_FAVORITE_COMMUNITY_1 && g_Config.m_UiPage <= PAGE_FAVORITE_COMMUNITY_5)
	{
		const int BrowserType = g_Config.m_UiPage - PAGE_FAVORITE_COMMUNITY_1 + IServerBrowser::TYPE_FAVORITE_COMMUNITY_1;
		if(Force || ServerBrowser()->GetCurrentType() != BrowserType)
		{
			if(Force || ServerBrowser()->GetCurrentType() == IServerBrowser::TYPE_LAN)
			{
				Client()->RequestDDNetInfo();
			}
			ServerBrowser()->Refresh(BrowserType);
			UpdateCommunityCache(true);
		}
	}
}

void CMenus::ForceRefreshLanPage()
{
	m_ForceRefreshLanPage = true;
}

void CMenus::SetShowStart(bool ShowStart)
{
	m_ShowStart = ShowStart;
}

void CMenus::ShowQuitPopup()
{
	m_Popup = POPUP_QUIT;
}

void CMenus::JoinTutorial()
{
	m_JoinTutorial.m_Queued = true;
	m_JoinTutorial.m_Status = CJoinTutorial::EStatus::REFRESHING;
	m_JoinTutorial.m_TryRefresh = false;
	m_JoinTutorial.m_TriedRefresh = false;
	m_JoinTutorial.m_LocalServerState = CJoinTutorial::ELocalServerState::NOT_TRIED;
	m_JoinTutorial.m_StateChange = time_get_nanoseconds();
}
