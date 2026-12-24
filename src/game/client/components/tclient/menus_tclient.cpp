#include <base/log.h>
#include <base/math.h>
#include <base/types.h>

#include <engine/client/link_probe.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/shared/linereader.h>
#include <engine/shared/localization.h>
#include <engine/shared/protocol7.h>
#include <engine/steam.h>
#include <engine/storage.h>
#include <engine/textrender.h>
#include <engine/updater.h>

#include <game/client/animstate.h>
#include <game/client/components/binds.h>
#include <game/client/components/chat.h>
#include <game/client/components/countryflags.h>
#include <game/client/components/menu_background.h>
#include <game/client/components/menus.h>
#include <game/client/components/skins.h>
#include <game/client/components/sounds.h>
#include <game/client/components/tclient/bindchat.h>
#include <game/client/components/tclient/bindwheel.h>
#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tclient/me_binds.h>
#include <game/client/components/tclient/stack_tee_hint.h>
#include <game/client/components/tclient/trails.h>
#include <game/client/gameclient.h>
#include <game/client/render.h>
#include <game/client/skin.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>
#include <game/version.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

enum
{
	TCLIENT_TAB_SETTINGS = 0,
	TCLIENT_TAB_BINDWHEEL,
	TCLIENT_TAB_WARLIST,
	TCLIENT_TAB_BINDCHAT,
	TCLIENT_TAB_PING,
	TCLIENT_TAB_INFO,
	TCLIENT_TAB_STATUSBAR,
	TCLIENT_TAB_ASSETS,
	TCLIENT_TAB_GRADIENT,
	NUMBER_OF_TCLIENT_TABS
};

typedef struct
{
	const char *m_pName;
	const char *m_pCommand;
	int m_KeyId;
	int m_ModifierCombination;
} CKeyInfo;

static float s_Time = 0.0f;
static bool s_StartedTime = false;

const float FontSize = 14.0f;
const float EditBoxFontSize = 12.0f;
const float LineSize = 20.0f;
const float ColorPickerLineSize = 25.0f;
const float HeadlineFontSize = 20.0f;
const float StandardFontSize = 14.0f;

const float HeadlineHeight = HeadlineFontSize + 0.0f;
const float Margin = 10.0f;
const float MarginSmall = 5.0f;
const float MarginExtraSmall = 2.5f;
const float MarginBetweenSections = 30.0f;
const float MarginBetweenViews = 30.0f;

const float ColorPickerLabelSize = 13.0f;
const float ColorPickerLineSpacing = 5.0f;

static void SetFlag(int32_t &Flags, int n, bool Value)
{
	if(Value)
		Flags |= (1 << n);
	else
		Flags &= ~(1 << n);
}

static bool IsFlagSet(int32_t Flags, int n)
{
	return (Flags & (1 << n)) != 0;
}

bool CMenus::DoLine_KeyReader(CUIRect &View, CButtonContainer &ReaderButton, CButtonContainer &ClearButton, const char *pName, const char *pCommand)
{
	CBindSlot Bind(0, 0);
	// 审计修复（2026-11-20 P3-5）：同一命令可能绑了多把键。旧扫描只保留
	// "最后一个 modifier 档里最先命中的那把"，改绑后其余旧键残留仍会触发
	// 同一命令；现在全部记下，改绑/清除时一并处理。
	std::vector<CBindSlot> vOldBinds;
	for(int Mod = 0; Mod < KeyModifier::COMBINATION_COUNT; Mod++)
	{
		for(int KeyId = 0; KeyId < KEY_LAST; KeyId++)
		{
			const char *pBind = GameClient()->m_Binds.Get(KeyId, Mod);
			if(!pBind[0])
				continue;

			if(str_comp(pBind, pCommand) == 0)
			{
				if(vOldBinds.empty())
				{
					Bind.m_Key = KeyId;
					Bind.m_ModifierMask = Mod;
				}
				vOldBinds.push_back(CBindSlot(KeyId, Mod));
			}
		}
	}

	CUIRect KeyButton, KeyLabel;
	View.HSplitTop(LineSize, &KeyButton, &View);
	KeyButton.VSplitMid(&KeyLabel, &KeyButton);

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "%s:", pName);
	Ui()->DoLabel(&KeyLabel, aBuf, FontSize, TEXTALIGN_ML);

	View.HSplitTop(MarginExtraSmall, nullptr, &View);

	const auto Result = GameClient()->m_KeyBinder.DoKeyReader(&ReaderButton, &ClearButton, &KeyButton, Bind, false);
	if(Result.m_Bind != Bind)
	{
		for(const CBindSlot &Old : vOldBinds)
			GameClient()->m_Binds.Bind(Old.m_Key, "", false, Old.m_ModifierMask);
		if(Result.m_Bind.m_Key != KEY_UNKNOWN)
			GameClient()->m_Binds.Bind(Result.m_Bind.m_Key, pCommand, false, Result.m_Bind.m_ModifierMask);
		return true;
	}
	return false;
}

bool CMenus::DoSliderWithScaledValue(const void *pId, int *pOption, const CUIRect *pRect, const char *pStr, int Min, int Max, int Scale, const IScrollbarScale *pScale, unsigned Flags, const char *pSuffix)
{
	const bool NoClampValue = Flags & CUi::SCROLLBAR_OPTION_NOCLAMPVALUE;

	int Value = *pOption;
	Min /= Scale;
	Max /= Scale;
	// Allow adjustment of slider options when ctrl is pressed (to avoid scrolling, or accidentally adjusting the value)
	int Increment = std::max(1, (Max - Min) / 35);
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_UP) && Ui()->MouseInside(pRect))
	{
		Value += Increment;
		Value = std::clamp(Value, Min, Max);
	}
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN) && Ui()->MouseInside(pRect))
	{
		Value -= Increment;
		Value = std::clamp(Value, Min, Max);
	}

	char aBuf[256];
	str_format(aBuf, sizeof(aBuf), "%s: %i%s", pStr, Value * Scale, pSuffix);

	if(NoClampValue)
	{
		// Clamp the value internally for the scrollbar
		Value = std::clamp(Value, Min, Max);
	}

	CUIRect Label, ScrollBar;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	pRect->VSplitMid(&Label, &ScrollBar, std::min(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f, pRect->w * 0.05f));

	const float LabelFontSize = LiquidGlass ? std::min(TClientLiquidGlass::Px(12.5f), std::max(TClientLiquidGlass::Px(10.5f), Label.h * 0.60f)) : Label.h * CUi::ms_FontmodHeight * 0.8f;
	Ui()->DoLabel(&Label, aBuf, LabelFontSize, TEXTALIGN_ML);

	// Ctrl 细调：整数滑条步长 1，对应相对步长 1/(Max-Min)
	const float CtrlStepRel = (Max > Min) ? 1.0f / (float)(Max - Min) : 0.0f;
	Value = pScale->ToAbsolute(Ui()->DoScrollbarH(pId, &ScrollBar, pScale->ToRelative(Value, Min, Max), nullptr, CtrlStepRel), Min, Max);
	if(NoClampValue && ((Value == Min && *pOption < Min) || (Value == Max && *pOption > Max)))
	{
		Value = *pOption;
	}

	if(*pOption != Value)
	{
		*pOption = Value;
		return true;
	}
	return false;
}

bool CMenus::DoSliderWithTenthsValue(const void *pId, int *pOption, const CUIRect *pRect, const char *pStr, int Min, int Max)
{
	int Value = *pOption;
	// 按住 Ctrl 滚轮可按 0.1 精调（避免误滚动）；鼠标拖动受滑条像素宽度限制，精确值靠它
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_UP) && Ui()->MouseInside(pRect))
		Value = std::clamp(Value + 1, Min, Max);
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN) && Ui()->MouseInside(pRect))
		Value = std::clamp(Value - 1, Min, Max);

	char aBuf[256];
	str_format(aBuf, sizeof(aBuf), "%s: %.1f", pStr, Value / 10.0f);

	CUIRect Label, ScrollBar;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	pRect->VSplitMid(&Label, &ScrollBar, std::min(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f, pRect->w * 0.05f));

	const float LabelFontSize = LiquidGlass ? std::min(TClientLiquidGlass::Px(12.5f), std::max(TClientLiquidGlass::Px(10.5f), Label.h * 0.60f)) : Label.h * CUi::ms_FontmodHeight * 0.8f;
	Ui()->DoLabel(&Label, aBuf, LabelFontSize, TEXTALIGN_ML);

	Value = CUi::ms_LinearScrollbarScale.ToAbsolute(Ui()->DoScrollbarH(pId, &ScrollBar, CUi::ms_LinearScrollbarScale.ToRelative(Value, Min, Max)), Min, Max);

	if(*pOption != Value)
	{
		*pOption = Value;
		return true;
	}
	return false;
}

bool CMenus::DoSliderWithDividedValue(const void *pId, int *pOption, const CUIRect *pRect, const char *pStr, int Min, int Max, int Div, const char *pSuffix)
{
	int Value = *pOption;
	// 按住 Ctrl 滚轮按 1 单位精调
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_UP) && Ui()->MouseInside(pRect))
		Value = std::clamp(Value + 1, Min, Max);
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN) && Ui()->MouseInside(pRect))
		Value = std::clamp(Value - 1, Min, Max);

	// 按 Div 决定小数位数：100→两位，1000→三位，其余一位
	int Decimals = Div >= 1000 ? 3 : (Div >= 100 ? 2 : 1);
	char aBuf[256];
	if(Decimals == 3)
		str_format(aBuf, sizeof(aBuf), "%s: %.3f%s", pStr, Value / (float)Div, pSuffix ? pSuffix : "");
	else if(Decimals == 2)
		str_format(aBuf, sizeof(aBuf), "%s: %.2f%s", pStr, Value / (float)Div, pSuffix ? pSuffix : "");
	else
		str_format(aBuf, sizeof(aBuf), "%s: %.1f%s", pStr, Value / (float)Div, pSuffix ? pSuffix : "");

	CUIRect Label, ScrollBar;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	pRect->VSplitMid(&Label, &ScrollBar, std::min(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f, pRect->w * 0.05f));
	const float LabelFontSize = LiquidGlass ? std::min(TClientLiquidGlass::Px(12.5f), std::max(TClientLiquidGlass::Px(10.5f), Label.h * 0.60f)) : Label.h * CUi::ms_FontmodHeight * 0.8f;
	Ui()->DoLabel(&Label, aBuf, LabelFontSize, TEXTALIGN_ML);

	Value = CUi::ms_LinearScrollbarScale.ToAbsolute(Ui()->DoScrollbarH(pId, &ScrollBar, CUi::ms_LinearScrollbarScale.ToRelative(Value, Min, Max)), Min, Max);
	if(*pOption != Value)
	{
		*pOption = Value;
		return true;
	}
	return false;
}

bool CMenus::DoSliderFloat(const void *pId, float *pOption, const CUIRect *pRect, const char *pStr, float Min, float Max, float Step, const char *pSuffix)
{
	float Value = *pOption;
	// 按住 Ctrl 滚轮按 Step 精调（Step<=0 时退化为全量程的 1/100）
	const float Delta = Step > 0.0f ? Step : (Max - Min) / 100.0f;
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_UP) && Ui()->MouseInside(pRect))
		Value = std::clamp(Value + Delta, Min, Max);
	if(Input()->ModifierIsPressed() && Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN) && Ui()->MouseInside(pRect))
		Value = std::clamp(Value - Delta, Min, Max);

	char aBuf[256];
	// 步进≥0.1 且当前值落在 0.1 格上（Ctrl 精调到 0.01 时除外）只显示一位小数
	const bool OneDecimal = Step >= 0.1f - 1e-4f && std::fabs(Value * 10.0f - std::round(Value * 10.0f)) < 1e-3f;
	str_format(aBuf, sizeof(aBuf), OneDecimal ? "%s: %.1f%s" : "%s: %.2f%s", pStr, Value, pSuffix ? pSuffix : "");

	CUIRect Label, ScrollBar;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	pRect->VSplitMid(&Label, &ScrollBar, std::min(LiquidGlass ? TClientLiquidGlass::Px(10.0f) : 10.0f, pRect->w * 0.05f));
	const float LabelFontSize = LiquidGlass ? std::min(TClientLiquidGlass::Px(12.5f), std::max(TClientLiquidGlass::Px(10.5f), Label.h * 0.60f)) : Label.h * CUi::ms_FontmodHeight * 0.8f;
	Ui()->DoLabel(&Label, aBuf, LabelFontSize, TEXTALIGN_ML);

	const float Rel = (Max > Min) ? std::clamp((Value - Min) / (Max - Min), 0.0f, 1.0f) : 0.0f;
	// 拖动滚动条也按 Step 对齐(四舍五入到步进),否则拖出 10.37 这类任意浮点值
	// Ctrl 细调：按 Step 量化（Step<=0 时用 0.01 的百分之一档）
	const float CtrlStepRel = (Max > Min && Step > 0.0f) ? Step / (Max - Min) : 0.0f;
	float NewValue = Min + std::clamp(Ui()->DoScrollbarH(pId, &ScrollBar, Rel, nullptr, CtrlStepRel), 0.0f, 1.0f) * (Max - Min);
	if(Step > 0.0f)
		NewValue = Min + std::round((NewValue - Min) / Step) * Step;
	NewValue = std::clamp(NewValue, Min, Max);
	if(*pOption != NewValue)
	{
		*pOption = NewValue;
		return true;
	}
	return false;
}

bool CMenus::DoEditBoxWithLabel(CLineInput *LineInput, const CUIRect *pRect, const char *pLabel, const char *pDefault, char *pBuf, size_t BufSize)
{
	CUIRect Button, Label;
	const float LabelW = std::min(pRect->w * 0.46f, TClientLiquidGlass::Px(210.0f));
	pRect->VSplitLeft(LabelW, &Label, &Button);
	Button.VSplitLeft(TClientLiquidGlass::Px(6.0f), nullptr, &Button);
	SLabelProperties Props;
	Props.m_MaxWidth = Label.w;
	Props.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Label, pLabel, FontSize, TEXTALIGN_ML, Props);
	LineInput->SetBuffer(pBuf, BufSize);
	LineInput->SetEmptyText(pDefault);
	return Ui()->DoEditBox(LineInput, &Button, EditBoxFontSize);
}

int CMenus::DoButtonLineSize_Menu(CButtonContainer *pButtonContainer, const char *pText, int Checked, const CUIRect *pRect, float ButtonLineSize, bool Fake, const char *pImageName, int Corners, float Rounding, float FontFactor, ColorRGBA Color)
{
	CUIRect Text = *pRect;
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		const bool Hot = !Fake && Ui()->HotItem() == pButtonContainer;
		const float GlassRadius = std::min(pRect->h * 0.5f, TClientLiquidGlass::Px(Rounding + 3.0f));
		TClientLiquidGlass::DrawPillButton(Graphics(), *pRect, Hot, Checked != 0, g_Config.m_TcUiLiquidGlass, Corners, GlassRadius);
		Text.HMargin((Text.h - ButtonLineSize) / 2.0f, &Text);
		Text.HMargin(pRect->h >= 20.0f ? 2.0f : 1.0f, &Text);
		Text.HMargin((Text.h * FontFactor) / 2.0f, &Text);
		Text.VMargin(TClientLiquidGlass::Px(4.0f), &Text);
		SLabelProperties Props;
		Props.m_MaxWidth = Text.w;
		Props.m_EllipsisAtEnd = true;
		TextRender()->TextColor(Fake ? ColorRGBA(0.88f, 0.90f, 0.95f, 0.45f) : ColorRGBA(0.95f, 0.96f, 0.98f, 0.94f));
		Ui()->DoLabel(&Text, pText, Text.h * CUi::ms_FontmodHeight, TEXTALIGN_MC, Props);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		if(Fake)
			return 0;
		return Ui()->DoButtonLogic(pButtonContainer, Checked, pRect, BUTTONFLAG_LEFT);
	}

	if(Checked)
		Color = ColorRGBA(0.6f, 0.6f, 0.6f, 0.5f);
	Color.a *= Ui()->ButtonColorMul(pButtonContainer);

	if(Fake)
		Color.a *= 0.5f;

	pRect->Draw(Color, Corners, Rounding);

	Text.HMargin((Text.h - ButtonLineSize) / 2.0f, &Text);
	Text.HMargin(pRect->h >= 20.0f ? 2.0f : 1.0f, &Text);
	Text.HMargin((Text.h * FontFactor) / 2.0f, &Text);
	Ui()->DoLabel(&Text, pText, Text.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);

	if(Fake)
		return 0;

	return Ui()->DoButtonLogic(pButtonContainer, Checked, pRect, BUTTONFLAG_LEFT);
}

void CMenus::RenderDevSkin(vec2 RenderPos, float Size, const char *pSkinName, const char *pBackupSkin, bool CustomColors, int FeetColor, int BodyColor, int Emote, bool Rainbow, bool Cute, ColorRGBA ColorFeet, ColorRGBA ColorBody)
{
	bool WhiteFeetTemp = g_Config.m_TcWhiteFeet;
	g_Config.m_TcWhiteFeet = false;

	float DefTick = std::fmod(s_Time, 1.0f);

	CTeeRenderInfo SkinInfo;
	const CSkin *pSkin = GameClient()->m_Skins.Find(pSkinName);
	if(str_comp(pSkin->GetName(), pSkinName) != 0)
		pSkin = GameClient()->m_Skins.Find(pBackupSkin);

	SkinInfo.m_OriginalRenderSkin = pSkin->m_OriginalSkin;
	SkinInfo.m_ColorableRenderSkin = pSkin->m_ColorableSkin;
	SkinInfo.m_SkinMetrics = pSkin->m_Metrics;
	SkinInfo.m_CustomColoredSkin = CustomColors;
	if(SkinInfo.m_CustomColoredSkin)
	{
		SkinInfo.m_ColorBody = color_cast<ColorRGBA>(ColorHSLA(BodyColor).UnclampLighting(ColorHSLA::DARKEST_LGT));
		SkinInfo.m_ColorFeet = color_cast<ColorRGBA>(ColorHSLA(FeetColor).UnclampLighting(ColorHSLA::DARKEST_LGT));
		if(ColorFeet.a != 0.0f)
		{
			SkinInfo.m_ColorBody = ColorBody;
			SkinInfo.m_ColorFeet = ColorFeet;
		}
	}
	else
	{
		SkinInfo.m_ColorBody = ColorRGBA(1.0f, 1.0f, 1.0f);
		SkinInfo.m_ColorFeet = ColorRGBA(1.0f, 1.0f, 1.0f);
	}
	if(Rainbow)
	{
		ColorRGBA Col = color_cast<ColorRGBA>(ColorHSLA(DefTick, 1.0f, 0.5f));
		SkinInfo.m_ColorBody = Col;
		SkinInfo.m_ColorFeet = Col;
	}
	SkinInfo.m_Size = Size;
	const CAnimState *pIdleState = CAnimState::GetIdle();
	vec2 OffsetToMid;
	CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &SkinInfo, OffsetToMid);
	vec2 TeeRenderPos(RenderPos.x, RenderPos.y + OffsetToMid.y);
	if(Cute)
		RenderTeeCute(pIdleState, &SkinInfo, Emote, vec2(1.0f, 0.0f), TeeRenderPos, true);
	else
		RenderTools()->RenderTee(pIdleState, &SkinInfo, Emote, vec2(1.0f, 0.0f), TeeRenderPos);
	g_Config.m_TcWhiteFeet = WhiteFeetTemp;
}

void CMenus::RenderTeeCute(const CAnimState *pAnim, const CTeeRenderInfo *pInfo, int Emote, vec2 Dir, vec2 Pos, bool CuteEyes, float Alpha)
{
	Dir = Ui()->MousePos() - Pos;
	if(pInfo->m_Size > 0.0f)
		Dir /= pInfo->m_Size;
	const float Length = length(Dir);
	if(Length > 1.0f)
		Dir /= Length;
	if(CuteEyes && Length < 0.4f)
		Emote = 2;
	RenderTools()->RenderTee(pAnim, pInfo, Emote, Dir, Pos, Alpha);
}

void CMenus::RenderFontIcon(const CUIRect Rect, const char *pText, float Size, int Align)
{
	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING);
	Ui()->DoLabel(&Rect, pText, Size, Align);
	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
}

int CMenus::DoButtonNoRect_FontIcon(CButtonContainer *pButtonContainer, const char *pText, int Checked, const CUIRect *pRect, int Corners)
{
	const ColorRGBA PrevOutlineColor = TextRender()->GetTextOutlineColor();
	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING);
	TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
	TextRender()->TextColor(TextRender()->DefaultTextSelectionColor());
	if(Ui()->HotItem() == pButtonContainer)
	{
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	CUIRect Temp;
	pRect->HMargin(0.0f, &Temp);
	Ui()->DoLabel(&Temp, pText, Temp.h * CUi::ms_FontmodHeight, TEXTALIGN_MC);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
	TextRender()->TextOutlineColor(PrevOutlineColor);
	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

	return Ui()->DoButtonLogic(pButtonContainer, Checked, pRect, BUTTONFLAG_LEFT);
}

void CMenus::PopupConfirmRemoveWarType()
{
	GameClient()->m_WarList.RemoveWarType(m_aRemoveWarType);
	m_aRemoveWarType[0] = '\0';
}

void CMenus::RenderSettingsTClient(CUIRect MainView)
{
	s_Time += Client()->RenderFrameTime() * (1.0f / 100.0f);
	if(!s_StartedTime)
	{
		s_StartedTime = true;
		s_Time = (float)rand() / (float)RAND_MAX;
	}

	CUIRect TabBar, Button;
	int TabCount = NUMBER_OF_TCLIENT_TABS;
	for(int Tab = 0; Tab < NUMBER_OF_TCLIENT_TABS; ++Tab)
	{
		if(IsFlagSet(g_Config.m_TcTClientSettingsTabs, Tab))
			TabCount--;
	}
	// 全部隐藏等于把自己锁在 TClient 设置外面(隐藏列表就在这排标签里):
	// 整排都藏时忽略掩码,强制全显
	const bool IgnoreTabMask = TabCount <= 0;
	if(IgnoreTabMask)
		TabCount = NUMBER_OF_TCLIENT_TABS;
	// 选中的页签被隐藏时跳到下一个可见页签（环绕）。原先只 ++ 的写法在隐藏
	// 最后一个页签（或级联全藏）时会把选中项推出数组末端，正文永久空白
	//（2026-11-20 审查 P3-6）。
	if(!IgnoreTabMask && (m_SettingsTClientSubTab < 0 || m_SettingsTClientSubTab >= NUMBER_OF_TCLIENT_TABS ||
				     IsFlagSet(g_Config.m_TcTClientSettingsTabs, m_SettingsTClientSubTab)))
	{
		for(int Off = 1; Off <= NUMBER_OF_TCLIENT_TABS; ++Off)
		{
			const int Tab = ((m_SettingsTClientSubTab < 0 ? 0 : m_SettingsTClientSubTab) + Off) % NUMBER_OF_TCLIENT_TABS;
			if(!IsFlagSet(g_Config.m_TcTClientSettingsTabs, Tab))
			{
				m_SettingsTClientSubTab = Tab;
				break;
			}
		}
	}

	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	MainView.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(28.0f) : LineSize, &TabBar, &MainView);
	const float TabWidth = TabBar.w / TabCount;
	static CButtonContainer s_aPageTabs[NUMBER_OF_TCLIENT_TABS] = {};
	const char *apTabNames[] = {
		TCLocalize("Settings"),
		TCLocalize("Bind Wheel"),
		TCLocalize("War List"),
		TCLocalize("Chat Binds"),
		TCLocalize("Ping", "TClient settings"),
		TCLocalize("Info"),
		TCLocalize("Statusbar"),
		TCLocalize("Assets"),
		TCLocalize("Gradient")};

	if(LiquidGlass)
	{
		TClientLiquidGlass::DrawSegPill(Graphics(), TabBar);
		CUIRect Inner = TabBar;
		Inner.Margin(TClientLiquidGlass::Px(3.0f), &Inner);
		std::vector<int> vVisibleTabs;
		vVisibleTabs.reserve(NUMBER_OF_TCLIENT_TABS);
		for(int Tab = 0; Tab < NUMBER_OF_TCLIENT_TABS; ++Tab)
		{
			if(IgnoreTabMask || !IsFlagSet(g_Config.m_TcTClientSettingsTabs, Tab))
				vVisibleTabs.push_back(Tab);
		}
		std::vector<CUIRect> vTabRects(vVisibleTabs.size());
		const float W = Inner.w / std::max<size_t>(1, vVisibleTabs.size());
		int ActivePos = 0;
		for(size_t i = 0; i < vVisibleTabs.size(); ++i)
		{
			Inner.VSplitLeft(W, &vTabRects[i], &Inner);
			if(vVisibleTabs[i] == m_SettingsTClientSubTab)
				ActivePos = static_cast<int>(i);
		}
		if(!vTabRects.empty())
		{
			CUIRect TargetLens = vTabRects[ActivePos];
			TargetLens.Margin(TClientLiquidGlass::Px(1.0f), &TargetLens);
			static TClientLiquidGlass::SLensAnimator s_TClientLens;
			bool Stretching = false;
			const CUIRect Lens = s_TClientLens.Sample(m_SettingsTClientSubTab, TargetLens, &Stretching);
			TClientLiquidGlass::DrawSegLens(Graphics(), Lens, Stretching);
		}
		for(size_t i = 0; i < vVisibleTabs.size(); ++i)
		{
			const int Tab = vVisibleTabs[i];
			const bool Sel = m_SettingsTClientSubTab == Tab;
			if(Ui()->DoButtonLogic(&s_aPageTabs[Tab], Sel, &vTabRects[i], BUTTONFLAG_LEFT))
				m_SettingsTClientSubTab = Tab;
			if(!Sel && Ui()->HotItem() == &s_aPageTabs[Tab])
				vTabRects[i].Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f), IGraphics::CORNER_ALL, vTabRects[i].h * 0.5f);
			TextRender()->TextColor(Sel ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f) : ColorRGBA(0.949f, 0.957f, 0.980f, 0.78f));
			Ui()->DoLabel(&vTabRects[i], apTabNames[Tab], TClientLiquidGlass::Px(11.0f), TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}
	else
	{
		int FirstVisibleTab = -1;
		int LastVisibleTab = -1;
		for(int Tab = 0; Tab < NUMBER_OF_TCLIENT_TABS; ++Tab)
		{
			if(!IgnoreTabMask && IsFlagSet(g_Config.m_TcTClientSettingsTabs, Tab))
				continue;
			if(FirstVisibleTab < 0)
				FirstVisibleTab = Tab;
			LastVisibleTab = Tab;
		}
		for(int Tab = 0; Tab < NUMBER_OF_TCLIENT_TABS; ++Tab)
		{
			if(!IgnoreTabMask && IsFlagSet(g_Config.m_TcTClientSettingsTabs, Tab))
				continue;

			TabBar.VSplitLeft(TabWidth, &Button, &TabBar);
			const int Corners = (FirstVisibleTab == LastVisibleTab) ? IGraphics::CORNER_ALL :
				(Tab == FirstVisibleTab ? IGraphics::CORNER_L : (Tab == LastVisibleTab ? IGraphics::CORNER_R : IGraphics::CORNER_NONE));
			if(DoButton_MenuTab(&s_aPageTabs[Tab], apTabNames[Tab], m_SettingsTClientSubTab == Tab, &Button, Corners, nullptr, nullptr, nullptr, nullptr, 4.0f))
				m_SettingsTClientSubTab = Tab;
		}
	}

	MainView.HSplitTop(Margin, nullptr, &MainView);

	if(m_SettingsTClientSubTab == TCLIENT_TAB_SETTINGS)
		RenderSettingsTClientSettings(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_BINDCHAT)
		RenderSettingsTClientChatBinds(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_BINDWHEEL)
		RenderSettingsTClientBindWheel(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_WARLIST)
		RenderSettingsTClientWarList(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_PING)
		RenderSettingsTClientPing(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_INFO)
		RenderSettingsTClientInfo(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_STATUSBAR)
		RenderSettingsTClientStatusBar(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_ASSETS)
		RenderSettingsTClientAssets(MainView);
	if(m_SettingsTClientSubTab == TCLIENT_TAB_GRADIENT)
		RenderSettingsTClientGradient(MainView);
}

void CMenus::RenderSettingsTClientModern(CUIRect MainView)
{
	CUIRect Label, Left, Right, Row, Column, Button;

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ForceShowScrollbar = true;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	const float ContentTop = MainView.y;
	MainView.Margin(Margin, &MainView);
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);

	if(LiquidGlass)
	{
		// 对齐 HTML 原稿 03-settings.png：单列全宽 iOS 分组大卡片 + 左侧 22x22 彩色方图标徽标 + 行间细分隔线
		CUIRect Flow = MainView;
		Flow.VSplitRight(TClientLiquidGlass::Px(10.0f), &Flow, nullptr);
		const float RowH = TClientLiquidGlass::Px(34.0f);
		const float CardPadY = TClientLiquidGlass::Px(4.0f);
		const float SectionGap = TClientLiquidGlass::Px(14.0f);

		auto DoSectionTitle = [&](const char *pTitle) {
			Flow.HSplitTop(TClientLiquidGlass::Px(22.0f), &Label, &Flow);
			s_ScrollRegion.AddRect(Label);
			CUIRect TitlePad = Label;
			TitlePad.VMargin(TClientLiquidGlass::Px(10.0f), &TitlePad);
			DoSettingsGroupTitle(TitlePad, pTitle, 11.5f);
			Flow.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &Flow);
		};

		auto BeginCard = [&](int NumRows, float ExtraH = 0.0f) -> CUIRect {
			const float CardH = NumRows * RowH + 2.0f * CardPadY + ExtraH;
			CUIRect CardRect;
			Flow.HSplitTop(CardH, &CardRect, &Flow);
			s_ScrollRegion.AddRect(CardRect);
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), CardRect);
			CardRect.HMargin(CardPadY, &CardRect);
			return CardRect;
		};

		auto DoToggleRow = [&](CUIRect &Card, int *pVar, const char *pText, const ColorRGBA &BadgeCol, const char *pIcon, bool Sep) {
			CUIRect RowR;
			Card.HSplitTop(RowH, &RowR, &Card);
			DrawIosSettingsRowFrame(pVar, RowR, &BadgeCol, pIcon, Sep);
			CUIRect Inner = RowR;
			Inner.VSplitLeft(TClientLiquidGlass::Px(38.0f), nullptr, &Inner);
			Inner.VSplitRight(TClientLiquidGlass::Px(12.0f), &Inner, nullptr);
			if(DoButton_CheckBox_Common(pVar, pText, *pVar ? "X" : "", &Inner, BUTTONFLAG_LEFT))
				*pVar ^= 1;
			DoToolTipCheckBoxHelp(pVar, &RowR, pVar);
		};

		// 1. 界面样式分组卡片
		m_InIosGroupCard = true;
		DoSectionTitle(TCLocalize("Interface style"));
		{
			CUIRect Card = BeginCard(7);
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				const ColorRGBA MasterBadgeCol(1.00f, 0.42f, 0.34f, 1.0f);
				static CButtonContainer s_ModernGlassMasterSwitch;
				DrawIosSettingsRowFrame(&s_ModernGlassMasterSwitch, RowR, &MasterBadgeCol, FontIcon::LAYER_GROUP, true);
				CUIRect Inner = RowR;
				Inner.VSplitLeft(TClientLiquidGlass::Px(38.0f), nullptr, &Inner);
				Inner.VSplitRight(TClientLiquidGlass::Px(12.0f), &Inner, nullptr);
				if(DoButton_CheckBox_Common(&s_ModernGlassMasterSwitch, TCLocalize("Liquid Glass UI"), g_Config.m_TcUiLiquidGlass != 0 ? "X" : "", &Inner, BUTTONFLAG_LEFT))
					g_Config.m_TcUiLiquidGlass = g_Config.m_TcUiLiquidGlass != 0 ? 0 : 1;
			}
			DoToggleRow(Card, &g_Config.m_TcModernGuns, TCLocalize("Modern Guns"), ColorRGBA(1.00f, 0.42f, 0.34f, 1.0f), FontIcon::STAR, true);
			DoToggleRow(Card, &g_Config.m_TcModernFreezeTimer, TCLocalize("Modern Freeze Timer"), ColorRGBA(0.26f, 0.66f, 0.96f, 1.0f), FontIcon::LOCK, true);
			DoToggleRow(Card, &g_Config.m_TcModernChat, TCLocalize("Modern Chat"), ColorRGBA(0.20f, 0.78f, 0.35f, 1.0f), FontIcon::COMMENT, true);
			DoToggleRow(Card, &g_Config.m_TcModernVote, TCLocalize("Modern Vote"), ColorRGBA(1.00f, 0.58f, 0.20f, 1.0f), FontIcon::LIST_UL, true);

			// 面板背景不透明度
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				const ColorRGBA BadgeCol(0.36f, 0.48f, 0.90f, 1.0f);
				DrawIosSettingsRowFrame(&g_Config.m_TcUiBackgroundOpacity, RowR, &BadgeCol, FontIcon::LAYER_GROUP, true);
				CUIRect Inner = RowR;
				Inner.VSplitLeft(TClientLiquidGlass::Px(38.0f), nullptr, &Inner);
				Inner.VSplitRight(TClientLiquidGlass::Px(12.0f), &Inner, nullptr);
				Ui()->DoScrollbarOption(&g_Config.m_TcUiBackgroundOpacity, &g_Config.m_TcUiBackgroundOpacity, &Inner, TCLocalize("Panel background opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
			}
			// 游戏外液态玻璃样式
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				const ColorRGBA BadgeCol(0.70f, 0.42f, 0.92f, 1.0f);
				DrawIosSettingsRowFrame(nullptr, RowR, &BadgeCol, FontIcon::BRUSH, false);
				CUIRect Inner = RowR;
				Inner.VSplitLeft(TClientLiquidGlass::Px(38.0f), nullptr, &Inner);
				Inner.VSplitRight(TClientLiquidGlass::Px(12.0f), &Inner, nullptr);
				Inner.HMargin(TClientLiquidGlass::Px(4.0f), &Inner);
				CUIRect Lbl, Dd;
				Inner.VSplitMid(&Lbl, &Dd, TClientLiquidGlass::Px(10.0f));
				Ui()->DoLabel(&Lbl, TCLocalize("Out-of-game menu style"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
				static const char *apLiquidGlassModes[] = {Localize("Off"), TCLocalize("Original coral"), TCLocalize("Follow interface accent")};
				static CUi::SDropDownState s_LiquidGlassModeState;
				static CScrollRegion s_LiquidGlassModeScroll;
				s_LiquidGlassModeState.m_SelectionPopupContext.m_pScrollRegion = &s_LiquidGlassModeScroll;
				g_Config.m_TcUiLiquidGlass = Ui()->DoDropDown(&Dd, g_Config.m_TcUiLiquidGlass, apLiquidGlassModes, std::size(apLiquidGlassModes), s_LiquidGlassModeState);
				GameClient()->m_Tooltips.DoToolTip(&s_LiquidGlassModeState, &RowR, TCLocalize("Liquid glass is enabled by default in release and test builds. Saved menu style choices are preserved."));
			}
		}

		// 说明小字
		Flow.HSplitTop(TClientLiquidGlass::Px(6.0f), nullptr, &Flow);
		Flow.HSplitTop(TClientLiquidGlass::Px(18.0f), &Label, &Flow);
		s_ScrollRegion.AddRect(Label);
		Label.VMargin(TClientLiquidGlass::Px(10.0f), &Label);
		TextRender()->TextColor(ColorRGBA(0.886f, 0.910f, 0.949f, 0.64f));
		Ui()->DoLabel(&Label, TCLocalize("Hover chat with the menu open to scroll history. Click a message to copy it."), TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		// 2. 强调色分组卡片
		Flow.HSplitTop(SectionGap, nullptr, &Flow);
		DoSectionTitle(TCLocalize("Accent style"));
		{
			CUIRect Card = BeginCard(5);
			static CButtonContainer s_First, s_Second;
			// 强调色样式下拉
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(nullptr, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(4.0f), &Inner);
				CUIRect Lbl, Dd;
				Inner.VSplitMid(&Lbl, &Dd, TClientLiquidGlass::Px(10.0f));
				Ui()->DoLabel(&Lbl, TCLocalize("Accent style"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
				const char *apStyles[] = {TCLocalize("Solid color"), TCLocalize("Static gradient"), TCLocalize("Animated gradient"), TCLocalize("RGB color cycle")};
				static CUi::SDropDownState s_StyleState;
				static CScrollRegion s_StyleScroll;
				s_StyleState.m_SelectionPopupContext.m_pScrollRegion = &s_StyleScroll;
				g_Config.m_TcUiAccentMode = Ui()->DoDropDown(&Dd, g_Config.m_TcUiAccentMode, apStyles, std::size(apStyles), s_StyleState);
			}
			// 第一/第二强调色
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcUiAccent, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
				DoLine_ColorPicker(&s_First, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, TCLocalize("First accent color"), &g_Config.m_TcUiAccent, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcUiAccent)), false);
			}
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcUiAccent2, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
				DoLine_ColorPicker(&s_Second, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, TCLocalize("Second accent color"), &g_Config.m_TcUiAccent2, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcUiAccent2)), false);
			}
			// 渐变角度 & 动画速度
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcUiAccentAngle, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Ui()->DoScrollbarOption(&g_Config.m_TcUiAccentAngle, &g_Config.m_TcUiAccentAngle, &Inner, TCLocalize("Gradient angle"), 0, 360, &CUi::ms_LinearScrollbarScale, 0, "°");
			}
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcUiAccentSpeed, RowR, nullptr, nullptr, false);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Ui()->DoScrollbarOption(&g_Config.m_TcUiAccentSpeed, &g_Config.m_TcUiAccentSpeed, &Inner, TCLocalize("Accent animation speed"), 1, 200);
			}
		}

		// 3. 地图图层 & 冻结高亮 & 钩子显示（原有功能完整保留在紧凑卡片内）
		Flow.HSplitTop(SectionGap, nullptr, &Flow);
		DoSectionTitle(TCLocalize("Map Layers"));
		{
			const int Rows = 2 + (g_Config.m_TcFreezeEntryHighlight ? 1 : 0);
			CUIRect Card = BeginCard(Rows);
			DoToggleRow(Card, &g_Config.m_TcShowTuneZoneColors, TCLocalize("Show tune zone colors"), ColorRGBA(0.20f, 0.78f, 0.52f, 1.0f), FontIcon::MAP, true);
			DoToggleRow(Card, &g_Config.m_TcFreezeEntryHighlight, TCLocalize("Highlight the freeze tile you touch"), ColorRGBA(0.26f, 0.66f, 0.96f, 1.0f), FontIcon::LOCK, g_Config.m_TcFreezeEntryHighlight != 0);
			if(g_Config.m_TcFreezeEntryHighlight)
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcFreezeEntryHighlightColor, RowR, nullptr, nullptr, false);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
				static CButtonContainer s_FreezeEntryHighlightColor;
				DoLine_ColorPicker(&s_FreezeEntryHighlightColor, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, TCLocalize("Freeze tile highlight color"), &g_Config.m_TcFreezeEntryHighlightColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcFreezeEntryHighlightColor)), false);
			}
		}

		Flow.HSplitTop(SectionGap, nullptr, &Flow);
		DoSectionTitle(TCLocalize("Hook display"));
		{
			int EffectiveMode = g_Config.m_TcHookTileHighlightMode;
			if(EffectiveMode < 0)
				EffectiveMode = g_Config.m_TcHookTileHighlightRgb ? 1 : 0;
			const int Rows = 7 + (EffectiveMode != 0 ? 1 : 0) + (g_Config.m_TcHookTileHighlightFreeze ? 2 : 0);
			CUIRect Card = BeginCard(Rows);
			DoToggleRow(Card, &g_Config.m_TcHookTileHighlight, TCLocalize("Highlight hooked tiles (both tiles at seams)"), ColorRGBA(1.00f, 0.58f, 0.20f, 1.0f), FontIcon::FLAG_CHECKERED, true);
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcHookTileHighlightColor, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
				static CButtonContainer s_HookTileColor;
				DoLine_ColorPicker(&s_HookTileColor, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, TCLocalize("Hooked tile color"), &g_Config.m_TcHookTileHighlightColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcHookTileHighlightColor)), false);
			}
			{
				static const std::vector<int> s_vColorModeValues = {0, 1, 2, 3, 4};
				static std::vector<const char *> s_vColorModeNames;
				s_vColorModeNames = {TCLocalize("Fixed color"), TCLocalize("Rainbow cycle"), TCLocalize("Breathing"), TCLocalize("Pulsing"), TCLocalize("Color swing")};
				static CUi::SDropDownState s_ColorModeDropDownState;
				static CScrollRegion s_ColorModeDropDownScrollRegion;
				s_ColorModeDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_ColorModeDropDownScrollRegion;
				int ColorModeSelectedOld = -1;
				for(int i = 0; i < (int)s_vColorModeValues.size(); ++i)
				{
					if(s_vColorModeValues[i] == EffectiveMode)
					{
						ColorModeSelectedOld = i;
						break;
					}
				}
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(nullptr, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(4.0f), &Inner);
				CUIRect Lbl, Dd;
				Inner.VSplitMid(&Lbl, &Dd, TClientLiquidGlass::Px(10.0f));
				Ui()->DoLabel(&Lbl, TCLocalize("Color animation mode"), TClientLiquidGlass::Px(12.5f), TEXTALIGN_ML);
				const int ColorModeSelectedNew = Ui()->DoDropDown(&Dd, ColorModeSelectedOld, s_vColorModeNames.data(), s_vColorModeNames.size(), s_ColorModeDropDownState);
				if(ColorModeSelectedNew >= 0 && ColorModeSelectedNew < (int)s_vColorModeValues.size())
					g_Config.m_TcHookTileHighlightMode = s_vColorModeValues[ColorModeSelectedNew];
				if(EffectiveMode != 0)
				{
					CUIRect SpeedRow;
					Card.HSplitTop(RowH, &SpeedRow, &Card);
					DrawIosSettingsRowFrame(&g_Config.m_TcHookTileHighlightRgbSpeed, SpeedRow, nullptr, nullptr, true);
					CUIRect SpeedIn = SpeedRow;
					SpeedIn.VMargin(TClientLiquidGlass::Px(12.0f), &SpeedIn);
					Ui()->DoScrollbarOption(&g_Config.m_TcHookTileHighlightRgbSpeed, &g_Config.m_TcHookTileHighlightRgbSpeed, &SpeedIn, TCLocalize("Animation speed"), 1, 200, &CUi::ms_LinearScrollbarScale, 0, "");
				}
			}
			DoToggleRow(Card, &g_Config.m_TcHookTileHighlightPredict, TCLocalize("Prediction mode (show hook landing before firing)"), ColorRGBA(0.32f, 0.69f, 0.93f, 1.0f), FontIcon::EYE, true);
			DoToggleRow(Card, &g_Config.m_TcHookTileHighlightFreeze, TCLocalize("Highlight hookable frozen tees (water hammer style)"), ColorRGBA(0.26f, 0.66f, 0.96f, 1.0f), FontIcon::LOCK, true);
			if(g_Config.m_TcHookTileHighlightFreeze)
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcHookTileHighlightFreezeBodyColor, RowR, nullptr, nullptr, true);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
				static CButtonContainer s_HookTileFreezeBodyColor;
				DoLine_ColorPicker(&s_HookTileFreezeBodyColor, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, TCLocalize("Frozen tee highlight body color"), &g_Config.m_TcHookTileHighlightFreezeBodyColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcHookTileHighlightFreezeBodyColor)), false);

				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcHookTileHighlightFreezeFeetColor, RowR, nullptr, nullptr, true);
				Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
				static CButtonContainer s_HookTileFreezeFeetColor;
				DoLine_ColorPicker(&s_HookTileFreezeFeetColor, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, TCLocalize("Frozen tee highlight feet color"), &g_Config.m_TcHookTileHighlightFreezeFeetColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcHookTileHighlightFreezeFeetColor)), false);
			}
			DoToggleRow(Card, &g_Config.m_TcHookTileHighlightGlow, TCLocalize("Glow around the hooked tile"), ColorRGBA(0.96f, 0.73f, 0.25f, 1.0f), FontIcon::STAR, true);
			{
				CUIRect RowR;
				Card.HSplitTop(RowH, &RowR, &Card);
				DrawIosSettingsRowFrame(&g_Config.m_TcHookTileHighlightOpacity, RowR, nullptr, nullptr, false);
				CUIRect Inner = RowR;
				Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
				Ui()->DoScrollbarOption(&g_Config.m_TcHookTileHighlightOpacity, &g_Config.m_TcHookTileHighlightOpacity, &Inner, TCLocalize("Hooked tile opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
			}
		}

		Flow.HSplitTop(SectionGap, nullptr, &Flow);
		DoSectionTitle(TCLocalize("Frozen hammer/hook highlight"));
		{
			int Rows = 2;
			if(g_Config.m_TcWaterHookHighlight || g_Config.m_TcWaterHammerHighlight)
				Rows += 2 + (g_Config.m_TcWaterHammerSeparateColors ? 4 : 2);
			CUIRect Card = BeginCard(Rows);
			const bool ShowSub = g_Config.m_TcWaterHookHighlight || g_Config.m_TcWaterHammerHighlight;
			DoToggleRow(Card, &g_Config.m_TcWaterHookHighlight, TCLocalize("Enable frozen hook highlight"), ColorRGBA(0.95f, 0.31f, 0.36f, 1.0f), FontIcon::LOCK, true);
			DoToggleRow(Card, &g_Config.m_TcWaterHammerHighlight, TCLocalize("Enable frozen hammer highlight"), ColorRGBA(1.00f, 0.58f, 0.20f, 1.0f), FontIcon::PENCIL, ShowSub);
			if(ShowSub)
			{
				DoToggleRow(Card, &g_Config.m_TcWaterHammerHighlightSelf, TCLocalize("Highlight your own frozen tee and dummy"), ColorRGBA(0.54f, 0.62f, 0.95f, 1.0f), FontIcon::USER, true);
				DoToggleRow(Card, &g_Config.m_TcWaterHammerSeparateColors, TCLocalize("Separate hook and hammer colors"), ColorRGBA(0.70f, 0.42f, 0.92f, 1.0f), FontIcon::BRUSH, true);
				auto DoPickerRow = [&](CButtonContainer *pBtn, const char *pLbl, unsigned int *pVal, unsigned int DefVal, bool Sep) {
					CUIRect RowR;
					Card.HSplitTop(RowH, &RowR, &Card);
					DrawIosSettingsRowFrame(pVal, RowR, nullptr, nullptr, Sep);
					CUIRect Inner = RowR;
					Inner.VMargin(TClientLiquidGlass::Px(12.0f), &Inner);
					Inner.HMargin(TClientLiquidGlass::Px(3.0f), &Inner);
					DoLine_ColorPicker(pBtn, Inner.h, TClientLiquidGlass::Px(12.5f), 0.0f, &Inner, pLbl, pVal, color_cast<ColorRGBA>(ColorHSLA(DefVal)), false);
				};
				if(g_Config.m_TcWaterHammerSeparateColors)
				{
					static CButtonContainer s_WaterHammerHookBodyColor, s_WaterHammerHookFeetColor, s_WaterHammerHammerBodyColor, s_WaterHammerHammerFeetColor;
					DoPickerRow(&s_WaterHammerHookBodyColor, TCLocalize("Frozen hook highlight body color"), &g_Config.m_TcWaterHammerHookBodyColor, DefaultConfig::TcWaterHammerHookBodyColor, true);
					DoPickerRow(&s_WaterHammerHookFeetColor, TCLocalize("Frozen hook highlight feet color"), &g_Config.m_TcWaterHammerHookFeetColor, DefaultConfig::TcWaterHammerHookFeetColor, true);
					DoPickerRow(&s_WaterHammerHammerBodyColor, TCLocalize("Frozen hammer highlight body color"), &g_Config.m_TcWaterHammerHammerBodyColor, DefaultConfig::TcWaterHammerHammerBodyColor, true);
					DoPickerRow(&s_WaterHammerHammerFeetColor, TCLocalize("Frozen hammer highlight feet color"), &g_Config.m_TcWaterHammerHammerFeetColor, DefaultConfig::TcWaterHammerHammerFeetColor, false);
				}
				else
				{
					static CButtonContainer s_WaterHammerBodyColor, s_WaterHammerFeetColor;
					DoPickerRow(&s_WaterHammerBodyColor, TCLocalize("Frozen highlight body color"), &g_Config.m_TcWaterHammerBodyColor, DefaultConfig::TcWaterHammerBodyColor, true);
					DoPickerRow(&s_WaterHammerFeetColor, TCLocalize("Frozen highlight feet color"), &g_Config.m_TcWaterHammerFeetColor, DefaultConfig::TcWaterHammerFeetColor, false);
				}
			}
		}
		m_InIosGroupCard = false;

		CUIRect Content = MainView;
		Content.y = ContentTop;
		Content.h = Flow.y - ContentTop + Margin;
		s_ScrollRegion.AddRect(Content);
		s_ScrollRegion.End();
		return;
	}

	MainView.VSplitMid(&Left, &Right, MarginBetweenViews);
	// ***** 左列 · 界面样式 ***** //
	Column = Left;
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Interface style"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	{
		static int s_ClassicModernGlassMaster;
		Column.HSplitTop(LineSize, &Button, &Column);
		if(DoButton_CheckBox(&s_ClassicModernGlassMaster, TCLocalize("Liquid Glass UI"), g_Config.m_TcUiLiquidGlass != 0, &Button))
			g_Config.m_TcUiLiquidGlass = g_Config.m_TcUiLiquidGlass != 0 ? 0 : 1;
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcModernGuns, TCLocalize("Modern Guns"), &g_Config.m_TcModernGuns, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcModernFreezeTimer, TCLocalize("Modern Freeze Timer"), &g_Config.m_TcModernFreezeTimer, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcModernChat, TCLocalize("Modern Chat"), &g_Config.m_TcModernChat, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcModernVote, TCLocalize("Modern Vote"), &g_Config.m_TcModernVote, &Column, LineSize);
	Column.HSplitTop(LineSize * 2, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Hover chat with the menu open to scroll history. Click a message to copy it."), EditBoxFontSize, TEXTALIGN_TL);
	const char *apStyles[] = {TCLocalize("Solid color"), TCLocalize("Static gradient"), TCLocalize("Animated gradient"), TCLocalize("RGB color cycle")};
	static CUi::SDropDownState s_StyleState;
	static CScrollRegion s_StyleScroll;
	s_StyleState.m_SelectionPopupContext.m_pScrollRegion = &s_StyleScroll;
		Column.HSplitTop(LineSize, &Label, &Column);
		Ui()->DoLabel(&Label, TCLocalize("Accent style"), EditBoxFontSize, TEXTALIGN_ML);
		Column.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(24.0f) : LineSize, &Row, &Column);
		if(LiquidGlass)
			Column.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &Column);
		g_Config.m_TcUiAccentMode = Ui()->DoDropDown(&Row, g_Config.m_TcUiAccentMode, apStyles, std::size(apStyles), s_StyleState);
		static CButtonContainer s_First, s_Second;
		DoLine_ColorPicker(&s_First, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("First accent color"), &g_Config.m_TcUiAccent, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcUiAccent)), false);
		DoLine_ColorPicker(&s_Second, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Second accent color"), &g_Config.m_TcUiAccent2, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcUiAccent2)), false);
		Column.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(26.0f) : LineSize, &Row, &Column);
		if(LiquidGlass)
			Column.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcUiAccentAngle, &g_Config.m_TcUiAccentAngle, &Row, TCLocalize("Gradient angle"), 0, 360, &CUi::ms_LinearScrollbarScale, 0, "°");
		Column.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(26.0f) : LineSize, &Row, &Column);
		if(LiquidGlass)
			Column.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcUiAccentSpeed, &g_Config.m_TcUiAccentSpeed, &Row, TCLocalize("Accent animation speed"), 1, 200);
		Column.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(26.0f) : LineSize, &Row, &Column);
		if(LiquidGlass)
			Column.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcUiBackgroundOpacity, &g_Config.m_TcUiBackgroundOpacity, &Row, TCLocalize("Panel background opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
		static const char *apLiquidGlassModes[] = {Localize("Off"), TCLocalize("Original coral"), TCLocalize("Follow interface accent")};
		static CUi::SDropDownState s_LiquidGlassModeState;
		static CScrollRegion s_LiquidGlassModeScroll;
		s_LiquidGlassModeState.m_SelectionPopupContext.m_pScrollRegion = &s_LiquidGlassModeScroll;
			Column.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(26.0f) : LineSize, &Row, &Column);
			if(LiquidGlass)
				Column.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &Column);
			Row.VSplitLeft(150.0f, &Label, &Button);
		Ui()->DoLabel(&Label, TCLocalize("Out-of-game menu style"), EditBoxFontSize, TEXTALIGN_ML);
		g_Config.m_TcUiLiquidGlass = Ui()->DoDropDown(&Button, g_Config.m_TcUiLiquidGlass, apLiquidGlassModes, std::size(apLiquidGlassModes), s_LiquidGlassModeState);
		GameClient()->m_Tooltips.DoToolTip(&s_LiquidGlassModeState, &Row, TCLocalize("Liquid glass is enabled by default in release and test builds. Saved menu style choices are preserved."));
	// ***** 左列 · 地图图层 ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Map Layers"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcShowTuneZoneColors, TCLocalize("Show tune zone colors"), &g_Config.m_TcShowTuneZoneColors, &Column, LineSize);
	Column.HSplitTop(LineSize, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("When disabled, tune zones use your entity tiles without added colors."), EditBoxFontSize, TEXTALIGN_TL);
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Freeze tile highlight"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFreezeEntryHighlight, TCLocalize("Highlight the freeze tile you touch"), &g_Config.m_TcFreezeEntryHighlight, &Column, LineSize);
	if(g_Config.m_TcFreezeEntryHighlight)
	{
		static CButtonContainer s_FreezeEntryHighlightColor;
		DoLine_ColorPicker(&s_FreezeEntryHighlightColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Freeze tile highlight color"), &g_Config.m_TcFreezeEntryHighlightColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcFreezeEntryHighlightColor)), false);
	}
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	// ***** 左列 · 钩子显示 ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Hook display"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	// 三个开关平级独立：砖块高亮（抓住态）、预判落点、冻结玩家染色；
	// 砖块视觉参数（颜色/模式/光晕/透明度）为抓住态与预判态共用。
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcHookTileHighlight, TCLocalize("Highlight hooked tiles (both tiles at seams)"), &g_Config.m_TcHookTileHighlight, &Column, LineSize);
	static CButtonContainer s_HookTileColor;
	DoLine_ColorPicker(&s_HookTileColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Hooked tile color"), &g_Config.m_TcHookTileHighlightColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcHookTileHighlightColor)), false);
	// 颜色变化模式下拉（照快速输入的下拉交互）；-1 是旧 rainbow 开关的
	// 迁移值，只映射显示、不在下拉中改写，选中任意模式后覆盖为 0..4。
	{
		static const std::vector<int> s_vColorModeValues = {0, 1, 2, 3, 4};
		static std::vector<const char *> s_vColorModeNames;
		s_vColorModeNames = {TCLocalize("Fixed color"), TCLocalize("Rainbow cycle"), TCLocalize("Breathing"), TCLocalize("Pulsing"), TCLocalize("Color swing")};
		static CUi::SDropDownState s_ColorModeDropDownState;
		static CScrollRegion s_ColorModeDropDownScrollRegion;
		s_ColorModeDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_ColorModeDropDownScrollRegion;

		int EffectiveMode = g_Config.m_TcHookTileHighlightMode;
		if(EffectiveMode < 0)
			EffectiveMode = g_Config.m_TcHookTileHighlightRgb ? 1 : 0;
		int ColorModeSelectedOld = -1;
		for(int i = 0; i < (int)s_vColorModeValues.size(); ++i)
		{
			if(s_vColorModeValues[i] == EffectiveMode)
			{
				ColorModeSelectedOld = i;
				break;
			}
		}

		CUIRect ColorModeRect;
		Column.HSplitTop(MarginSmall, nullptr, &Column);
		Column.HSplitTop(LineSize, &ColorModeRect, &Column);
		ColorModeRect.VSplitLeft(120.0f, &Label, &ColorModeRect);
		Ui()->DoLabel(&Label, TCLocalize("Color animation mode"), EditBoxFontSize, TEXTALIGN_ML);
		const int ColorModeSelectedNew = Ui()->DoDropDown(&ColorModeRect, ColorModeSelectedOld, s_vColorModeNames.data(), s_vColorModeNames.size(), s_ColorModeDropDownState);
		if(ColorModeSelectedNew >= 0 && ColorModeSelectedNew < (int)s_vColorModeValues.size())
			g_Config.m_TcHookTileHighlightMode = s_vColorModeValues[ColorModeSelectedNew];
		if(EffectiveMode != 0)
		{
			Column.HSplitTop(LineSize, &Row, &Column);
			Ui()->DoScrollbarOption(&g_Config.m_TcHookTileHighlightRgbSpeed, &g_Config.m_TcHookTileHighlightRgbSpeed, &Row, TCLocalize("Animation speed"), 1, 200, &CUi::ms_LinearScrollbarScale, 0, "");
		}
		Column.HSplitTop(MarginSmall, nullptr, &Column);
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcHookTileHighlightPredict, TCLocalize("Prediction mode (show hook landing before firing)"), &g_Config.m_TcHookTileHighlightPredict, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcHookTileHighlightFreeze, TCLocalize("Highlight hookable frozen tees (water hammer style)"), &g_Config.m_TcHookTileHighlightFreeze, &Column, LineSize);
	if(g_Config.m_TcHookTileHighlightFreeze)
	{
		static CButtonContainer s_HookTileFreezeBodyColor;
		DoLine_ColorPicker(&s_HookTileFreezeBodyColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen tee highlight body color"), &g_Config.m_TcHookTileHighlightFreezeBodyColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcHookTileHighlightFreezeBodyColor)), false);
		static CButtonContainer s_HookTileFreezeFeetColor;
		DoLine_ColorPicker(&s_HookTileFreezeFeetColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen tee highlight feet color"), &g_Config.m_TcHookTileHighlightFreezeFeetColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcHookTileHighlightFreezeFeetColor)), false);
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcHookTileHighlightGlow, TCLocalize("Glow around the hooked tile"), &g_Config.m_TcHookTileHighlightGlow, &Column, LineSize);
	Column.HSplitTop(LineSize, &Row, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcHookTileHighlightOpacity, &g_Config.m_TcHookTileHighlightOpacity, &Row, TCLocalize("Hooked tile opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	Column.HSplitTop(LineSize * 2, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Tile highlight, landing preview and frozen-tee tint are independent toggles."), EditBoxFontSize, TEXTALIGN_TL);

	// 左列排完：Column 是 Left 的副本，其最终 y 才是左列实际底部（Left.y 不动）。
	const float LeftBottom = Column.y;

	// ***** 右列 · 冻结卡锤/卡钩高亮（自 ME 设置页迁入）***** //
	Column = Right;
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Frozen hammer/hook highlight"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWaterHookHighlight, TCLocalize("Enable frozen hook highlight"), &g_Config.m_TcWaterHookHighlight, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWaterHammerHighlight, TCLocalize("Enable frozen hammer highlight"), &g_Config.m_TcWaterHammerHighlight, &Column, LineSize);
	if(g_Config.m_TcWaterHookHighlight || g_Config.m_TcWaterHammerHighlight)
	{
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWaterHammerHighlightSelf, TCLocalize("Highlight your own frozen tee and dummy"), &g_Config.m_TcWaterHammerHighlightSelf, &Column, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWaterHammerSeparateColors, TCLocalize("Separate hook and hammer colors"), &g_Config.m_TcWaterHammerSeparateColors, &Column, LineSize);
		if(g_Config.m_TcWaterHammerSeparateColors)
		{
			static CButtonContainer s_WaterHammerHookBodyColor, s_WaterHammerHookFeetColor, s_WaterHammerHammerBodyColor, s_WaterHammerHammerFeetColor;
			DoLine_ColorPicker(&s_WaterHammerHookBodyColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen hook highlight body color"), &g_Config.m_TcWaterHammerHookBodyColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcWaterHammerHookBodyColor)), false);
			DoLine_ColorPicker(&s_WaterHammerHookFeetColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen hook highlight feet color"), &g_Config.m_TcWaterHammerHookFeetColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcWaterHammerHookFeetColor)), false);
			DoLine_ColorPicker(&s_WaterHammerHammerBodyColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen hammer highlight body color"), &g_Config.m_TcWaterHammerHammerBodyColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcWaterHammerHammerBodyColor)), false);
			DoLine_ColorPicker(&s_WaterHammerHammerFeetColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen hammer highlight feet color"), &g_Config.m_TcWaterHammerHammerFeetColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcWaterHammerHammerFeetColor)), false);
		}
		else
		{
			static CButtonContainer s_WaterHammerBodyColor, s_WaterHammerFeetColor;
			DoLine_ColorPicker(&s_WaterHammerBodyColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen highlight body color"), &g_Config.m_TcWaterHammerBodyColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcWaterHammerBodyColor)), false);
			DoLine_ColorPicker(&s_WaterHammerFeetColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Frozen highlight feet color"), &g_Config.m_TcWaterHammerFeetColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcWaterHammerFeetColor)), false);
		}
	}

	// 滚动内容总框照 ME 页模式记账：两列的消费高度取最大。注意左右列都用
	// Column 副本排布，必须取副本排完后的底部，Left/Right 本体的 y 停在列顶。
	CUIRect Content = MainView;
	Content.y = ContentTop;
	Content.h = std::max(LeftBottom, Column.y) - ContentTop + Margin;
	s_ScrollRegion.AddRect(Content);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsTClientGetAssets(CUIRect MainView)
{
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	MainView.Margin(Margin, &MainView);
	CUIRect Label, Left, Right, Row, ProvidersArea, StatusCard;
	MainView.HSplitTop(HeadlineHeight, &Label, &MainView);
	Ui()->DoLabel(&Label, TCLocalize("Get assets"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(LineSize * 1.6f, &Label, &MainView);
	SLabelProperties SubHeadProps;
	SubHeadProps.m_MaxWidth = Label.w;
	Ui()->DoLabel(&Label, TCLocalize("Download community assets for your game."), EditBoxFontSize, TEXTALIGN_ML, SubHeadProps);
	MainView.HSplitTop(LineSize * 11.5f, &ProvidersArea, &StatusCard);
	ProvidersArea.VSplitMid(&Left, &Right, MarginBetweenSections);
	static CButtonContainer s_EnableDDStats, s_OpenDDStats, s_EnableDDNet, s_OpenDDNet;
	const auto Provider = [&](CUIRect View, const char *pTitle, const char *pUrl, CButtonContainer &Enable, CButtonContainer &Open, bool Community) {
		if(LiquidGlass)
		{
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), View);
			View.Margin(TClientLiquidGlass::Px(14.0f), &View);
		}
		else
		{
			View.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.22f), IGraphics::CORNER_ALL, 6.0f);
			View.Margin(12.0f, &View);
		}
		View.HSplitTop(HeadlineHeight, &Label, &View);
		Ui()->DoLabel(&Label, pTitle, HeadlineFontSize, TEXTALIGN_ML);
		View.HSplitTop(LineSize * 3, &Label, &View);
		SLabelProperties DescProps;
		DescProps.m_MaxWidth = Label.w;
		Ui()->DoLabel(&Label, TCLocalize("Skins download as tees appear in game and are cached locally."), EditBoxFontSize, TEXTALIGN_TL, DescProps);
		View.HSplitTop(LineSize, &Label, &View);
		Ui()->DoLabel(&Label, pUrl, EditBoxFontSize, TEXTALIGN_ML);
		View.HSplitTop(LineSize, nullptr, &View);
		View.HSplitTop(LineSize, &Row, &View);
		if(DoButton_Menu(&Enable, TCLocalize("Enable skin downloads"), 0, &Row))
		{
			Console()->ExecuteLine("cl_download_skins 1", IConsole::CLIENT_ID_UNSPECIFIED);
			Console()->ExecuteLine("cl_vanilla_skins_only 0", IConsole::CLIENT_ID_UNSPECIFIED);
			Console()->ExecuteLine(Community ? "cl_download_community_skins 1" : "cl_download_community_skins 0", IConsole::CLIENT_ID_UNSPECIFIED);
			if(Community)
				Console()->ExecuteLine("cl_skin_community_download_url \"https://skins.ddstats.tw/\"", IConsole::CLIENT_ID_UNSPECIFIED);
			GameClient()->m_Skins.Refresh([] {});
		}
		View.HSplitTop(MarginSmall, nullptr, &View);
		View.HSplitTop(LineSize, &Row, &View);
		if(DoButton_Menu(&Open, TCLocalize("Open provider website"), 0, &Row))
			Client()->ViewLink(Community ? "https://skins.ddstats.tw/" : "https://ddnet.org/skins/");
	};
	Provider(Left, "DDStats Tee Skins", "https://skins.ddstats.tw/", s_EnableDDStats, s_OpenDDStats, true);
	Provider(Right, "DDNet", "https://ddnet.org/skins/", s_EnableDDNet, s_OpenDDNet, false);
	StatusCard.HSplitTop(MarginBetweenSections, nullptr, &StatusCard);
	if(LiquidGlass)
	{
		CUIRect CardWrap = StatusCard;
		CardWrap.HSplitTop(LineSize * 2.8f, &CardWrap, nullptr);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), CardWrap);
		CardWrap.Margin(TClientLiquidGlass::Px(10.0f), &StatusCard);
	}
	else
	{
		CUIRect CardWrap = StatusCard;
		CardWrap.HSplitTop(LineSize * 2.8f, &CardWrap, nullptr);
		CardWrap.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.22f), IGraphics::CORNER_ALL, 6.0f);
		CardWrap.Margin(8.0f, &StatusCard);
	}
	const auto Stats = GameClient()->m_Skins.DownloadStats();
	const size_t Total = Stats.m_NumPending + Stats.m_NumLoading + Stats.m_NumLoaded + Stats.m_NumError + Stats.m_NumNotFound;
	const size_t Complete = Stats.m_NumLoaded + Stats.m_NumError + Stats.m_NumNotFound;
	char aStatus[256];
	str_format(aStatus, sizeof(aStatus), TCLocalize("Progress for encountered skins: %d%% (%d requested)"), Total == 0 ? 0 : (int)(100 * Complete / Total), (int)Total);
	StatusCard.HSplitTop(LineSize, &Label, &StatusCard);
	Ui()->DoLabel(&Label, aStatus, EditBoxFontSize, TEXTALIGN_ML);
	str_format(aStatus, sizeof(aStatus), TCLocalize("Active downloads: %d / 2   Ready: %d   Failed: %d"), (int)Stats.m_NumLoading, (int)Stats.m_NumLoaded, (int)(Stats.m_NumError + Stats.m_NumNotFound));
	StatusCard.HSplitTop(LineSize, &Label, &StatusCard);
	Ui()->DoLabel(&Label, aStatus, EditBoxFontSize, TEXTALIGN_ML);
}

void CMenus::RenderSettingsTClientGradient(CUIRect MainView)
{
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	CUIRect LeftView, RightView, Button, Label;
	MainView.Margin(Margin, &MainView);
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	if(LiquidGlass)
	{
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), LeftView);
		LeftView.Margin(TClientLiquidGlass::Px(12.0f), &LeftView);
	}
	else
	{
		LeftView.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.22f), IGraphics::CORNER_ALL, 6.0f);
		LeftView.Margin(10.0f, &LeftView);
	}

	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Gradient settings"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcGradientName, TCLocalize("Nickname gradient"), &g_Config.m_TcGradientName, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcGradientClan, TCLocalize("Clan gradient"), &g_Config.m_TcGradientClan, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcGradientSkin, TCLocalize("Skin gradient"), &g_Config.m_TcGradientSkin, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcGradientEverything, TCLocalize("All text gradient"), &g_Config.m_TcGradientEverything, &LeftView, LineSize);

	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Ui()->DoScrollbarOption(&g_Config.m_TcGradientAnimateSpeed, &g_Config.m_TcGradientAnimateSpeed, &Button, TCLocalize("Animation speed"), 1, 100, &CUi::ms_LinearScrollbarScale, 0, "%");

	{
		static std::vector<CButtonContainer> s_vModeButtons = {{}, {}, {}};
		int Value = g_Config.m_TcGradientMode;
		if(DoLine_RadioMenu(LeftView, TCLocalize("Color mode"), s_vModeButtons,
			   {TCLocalize("Skin colors"), TCLocalize("Custom"), TCLocalize("Rainbow")},
			   {0, 1, 2}, Value))
			g_Config.m_TcGradientMode = Value;
	}

	{
		static std::vector<CButtonContainer> s_vTargetButtons = {{}, {}, {}};
		int Value = g_Config.m_TcGradientTarget;
		if(DoLine_RadioMenu(LeftView, TCLocalize("Apply to"), s_vTargetButtons,
			   {TCLocalize("Own"), TCLocalize("Others"), TCLocalize("All")},
			   {0, 1, 2}, Value))
			g_Config.m_TcGradientTarget = Value;
	}

	if(g_Config.m_TcGradientMode == (int)ETClientGradientMode::CUSTOM)
	{
		static std::vector<CButtonContainer> s_vColorCountButtons = {{}, {}, {}};
		int Value = g_Config.m_TcGradientColorCount;
		if(DoLine_RadioMenu(LeftView, TCLocalize("Color count"), s_vColorCountButtons,
			   {"2", "3", "4"}, {2, 3, 4}, Value))
			g_Config.m_TcGradientColorCount = Value;

		static CButtonContainer s_aColorResetButtons[4];
		unsigned *apColors[] = {
			&g_Config.m_TcGradientColor1,
			&g_Config.m_TcGradientColor2,
			&g_Config.m_TcGradientColor3,
			&g_Config.m_TcGradientColor4};
		const unsigned aDefaults[] = {
			DefaultConfig::TcGradientColor1,
			DefaultConfig::TcGradientColor2,
			DefaultConfig::TcGradientColor3,
			DefaultConfig::TcGradientColor4};
		const char *apLabels[] = {
			TCLocalize("Color 1"),
			TCLocalize("Color 2"),
			TCLocalize("Color 3"),
			TCLocalize("Color 4")};
		for(int i = 0; i < g_Config.m_TcGradientColorCount; ++i)
		{
			DoLine_ColorPicker(&s_aColorResetButtons[i], ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &LeftView,
				apLabels[i], apColors[i], color_cast<ColorRGBA>(ColorHSLA(aDefaults[i], true)), false, nullptr, true);
		}
	}

	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	static CButtonContainer s_ResetGradientButton;
	if(DoButton_Menu(&s_ResetGradientButton, TCLocalize("Reset gradient settings"), 0, &Button))
	{
		g_Config.m_TcGradientName = DefaultConfig::TcGradientName;
		g_Config.m_TcGradientClan = DefaultConfig::TcGradientClan;
		g_Config.m_TcGradientSkin = DefaultConfig::TcGradientSkin;
		g_Config.m_TcGradientEverything = DefaultConfig::TcGradientEverything;
		g_Config.m_TcGradientMode = DefaultConfig::TcGradientMode;
		g_Config.m_TcGradientTarget = DefaultConfig::TcGradientTarget;
		g_Config.m_TcGradientAnimateSpeed = DefaultConfig::TcGradientAnimateSpeed;
		g_Config.m_TcGradientColorCount = DefaultConfig::TcGradientColorCount;
		g_Config.m_TcGradientColor1 = DefaultConfig::TcGradientColor1;
		g_Config.m_TcGradientColor2 = DefaultConfig::TcGradientColor2;
		g_Config.m_TcGradientColor3 = DefaultConfig::TcGradientColor3;
		g_Config.m_TcGradientColor4 = DefaultConfig::TcGradientColor4;
	}

	RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("Preview"), HeadlineFontSize, TEXTALIGN_ML);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	if(LiquidGlass)
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), RightView);
	else
		RightView.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	RightView.Margin(Margin, &RightView);

	const int ClientId = GameClient()->m_Snap.m_LocalClientId;
	const float Phase = CTClientGradient::AnimatePhase(Client()->GlobalTime());
	CTeeRenderInfo PreviewInfo;
	if(ClientId >= 0 && ClientId < MAX_CLIENTS)
	{
		PreviewInfo = GameClient()->m_aClients[ClientId].m_RenderInfo;
	}
	else
	{
		const CSkin *pSkin = GameClient()->m_Skins.Find("default");
		PreviewInfo.Apply(pSkin);
		PreviewInfo.ApplyColors(false, 0, 0);
	}

	// 皮肤模式取基础肤色（渐变组件缓存了未动画前的原色），避免预览被本帧渐变污染。
	ColorRGBA SkinBody;
	ColorRGBA SkinFeet;
	CTClientGradient::GetSkinToneColors(ClientId, GameClient(), SkinBody, SkinFeet);

	const auto PreviewSplits = [&](const char *pText) {
		if(g_Config.m_TcGradientMode == (int)ETClientGradientMode::SKIN)
			return CTClientGradient::BuildAnimatedColorSplits(pText, SkinBody, SkinFeet, Phase);
		return CTClientGradient::BuildAnimatedTextSplits(pText, ClientId, GameClient(), Phase);
	};
	const auto RenderPreviewText = [&](CUIRect &View, const char *pText, bool Enabled, float Size) {
		CUIRect Row;
		View.HSplitTop(Size + MarginSmall, &Row, &View);
		CTextCursor Cursor;
		Cursor.SetPosition(vec2(Row.x + (Row.w - TextRender()->TextWidth(Size, pText)) / 2.0f, Row.y));
		Cursor.m_FontSize = Size;
		if(Enabled)
			Cursor.m_vColorSplits = PreviewSplits(pText);
		TextRender()->TextEx(&Cursor, pText);
	};

	RenderPreviewText(RightView, TCLocalize("Gradient nickname preview"), g_Config.m_TcGradientName != 0, 20.0f);
	RenderPreviewText(RightView, TCLocalize("Gradient clan preview"), g_Config.m_TcGradientClan != 0, 14.0f);
	RenderPreviewText(RightView, TCLocalize("All text preview"), g_Config.m_TcGradientEverything != 0, 12.0f);

	if(g_Config.m_TcGradientSkin)
	{
		ColorRGBA Body;
		ColorRGBA Feet;
		CTClientGradient::GetAnimatedEndpointColors(ClientId, GameClient(), Phase, Body, Feet);
		PreviewInfo.m_ColorBody = Body;
		PreviewInfo.m_ColorFeet = Feet;
		PreviewInfo.m_CustomColoredSkin = true;
		CTClientGradient::ApplySixupColors(PreviewInfo, Body, Feet);
	}

	PreviewInfo.m_Size = 96.0f;
	const CAnimState *pIdleState = CAnimState::GetIdle();
	vec2 OffsetToMid;
	CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &PreviewInfo, OffsetToMid);
	const vec2 TeePosition(RightView.x + RightView.w / 2.0f, RightView.y + 70.0f + OffsetToMid.y);
	const bool WhiteFeet = g_Config.m_TcWhiteFeet != 0;
	g_Config.m_TcWhiteFeet = 0;
	RenderTools()->RenderTee(pIdleState, &PreviewInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), TeePosition);
	g_Config.m_TcWhiteFeet = WhiteFeet ? 1 : 0;

	CUIRect Note = RightView;
	Note.VMargin(8.0f, &Note);
	Note.y = TeePosition.y + 60.0f;
	Note.h = 70.0f;
	SLabelProperties NoteProps;
	NoteProps.m_MaxWidth = Note.w;
	Ui()->DoLabel(&Note, TCLocalize("Player target only affects nicknames, clans and skins. All text gradient is global."), 12.0f, TEXTALIGN_TC, NoteProps);
}

void CMenus::RenderSettingsTClientSettings(CUIRect MainView)
{
	CUIRect Column, LeftView, RightView, Button, Label;

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ForceShowScrollbar = true;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	static std::vector<CUIRect> s_SectionBoxes;
	const float ScrollOffset = MainView.y;
	static float s_PrevScrollOffset = 0.0f;

	MainView.VSplitRight(5.0f, &MainView, nullptr); // Padding for scrollbar
	MainView.VSplitLeft(5.0f, nullptr, &MainView); // Padding for scrollbar

	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);

	const bool LiquidGlassCards = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	for(CUIRect &Section : s_SectionBoxes)
	{
		if(Section.w <= 0.0f || Section.h <= 0.0f)
			continue;
		float Padding = MarginBetweenViews * 0.6666f;
		Section.w += Padding;
		Section.h += Padding;
		Section.x -= Padding * 0.5f;
		Section.y -= Padding * 0.5f;
		Section.y -= s_PrevScrollOffset - ScrollOffset;
		if(LiquidGlassCards)
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), Section);
		else
			Section.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	}
	s_PrevScrollOffset = ScrollOffset;
	s_SectionBoxes.clear();

	// ***** LeftView ***** //
	Column = LeftView;

	// ***** Visual Miscellaneous ***** //
	Column.HSplitTop(Margin, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Visual"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	static std::vector<const char *> s_FontDropDownNames = {};
	static CUi::SDropDownState s_FontDropDownState;
	static CScrollRegion s_FontDropDownScrollRegion;
	s_FontDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_FontDropDownScrollRegion;
	s_FontDropDownState.m_SelectionPopupContext.m_SpecialFontRenderMode = true;
	int FontSelectedOld = -1;
	for(size_t i = 0; i < TextRender()->GetCustomFaces()->size(); ++i)
	{
		if(s_FontDropDownNames.size() != TextRender()->GetCustomFaces()->size())
			s_FontDropDownNames.push_back(TextRender()->GetCustomFaces()->at(i).c_str());

		if(str_find_nocase(g_Config.m_TcCustomFont, TextRender()->GetCustomFaces()->at(i).c_str()))
			FontSelectedOld = i;
	}
	CUIRect FontDropDownRect, FontDirectory;
	Column.HSplitTop(LineSize, &FontDropDownRect, &Column);
	FontDropDownRect.VSplitLeft(100.0f, &Label, &FontDropDownRect);
	FontDropDownRect.VSplitRight(20.0f, &FontDropDownRect, &FontDirectory);
	FontDropDownRect.VSplitRight(MarginSmall, &FontDropDownRect, nullptr);

	Ui()->DoLabel(&Label, TCLocalize("Custom Font: "), FontSize, TEXTALIGN_ML);
	const int FontSelectedNew = Ui()->DoDropDown(&FontDropDownRect, FontSelectedOld, s_FontDropDownNames.data(), s_FontDropDownNames.size(), s_FontDropDownState);
	if(FontSelectedOld != FontSelectedNew)
	{
		str_copy(g_Config.m_TcCustomFont, s_FontDropDownNames[FontSelectedNew]);
		TextRender()->SetCustomFace(g_Config.m_TcCustomFont);

		// Attempt to reset all the containers
		TextRender()->OnPreWindowResize();
		GameClient()->OnWindowResize();
		GameClient()->Editor()->OnWindowResize();
		TextRender()->OnWindowResize();
		GameClient()->m_MapImages.SetTextureScale(101);
		GameClient()->m_MapImages.SetTextureScale(g_Config.m_ClTextEntitiesSize);
	}

	// 全局字体字号：所有游戏内文本按百分比缩放；改动后重建文本容器立即生效
	Column.HSplitTop(LineSize, &Button, &Column);
	static int s_LastFontSize = g_Config.m_TcFontSize;
	Ui()->DoScrollbarOption(&g_Config.m_TcFontSize, &g_Config.m_TcFontSize, &Button, TCLocalize("Font size"), 50, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcUiScale, &g_Config.m_TcUiScale, &Button, TCLocalize("UI scale"), 50, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
	if(s_LastFontSize != g_Config.m_TcFontSize)
	{
		s_LastFontSize = g_Config.m_TcFontSize;
		TextRender()->OnPreWindowResize();
		GameClient()->OnWindowResize();
		GameClient()->Editor()->OnWindowResize();
		TextRender()->OnWindowResize();
	}

	static CButtonContainer s_FontDirectoryId;
	if(Ui()->DoButton_FontIcon(&s_FontDirectoryId, FontIcon::FOLDER, 0, &FontDirectory, IGraphics::CORNER_ALL))
	{
		Storage()->CreateFolder("tclient", IStorage::TYPE_SAVE);
		Storage()->CreateFolder("tclient/fonts", IStorage::TYPE_SAVE);
		char aBuf[IO_MAX_PATH_LENGTH];
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, "tclient/fonts", aBuf, sizeof(aBuf));
		Client()->ViewFile(aBuf);
	}

	CUIRect TinyTeeConfig;
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);

	{
		Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
		static std::vector<const char *> s_DropDownNames;
		s_DropDownNames = {TCLocalize("Normal", "Hammer Mode"), TCLocalize("Rotate with cursor", "Hammer Mode"), TCLocalize("Rotate with cursor like gun", "Hammer Mode")};
		static CUi::SDropDownState s_DropDownState;
		static CScrollRegion s_DropDownScrollRegion;
		s_DropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_DropDownScrollRegion;
		CUIRect DropDownRect;
		Column.HSplitTop(LineSize, &DropDownRect, &Column);
		DropDownRect.VSplitLeft(120.0f, &Label, &DropDownRect);
		Ui()->DoLabel(&Label, TCLocalize("Hammer Mode: "), FontSize, TEXTALIGN_ML);
		g_Config.m_TcHammerRotatesWithCursor = Ui()->DoDropDown(&DropDownRect, g_Config.m_TcHammerRotatesWithCursor, s_DropDownNames.data(), s_DropDownNames.size(), s_DropDownState);
		Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	}

	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcCursorScale, &g_Config.m_TcCursorScale, &Button, TCLocalize("Ingame cursor scale"), 0, 500, &CUi::ms_LinearScrollbarScale, 0, "%");

	Column.HSplitTop(LineSize, &Button, &Column);
	if(g_Config.m_TcAnimateWheelTime > 0)
		Ui()->DoScrollbarOption(&g_Config.m_TcAnimateWheelTime, &g_Config.m_TcAnimateWheelTime, &Button, TCLocalize("Wheel animate"), 0, 1000, &CUi::ms_LinearScrollbarScale, 0, "ms");
	else
		Ui()->DoScrollbarOption(&g_Config.m_TcAnimateWheelTime, &g_Config.m_TcAnimateWheelTime, &Button, TCLocalize("Wheel animate"), 0, 1000, &CUi::ms_LinearScrollbarScale, 0, "ms (off)");

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNameplatePingCircle, TCLocalize("Show ping colored circle in nameplates"), &g_Config.m_TcNameplatePingCircle, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNameplateCountry, TCLocalize("Show country flags in nameplates"), &g_Config.m_TcNameplateCountry, &Column, LineSize);
	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRenderNameplateSpec, TCLocalize("Hide nameplates in spec"), &g_Config.m_TcRenderNameplateSpec, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNameplateSkins, TCLocalize("Show skin names in nameplate"), &g_Config.m_TcNameplateSkins, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcShowSettingsGear, TCLocalize("Show a gear above players who have the settings menu open"), &g_Config.m_TcShowSettingsGear, &Column, LineSize);
	if(g_Config.m_TcShowSettingsGear)
	{
		static CButtonContainer s_SettingsGearColor;
		DoLine_ColorPicker(&s_SettingsGearColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Settings gear color"), &g_Config.m_TcSettingsGearColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcSettingsGearColor)), false);
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_ClFreezeStars, TCLocalize("Freeze stars"), &g_Config.m_ClFreezeStars, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcColorFreeze, TCLocalize("Colored frozen tee skins"), &g_Config.m_TcColorFreeze, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFrozenKatana, TCLocalize("Show katan on frozen players"), &g_Config.m_TcFrozenKatana, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRenderWeaponsAsGun, TCLocalize("Render weapons as the gun sprite"), &g_Config.m_TcRenderWeaponsAsGun, &Column, LineSize);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWhiteFeet, TCLocalize("Render all custom colored feet as white feet skin"), &g_Config.m_TcWhiteFeet, &Column, LineSize);
	CUIRect FeetBox;
	Column.HSplitTop(LineSize + MarginExtraSmall, &FeetBox, &Column);
	if(g_Config.m_TcWhiteFeet)
	{
		FeetBox.HSplitTop(MarginExtraSmall, nullptr, &FeetBox);
		FeetBox.VSplitMid(&FeetBox, nullptr);
		static CLineInput s_WhiteFeet(g_Config.m_TcWhiteFeetSkin, sizeof(g_Config.m_TcWhiteFeetSkin));
		s_WhiteFeet.SetEmptyText("x_ninja");
		Ui()->DoEditBox(&s_WhiteFeet, &FeetBox, EditBoxFontSize);
	}

	{
		static std::vector<CButtonContainer> s_vButtonContainers = {{}, {}, {}};
		int Value = g_Config.m_TcTinyTees ? (g_Config.m_TcTinyTeesOthers ? 2 : 1) : 0;
		if(DoLine_RadioMenu(Column, TCLocalize("Tiny Tees"),
			   s_vButtonContainers,
			   {Localize("None"), Localize("Own"), Localize("All")},
			   {0, 1, 2},
			   Value))
		{
			g_Config.m_TcTinyTees = Value > 0 ? 1 : 0;
			g_Config.m_TcTinyTeesOthers = Value > 1 ? 1 : 0;
		}
		Column.HSplitTop(LineSize, &TinyTeeConfig, &Column);
		if(g_Config.m_TcTinyTees > 0)
			Ui()->DoScrollbarOption(&g_Config.m_TcTinyTeeSize, &g_Config.m_TcTinyTeeSize, &TinyTeeConfig, TCLocalize("Tiny Tee Size"), 85, 115);
	}

	{
		static std::vector<CButtonContainer> s_vButtonContainers = {{}, {}, {}};
		int Value = g_Config.m_TcFakeCtfFlags;
		if(DoLine_RadioMenu(Column, TCLocalize("Fake CTF flags"),
			   s_vButtonContainers,
			   {Localize("None"), Localize("Red"), Localize("Blue")},
			   {0, 1, 2},
			   Value))
		{
			g_Config.m_TcFakeCtfFlags = Value;
		}
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMovingTilesEntities, TCLocalize("Show moving tiles in entities"), &g_Config.m_TcMovingTilesEntities, &Column, LineSize);

	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Input ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Input"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFastInput, TCLocalize("Fast Input (reduced visual delay)"), &g_Config.m_TcFastInput, &Column, LineSize);

	// 快速输入模式选择（照 alpha 客户端顺序：Tater/Ancient/Next/Meow/Snow/Salatik/F，对应 mode 0/6/3/1/2/5/7；
	// 8~11 = BestClient 四模式 Best/Saiko/Delta/Cloud，接在 F 后；12~14 = Light/Azure/BCL-Ancient；
		// 15/16 = Fast (JuKKi)/NovaPilot；17=Tater+、18=Meow+、19=NovaPilot+、20=Cloud+ 追加在末尾；mode 4 历史空位不出现）
		{
			static const std::vector<int> s_vModeValues = {0, 6, 3, 1, 2, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
			static std::vector<const char *> s_vModeNames;
			s_vModeNames = {TCLocalize("Tater"), TCLocalize("Ancient"), TCLocalize("Next"), TCLocalize("Meow"), TCLocalize("Snow"), TCLocalize("Salatik"), TCLocalize("F"), TCLocalize("Best"), TCLocalize("Saiko"), TCLocalize("Delta"), TCLocalize("Cloud"), TCLocalize("Light"), TCLocalize("Azure"), TCLocalize("BestClient-Light Ancient"), TCLocalize("Fast (JuKKi)"), TCLocalize("NovaPilot"), TCLocalize("Tater+"), TCLocalize("Meow+"), TCLocalize("NovaPilot+"), TCLocalize("Cloud+")};

		static CUi::SDropDownState s_ModeDropDownState;
		static CScrollRegion s_ModeDropDownScrollRegion;
		s_ModeDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_ModeDropDownScrollRegion;

		// 未知值（如 mode 4）保持未选中，不因打开设置而改写配置。
		int ModeSelectedOld = -1;
		for(int i = 0; i < (int)s_vModeValues.size(); ++i)
		{
			if(s_vModeValues[i] == g_Config.m_TcFastInputMode)
			{
				ModeSelectedOld = i;
				break;
			}
		}

		CUIRect ModeDropDownRect;
		Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
		Column.HSplitTop(LineSize, &ModeDropDownRect, &Column);
		ModeDropDownRect.VSplitLeft(120.0f, &Label, &ModeDropDownRect);
		Ui()->DoLabel(&Label, TCLocalize("Fast input mode"), FontSize, TEXTALIGN_ML);
		const int ModeSelectedNew = Ui()->DoDropDown(&ModeDropDownRect, ModeSelectedOld, s_vModeNames.data(), s_vModeNames.size(), s_ModeDropDownState);
		if(ModeSelectedNew >= 0 && ModeSelectedNew < (int)s_vModeValues.size())
			g_Config.m_TcFastInputMode = s_vModeValues[ModeSelectedNew];
		Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	}

	const int FastInputMode = g_Config.m_TcFastInputMode;
	if(g_Config.m_TcFastInput)
	{
		// 各模式保留独立单位；UI 范围与配置允许范围不一定相同。
		switch(FastInputMode)
		{
		case 0: // Tater：预测量 ms
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcFastInputAmount, &g_Config.m_TcFastInputAmount, &Button, TCLocalize("Amount"), 1, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			break;
		case 1: // Meow：原生 float tick，0.0~5.0
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderFloat(&g_Config.m_TcMeowInput, &g_Config.m_TcMeowInput, &Button, TCLocalize("Fast Input Amount"), 0.0f, 5.0f, 0.05f, " tick");
			break;
		case 18: // Meow+：独立原生 float tick，0.0~5.0
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderFloat(&g_Config.m_TcMeowPlusInput, &g_Config.m_TcMeowPlusInput, &Button, TCLocalize("Fast Input Amount"), 0.0f, 5.0f, 0.05f, " tick");
			break;
		case 2: // Snow：Fast Input Amount（/100）+ Hook Amount(ms) + others
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcSnowInput, &g_Config.m_TcSnowInput, &Button, TCLocalize("Fast Input Amount"), 0, 500, 100, "");
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcSnowInputHookAmountEnabled, TCLocalize("Hook amount (another hook logic)"), &g_Config.m_TcSnowInputHookAmountEnabled, &Column, LineSize);
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcSnowInputHookAmount, &g_Config.m_TcSnowInputHookAmount, &Button, TCLocalize("Hook Amount"), 1, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			break;
		case 3: // Next：Next input（/100，ticks）
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcNextInput, &g_Config.m_TcNextInput, &Button, TCLocalize("Next input"), 0, 500, 100, " ticks");
			break;
		case 5: // Salatik：预测偏移（/100）+ 插值模式 + 延迟补偿
		{
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcSalatikInputOffset, &g_Config.m_TcSalatikInputOffset, &Button, TCLocalize("Prediction offset"), 0, 1000, 100, " ticks");
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcSalatikInputSmoothing, &g_Config.m_TcSalatikInputSmoothing, &Button, TCLocalize("Smoothing strength"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "%");
			static std::vector<const char *> s_vInterpolationNames;
			s_vInterpolationNames = {TCLocalize("Linear"), TCLocalize("Cubic"), TCLocalize("Smooth")};
			static CUi::SDropDownState s_InterpolationDropDownState;
			static CScrollRegion s_InterpolationDropDownScrollRegion;
			s_InterpolationDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_InterpolationDropDownScrollRegion;
			CUIRect InterpolationDropDownRect;
			Column.HSplitTop(LineSize, &InterpolationDropDownRect, &Column);
			InterpolationDropDownRect.VSplitLeft(120.0f, &Label, &InterpolationDropDownRect);
			Ui()->DoLabel(&Label, TCLocalize("Interpolation"), FontSize, TEXTALIGN_ML);
			// 下拉索引 0/1/2 对应 alpha 的插值模式 1/2/3。
			const int InterpolationSelectedOld = std::clamp(g_Config.m_TcSalatikInputInterpolation, 1, 3) - 1;
			const int InterpolationSelectedNew = Ui()->DoDropDown(&InterpolationDropDownRect, InterpolationSelectedOld, s_vInterpolationNames.data(), s_vInterpolationNames.size(), s_InterpolationDropDownState);
			if(InterpolationSelectedNew >= 0 && InterpolationSelectedNew < (int)s_vInterpolationNames.size())
				g_Config.m_TcSalatikInputInterpolation = InterpolationSelectedNew + 1;
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcSalatikInputLatencyComp, &g_Config.m_TcSalatikInputLatencyComp, &Button, TCLocalize("Latency comp"), 0, 50, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "");
			break;
		}
		case 6: // Ancient：预测量 ms
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcAncientInput, &g_Config.m_TcAncientInput, &Button, TCLocalize("Amount"), 1, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			break;
		case 7: // F：F input（/1000，ticks）
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcFInput, &g_Config.m_TcFInput, &Button, TCLocalize("F input"), 0, 5000, 1000, " ticks");
			break;
		case 8: // Best：公式与 Salatik 同构（自 BestClient 移植），换 Best 的 cvar
		{
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcBestInput, &g_Config.m_TcBestInput, &Button, TCLocalize("Prediction offset"), 0, 1000, 100, " ticks");
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcBestInputSmoothing, &g_Config.m_TcBestInputSmoothing, &Button, TCLocalize("Smoothing strength"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "%");
			static std::vector<const char *> s_vBestInterpolationNames;
			s_vBestInterpolationNames = {TCLocalize("Linear"), TCLocalize("Cubic"), TCLocalize("Smooth")};
			static CUi::SDropDownState s_BestInterpolationDropDownState;
			static CScrollRegion s_BestInterpolationScrollRegion;
			s_BestInterpolationDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_BestInterpolationScrollRegion;
			CUIRect BestInterpolationDropDownRect;
			Column.HSplitTop(LineSize, &BestInterpolationDropDownRect, &Column);
			BestInterpolationDropDownRect.VSplitLeft(120.0f, &Label, &BestInterpolationDropDownRect);
			Ui()->DoLabel(&Label, TCLocalize("Interpolation"), FontSize, TEXTALIGN_ML);
			const int BestInterpolationSelectedOld = std::clamp(g_Config.m_TcBestInputInterpolation, 1, 3) - 1;
			const int BestInterpolationSelectedNew = Ui()->DoDropDown(&BestInterpolationDropDownRect, BestInterpolationSelectedOld, s_vBestInterpolationNames.data(), s_vBestInterpolationNames.size(), s_BestInterpolationDropDownState);
			if(BestInterpolationSelectedNew >= 0 && BestInterpolationSelectedNew < (int)s_vBestInterpolationNames.size())
				g_Config.m_TcBestInputInterpolation = BestInterpolationSelectedNew + 1;
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcBestInputLatencyComp, &g_Config.m_TcBestInputLatencyComp, &Button, TCLocalize("Latency comp"), 0, 50, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "");
			break;
		}
		case 9: // Saiko：Saiko input（/100，ticks）
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcSaikoInput, &g_Config.m_TcSaikoInput, &Button, TCLocalize("Saiko input"), 0, 500, 100, " ticks");
			break;
		case 10: // Delta：Delta input（/100，ticks）
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcDeltaInput, &g_Config.m_TcDeltaInput, &Button, TCLocalize("Delta input"), 0, 500, 100, " ticks");
			break;
		case 11: // Cloud：Cloud input（/100，ticks）
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcCloudInput, &g_Config.m_TcCloudInput, &Button, TCLocalize("Cloud input"), 0, 500, 100, " ticks");
			break;
		case 20: // Cloud+：独立百分之一 tick 设置
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcCloudPlusInput, &g_Config.m_TcCloudPlusInput, &Button, TCLocalize("Cloud+ input"), 0, 500, 100, " ticks");
			break;
		case 12:
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcLightInput, &g_Config.m_TcLightInput, &Button, TCLocalize("Fast Input Amount"), 0, 500, 100, " ticks");
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcLightInputHook, TCLocalize("Hook amount (another hook logic)"), &g_Config.m_TcLightInputHook, &Column, LineSize);
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcLightInputHookAmount, &g_Config.m_TcLightInputHookAmount, &Button, TCLocalize("Hook Amount"), 1, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			break;
		case 13:
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcAzureInput, &g_Config.m_TcAzureInput, &Button, TCLocalize("Fast Input Amount"), 0, 500, 100, " ticks");
			break;
		case 14:
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcLightAncientInput, &g_Config.m_TcLightAncientInput, &Button, TCLocalize("Amount"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			break;
		case 15: // Fast (JuKKi)：千分之一 tick（/1000）
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithDividedValue(&g_Config.m_TcJukkiInput, &g_Config.m_TcJukkiInput, &Button, TCLocalize("Fast Input Amount"), 0, 5000, 1000, " ticks");
			break;
			case 16: // NovaPilot：百分之一 tick（/100）+ 自适应管线开关（对齐 Nova def=1）
				Column.HSplitTop(LineSize, &Button, &Column);
				DoSliderWithDividedValue(&g_Config.m_TcNovapilotInput, &g_Config.m_TcNovapilotInput, &Button, TCLocalize("Fast Input Amount"), 0, 300, 100, " ticks");
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotJitter, TCLocalize("Adaptive jitter"), &g_Config.m_TcNovapilotJitter, &Column, LineSize);
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotCurved, TCLocalize("Curved rendering"), &g_Config.m_TcNovapilotCurved, &Column, LineSize);
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotClamp, TCLocalize("Reject freeze tiles"), &g_Config.m_TcNovapilotClamp, &Column, LineSize);
				break;
			case 19: // NovaPilot+：独立保存 NovaPilot 设置，默认行为与 NovaPilot 相同
				Column.HSplitTop(LineSize, &Button, &Column);
				DoSliderWithDividedValue(&g_Config.m_TcNovapilotPlusInput, &g_Config.m_TcNovapilotPlusInput, &Button, TCLocalize("Fast Input Amount"), 0, 300, 100, " ticks");
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotPlusJitter, TCLocalize("Adaptive jitter"), &g_Config.m_TcNovapilotPlusJitter, &Column, LineSize);
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotPlusCurved, TCLocalize("Curved rendering"), &g_Config.m_TcNovapilotPlusCurved, &Column, LineSize);
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotPlusClamp, TCLocalize("Reject freeze tiles"), &g_Config.m_TcNovapilotPlusClamp, &Column, LineSize);
				break;
			case 17: // Tater+：独立毫秒量，不改原版 Tater 设置

			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_TcTaterPlusInput, &g_Config.m_TcTaterPlusInput, &Button, TCLocalize("Amount"), 1, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			Column.HSplitTop(LineSize, &Label, &Column);
			Ui()->DoLabel(&Label, TCLocalize("Visual protection does not change server rules."), FontSize, TEXTALIGN_ML);
			break;
		default:
			Column.HSplitTop(LineSize, nullptr, &Column);
			break;
		}

		// 各模式的 others 开关
		Column.HSplitTop(MarginSmall, nullptr, &Column);
		switch(FastInputMode)
		{
		case 0: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFastInputOthers, TCLocalize("Fast Input others"), &g_Config.m_TcFastInputOthers, &Column, LineSize); break;
		case 1: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMeowInputOthers, TCLocalize("Extra tick other tees"), &g_Config.m_TcMeowInputOthers, &Column, LineSize); break;
		case 18: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMeowPlusInputOthers, TCLocalize("Extra tick other tees"), &g_Config.m_TcMeowPlusInputOthers, &Column, LineSize); break;
		case 2: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcSnowInputOthers, TCLocalize("Snow Input others"), &g_Config.m_TcSnowInputOthers, &Column, LineSize); break;
		case 3: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNextInputOthers, TCLocalize("Next others"), &g_Config.m_TcNextInputOthers, &Column, LineSize); break;
		case 5: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcSalatikInputOthers, TCLocalize("Salatik input others"), &g_Config.m_TcSalatikInputOthers, &Column, LineSize); break;
		case 6:
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAncientInputOthers, TCLocalize("Ancient input others"), &g_Config.m_TcAncientInputOthers, &Column, LineSize);
			if(g_Config.m_TcAncientInputOthers)
			{
				Column.HSplitTop(LineSize, &Button, &Column);
				DoSliderWithScaledValue(&g_Config.m_TcAncientInputOthersAmount, &g_Config.m_TcAncientInputOthersAmount, &Button, TCLocalize("Others prediction amount"), 0, 40, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			}
			break;
		case 7: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFInputOthers, TCLocalize("f input others"), &g_Config.m_TcFInputOthers, &Column, LineSize); break;
		case 8: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcBestInputOthers, TCLocalize("Best input others"), &g_Config.m_TcBestInputOthers, &Column, LineSize); break;
		case 9: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcSaikoInputOthers, TCLocalize("Saiko input others"), &g_Config.m_TcSaikoInputOthers, &Column, LineSize); break;
		case 10: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcDeltaInputOthers, TCLocalize("Delta input others"), &g_Config.m_TcDeltaInputOthers, &Column, LineSize); break;
		case 11: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcCloudInputOthers, TCLocalize("Cloud input others"), &g_Config.m_TcCloudInputOthers, &Column, LineSize); break;
		case 12: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcLightInputOthers, TCLocalize("Light input others"), &g_Config.m_TcLightInputOthers, &Column, LineSize); break;
		case 13: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAzureInputOthers, TCLocalize("Azure input others"), &g_Config.m_TcAzureInputOthers, &Column, LineSize); break;
		case 14:
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcLightAncientInputOthers, TCLocalize("Ancient input others"), &g_Config.m_TcLightAncientInputOthers, &Column, LineSize);
			if(g_Config.m_TcLightAncientInputOthers)
			{
				Column.HSplitTop(LineSize, &Button, &Column);
				DoSliderWithScaledValue(&g_Config.m_TcLightAncientInputOthersAmount, &g_Config.m_TcLightAncientInputOthersAmount, &Button, TCLocalize("Others prediction amount"), 0, 100, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
			}
			break;
		case 15: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcJukkiInputOthers, TCLocalize("Extra tick other tees"), &g_Config.m_TcJukkiInputOthers, &Column, LineSize); break;
			case 16: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotInputOthers, TCLocalize("NovaPilot input others"), &g_Config.m_TcNovapilotInputOthers, &Column, LineSize); break;
			case 19: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNovapilotPlusInputOthers, TCLocalize("NovaPilot+ input others"), &g_Config.m_TcNovapilotPlusInputOthers, &Column, LineSize); break;
			case 17: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTaterPlusInputOthers, TCLocalize("Tater+ input others"), &g_Config.m_TcTaterPlusInputOthers, &Column, LineSize); break;
			case 20: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcCloudPlusInputOthers, TCLocalize("Cloud+ input others"), &g_Config.m_TcCloudPlusInputOthers, &Column, LineSize); break;

		default: Column.HSplitTop(LineSize, nullptr, &Column); break;
		}
	}
	else
	{
		Column.HSplitTop(LineSize, nullptr, &Column);
	}

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_ClSubTickAiming, TCLocalize("Sub-Tick aiming"), &g_Config.m_ClSubTickAiming, &Column, LineSize);
	if(!g_Config.m_ClSubTickAiming)
	{
		if(FastInputMode == 17)
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTaterPlusRepredictHook, TCLocalize("Tater+ hook direction reprediction (may lag)"), &g_Config.m_TcTaterPlusRepredictHook, &Column, LineSize);
		else
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFastInputRepredictHook, TCLocalize("Repredict on mid-tick hook direction change (may lag)"), &g_Config.m_TcFastInputRepredictHook, &Column, LineSize);
	}
	// TClient: 对齐 Nova nc_input_linear_visual——独立于快速输入模式的线性视觉插值（纯视觉，默认关）
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcInputLinearVisual, TCLocalize("Linear visual interpolation"), &g_Config.m_TcInputLinearVisual, &Column, LineSize);
	// TClient: 对齐 Nova nc_hook_visual_pull——本地钩拉视觉强度（纯视觉，100=原生）
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcHookPullVisual, &g_Config.m_TcHookPullVisual, &Button, TCLocalize("Hook pull visual intensity"), 50, 200, &CUi::ms_LinearScrollbarScale, 0, "%");

	// A little extra spacing because these are multi line
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Anti Latency Tools ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Anti Latency Tools"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_ClPredictionMargin, &g_Config.m_ClPredictionMargin, &Button, TCLocalize("Prediction Margin"), 10, 75, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
	// 按本地延迟和抖动调整余量，关闭或离线时恢复原值。
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAutoMargin, TCLocalize("Auto margin"), &g_Config.m_TcAutoMargin, &Column, LineSize);
	{
		// [DUP-UPSTREAM] 开关：勾上=自适应上限3，取消=0关闭
		// 显式拆行以便给包装开关挂悬停说明（不走通用配置表：pValue 是局部变量）
		int DupEnabled = g_Config.m_ClDupUpstream > 0;
		static int s_DupUpstreamToggle;
		Column.HSplitTop(LineSize, &Button, &Column);
		if(DoButton_CheckBox(&s_DupUpstreamToggle, TCLocalize("Adaptive upstream duplication (anti packet loss)"), DupEnabled, &Button))
		{
			DupEnabled = !DupEnabled;
			g_Config.m_ClDupUpstream = DupEnabled ? 3 : 0;
		}
		GameClient()->m_Tooltips.DoToolTip(&s_DupUpstreamToggle, &Button, TCLocalize("Resends packets until the server confirms them, so hits still register on bad connections."));
		// [DUP-UPSTREAM 双模式] 发包方式：0=背靠背（原版），1=错峰铺开（抗突发丢包）；仅双发开启时显示
		if(DupEnabled)
		{
			int DupSpread = g_Config.m_ClDupSendMode == 1;
			static int s_DupSpreadToggle;
			Column.HSplitTop(LineSize, &Button, &Column);
			if(DoButton_CheckBox(&s_DupSpreadToggle, TCLocalize("Spread duplicate packets (anti burst loss)"), DupSpread, &Button))
			{
				DupSpread = !DupSpread;
				g_Config.m_ClDupSendMode = DupSpread ? 1 : 0;
			}
			GameClient()->m_Tooltips.DoToolTip(&s_DupSpreadToggle, &Button, TCLocalize("Sends the copies a few milliseconds apart instead of back to back."));
			Column.HSplitTop(LineSize, &Button, &Column);
			DoSliderWithScaledValue(&g_Config.m_ClDupSpreadMs, &g_Config.m_ClDupSpreadMs, &Button, TCLocalize("Spread interval"), 1, 15, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
		}
		else
			Column.HSplitTop(LineSize * 2, nullptr, &Column);
	}
	// [DUP-UPSTREAM 状态区] 探针未确认率是往返探针观测，不代表纯上行实测丢包率；
	// 下行快照缺口来自独立观测。这里只读，不影响发包份数（Copies() 仍用 10 秒长窗口）。
	// 始终占五行，避免数据到达时整段 UI 高度跳动。
	{
		const auto *pClient = Client();
		const CLinkProbeTracker *pProbe = pClient != nullptr ? pClient->LinkProbe() : nullptr;
		const bool HasRecent = pProbe != nullptr && pProbe->HasRecentEstimate();
		const bool HasLatency = pProbe != nullptr && pProbe->HasLatency();
		const float ProbeUnconfirmedPct = HasRecent ? pProbe->RecentUnconfirmedPercent() : -1.0f;
		const float SnapshotGapPct = pClient != nullptr ? pClient->DownlinkLossPercent() : -1.0f;
		const bool HasSnapshotGap = SnapshotGapPct >= 0.0f;

		const char *pStateText;
		ColorRGBA StateColor;
		if(!HasRecent)
		{
			pStateText = TCLocalize("Probe status: sampling...");
			StateColor = ColorRGBA(0.7f, 0.7f, 0.7f, 1.0f);
		}
		else if(ProbeUnconfirmedPct < 1.0f)
		{
			pStateText = TCLocalize("Probe status: Good");
			StateColor = ColorRGBA(0.5f, 1.0f, 0.5f, 1.0f);
		}
		else if(ProbeUnconfirmedPct < 5.0f)
		{
			pStateText = TCLocalize("Probe status: Elevated unconfirmed rate");
			StateColor = ColorRGBA(1.0f, 0.85f, 0.4f, 1.0f);
		}
		else
		{
			pStateText = TCLocalize("Probe status: High unconfirmed rate");
			StateColor = ColorRGBA(1.0f, 0.45f, 0.45f, 1.0f);
		}

		CUIRect StatusRow;
		char aBuf[128];

		Column.HSplitTop(LineSize, &StatusRow, &Column);
		TextRender()->TextColor(StateColor);
		Ui()->DoLabel(&StatusRow, pStateText, FontSize, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		Column.HSplitTop(LineSize, &StatusRow, &Column);
		if(HasRecent)
			str_format(aBuf, sizeof(aBuf), TCLocalize("Probe round-trip unconfirmed %.1f%%"), ProbeUnconfirmedPct);
		else
			str_copy(aBuf, TCLocalize("Probe round-trip unconfirmed: --"));
		Ui()->DoLabel(&StatusRow, aBuf, FontSize, TEXTALIGN_ML);

		Column.HSplitTop(LineSize, &StatusRow, &Column);
		if(HasSnapshotGap)
			str_format(aBuf, sizeof(aBuf), TCLocalize("Downlink snapshot gap %.1f%%"), SnapshotGapPct);
		else
			str_copy(aBuf, TCLocalize("Downlink snapshot gap: --"));
		Ui()->DoLabel(&StatusRow, aBuf, FontSize, TEXTALIGN_ML);

		Column.HSplitTop(LineSize, &StatusRow, &Column);
		if(HasLatency)
			str_format(aBuf, sizeof(aBuf), TCLocalize("Latency %.0f ms  Jitter %.0f ms"), pProbe->AverageLatencyMs(), pProbe->JitterMs());
		else
			str_copy(aBuf, TCLocalize("Latency/Jitter: sampling..."));
		Ui()->DoLabel(&StatusRow, aBuf, FontSize, TEXTALIGN_ML);

		// This is a theoretical estimate, not a count of confirmed packet rescues.
		Column.HSplitTop(LineSize, &StatusRow, &Column);
		const int64_t Rescued = pClient != nullptr ? pClient->UpstreamRescuedPackets() : 0;
		if(Rescued > 0)
			str_format(aBuf, sizeof(aBuf), TCLocalize("Theoretical duplicate-send rescue: ~%lld (unconfirmed)"), (long long)Rescued);
		else
			str_copy(aBuf, TCLocalize("Theoretical duplicate-send rescue: -- (unconfirmed)"));
		Ui()->DoLabel(&StatusRow, aBuf, FontSize, TEXTALIGN_ML);
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRemoveAnti, TCLocalize("Remove prediction & antiping in freeze"), &g_Config.m_TcRemoveAnti, &Column, LineSize);
	if(g_Config.m_TcRemoveAnti)
	{
		if(g_Config.m_TcUnfreezeLagDelayTicks < g_Config.m_TcUnfreezeLagTicks)
			g_Config.m_TcUnfreezeLagDelayTicks = g_Config.m_TcUnfreezeLagTicks;
		Column.HSplitTop(LineSize, &Button, &Column);
		DoSliderWithScaledValue(&g_Config.m_TcUnfreezeLagTicks, &g_Config.m_TcUnfreezeLagTicks, &Button, TCLocalize("Amount"), 100, 300, 20, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
		Column.HSplitTop(LineSize, &Button, &Column);
		DoSliderWithScaledValue(&g_Config.m_TcUnfreezeLagDelayTicks, &g_Config.m_TcUnfreezeLagDelayTicks, &Button, TCLocalize("Delay"), 100, 3000, 20, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
	}
	else
		Column.HSplitTop(LineSize * 2, nullptr, &Column);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcUnpredOthersInFreeze, TCLocalize("Dont predict other players if you are frozen"), &g_Config.m_TcUnpredOthersInFreeze, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcPredMarginInFreeze, TCLocalize("Adjust your prediction margin while frozen"), &g_Config.m_TcPredMarginInFreeze, &Column, LineSize);
	Column.HSplitTop(LineSize, &Button, &Column);
	if(g_Config.m_TcPredMarginInFreeze)
		Ui()->DoScrollbarOption(&g_Config.m_TcPredMarginInFreezeAmount, &g_Config.m_TcPredMarginInFreezeAmount, &Button, TCLocalize("Frozen Margin"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "ms");
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Improved Anti Ping ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Anti Ping Smoothing"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAntiPingImproved, TCLocalize("Use new smoothing algorithm"), &g_Config.m_TcAntiPingImproved, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAntiPingStableDirection, TCLocalize("Optimistic prediction in stable direction"), &g_Config.m_TcAntiPingStableDirection, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAntiPingNegativeBuffer, TCLocalize("Remember instability for longer"), &g_Config.m_TcAntiPingNegativeBuffer, &Column, LineSize);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcAntiPingUncertaintyScale, &g_Config.m_TcAntiPingUncertaintyScale, &Button, TCLocalize("Uncertainty duration"), 50, 400, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "%");
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcJitterBuffer, TCLocalize("Adaptive snapshot interpolation buffer (anti network jitter)"), &g_Config.m_TcJitterBuffer, &Column, LineSize);
	if(g_Config.m_TcJitterBuffer)
	{
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcJitterBufferMax, &g_Config.m_TcJitterBufferMax, &Button, TCLocalize("Maximum buffer delay"), 10, 100, &CUi::ms_LinearScrollbarScale, 0, "ms");
	}
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Execute on join ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);

	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Auto execute"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	{
		CUIRect Box;
		Column.HSplitTop(LineSize + MarginExtraSmall, &Box, &Column);
		Box.VSplitMid(&Label, &Button);
		Ui()->DoLabel(&Label, Localize("Execute before connect"), FontSize, TEXTALIGN_ML);
		static CLineInput s_LineInput(g_Config.m_TcExecuteOnConnect, sizeof(g_Config.m_TcExecuteOnConnect));
		s_LineInput.SetEmptyText(TCLocalize("Run a console command before connect"));

		Ui()->DoEditBox(&s_LineInput, &Button, EditBoxFontSize);
	}
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	{
		CUIRect Box;
		Column.HSplitTop(LineSize + MarginExtraSmall, &Box, &Column);
		Box.VSplitMid(&Label, &Button);
		Ui()->DoLabel(&Label, Localize("Execute on join"), FontSize, TEXTALIGN_ML);
		static CLineInput s_LineInput(g_Config.m_TcExecuteOnJoin, sizeof(g_Config.m_TcExecuteOnJoin));
		s_LineInput.SetEmptyText(TCLocalize("Run a console command on join"));

		Ui()->DoEditBox(&s_LineInput, &Button, EditBoxFontSize);
	}

	Column.HSplitTop(LineSize, &Button, &Column);
	DoSliderWithScaledValue(&g_Config.m_TcExecuteOnJoinDelay, &g_Config.m_TcExecuteOnJoinDelay, &Button, TCLocalize("Delay"), 140, 2000, 20, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "ms");
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Voting ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Voting"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAutoVoteWhenFar, TCLocalize("Auto vote no to map changes when far"), &g_Config.m_TcAutoVoteWhenFar, &Column, LineSize);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcAutoVoteWhenFarTime, &g_Config.m_TcAutoVoteWhenFarTime, &Button, TCLocalize("Minimum Time"), 1, 20, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, " minutes");

	CUIRect VoteMessage;
	Column.HSplitTop(LineSize + MarginExtraSmall, &VoteMessage, &Column);
	VoteMessage.HSplitTop(MarginExtraSmall, nullptr, &VoteMessage);
	VoteMessage.VSplitMid(&Label, &VoteMessage);
	Ui()->DoLabel(&Label, TCLocalize("Message to send in chat:"), FontSize, TEXTALIGN_ML);
	static CLineInput s_VoteMessage(g_Config.m_TcAutoVoteWhenFarMessage, sizeof(g_Config.m_TcAutoVoteWhenFarMessage));
	s_VoteMessage.SetEmptyText(TCLocalize("Leave empty to disable"));
	Ui()->DoEditBox(&s_VoteMessage, &VoteMessage, EditBoxFontSize);

	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);

	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Auto Reply ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Auto Reply"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAutoReplyMuted, TCLocalize("Auto reply to muted players"), &g_Config.m_TcAutoReplyMuted, &Column, LineSize);
	CUIRect MutedReply;
	Column.HSplitTop(LineSize + MarginExtraSmall, &MutedReply, &Column);
	if(g_Config.m_TcAutoReplyMuted)
	{
		MutedReply.HSplitTop(MarginExtraSmall, nullptr, &MutedReply);
		static CLineInput s_MutedReply(g_Config.m_TcAutoReplyMutedMessage, sizeof(g_Config.m_TcAutoReplyMutedMessage));
		s_MutedReply.SetEmptyText(TCLocalize("I have muted you"));
		Ui()->DoEditBox(&s_MutedReply, &MutedReply, EditBoxFontSize);
	}
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcAutoReplyMinimized, TCLocalize("Auto reply when tabbed out"), &g_Config.m_TcAutoReplyMinimized, &Column, LineSize);
	CUIRect MinimizedReply;
	Column.HSplitTop(LineSize + MarginExtraSmall, &MinimizedReply, &Column);
	if(g_Config.m_TcAutoReplyMinimized)
	{
		MinimizedReply.HSplitTop(MarginExtraSmall, nullptr, &MinimizedReply);
		static CLineInput s_MinimizedReply(g_Config.m_TcAutoReplyMinimizedMessage, sizeof(g_Config.m_TcAutoReplyMinimizedMessage));
		s_MinimizedReply.SetEmptyText(TCLocalize("I am not tabbed in"));
		Ui()->DoEditBox(&s_MinimizedReply, &MinimizedReply, EditBoxFontSize);
	}
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Player Indicator ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Player Indicator"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcPlayerIndicator, TCLocalize("Show any enabled Indicators"), &g_Config.m_TcPlayerIndicator, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIndicatorHideVisible, TCLocalize("Hide indicator for tees on your screen"), &g_Config.m_TcIndicatorHideVisible, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcPlayerIndicatorFreeze, TCLocalize("Show only freeze Players"), &g_Config.m_TcPlayerIndicatorFreeze, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIndicatorTeamOnly, TCLocalize("Only show after joining a team"), &g_Config.m_TcIndicatorTeamOnly, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIndicatorTees, TCLocalize("Render tiny tees instead of circles"), &g_Config.m_TcIndicatorTees, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListIndicator, TCLocalize("Use warlist groups for indicator"), &g_Config.m_TcWarListIndicator, &Column, LineSize);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcIndicatorRadius, &g_Config.m_TcIndicatorRadius, &Button, TCLocalize("Indicator size"), 1, 16);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcIndicatorOpacity, &g_Config.m_TcIndicatorOpacity, &Button, TCLocalize("Indicator opacity"), 0, 100);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIndicatorVariableDistance, TCLocalize("Change indicator offset based on distance to other tees"), &g_Config.m_TcIndicatorVariableDistance, &Column, LineSize);
	if(g_Config.m_TcIndicatorVariableDistance)
	{
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIndicatorOffset, &g_Config.m_TcIndicatorOffset, &Button, TCLocalize("Indicator min offset"), 16, 200);
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIndicatorOffsetMax, &g_Config.m_TcIndicatorOffsetMax, &Button, TCLocalize("Indicator max offset"), 16, 200);
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIndicatorMaxDistance, &g_Config.m_TcIndicatorMaxDistance, &Button, TCLocalize("Indicator max distance"), 500, 7000);
	}
	else
	{
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIndicatorOffset, &g_Config.m_TcIndicatorOffset, &Button, TCLocalize("Indicator offset"), 16, 200);
		Column.HSplitTop(LineSize * 2, nullptr, &Column);
	}
	if(g_Config.m_TcWarListIndicator)
	{
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListIndicatorColors, TCLocalize("Use warlist colors instead of regular colors"), &g_Config.m_TcWarListIndicatorColors, &Column, LineSize);
		char aBuf[128];
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListIndicatorAll, TCLocalize("Show all warlist groups"), &g_Config.m_TcWarListIndicatorAll, &Column, LineSize);
		str_format(aBuf, sizeof(aBuf), TCLocalize("Show %s group"), GameClient()->m_WarList.m_WarTypes.at(1)->m_aWarName);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListIndicatorEnemy, aBuf, &g_Config.m_TcWarListIndicatorEnemy, &Column, LineSize);
		str_format(aBuf, sizeof(aBuf), TCLocalize("Show %s group"), GameClient()->m_WarList.m_WarTypes.at(2)->m_aWarName);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListIndicatorTeam, aBuf, &g_Config.m_TcWarListIndicatorTeam, &Column, LineSize);
	}
	if(!g_Config.m_TcWarListIndicatorColors || !g_Config.m_TcWarListIndicator)
	{
		static CButtonContainer s_IndicatorAliveColorId, s_IndicatorDeadColorId, s_IndicatorSavedColorId;
		DoLine_ColorPicker(&s_IndicatorAliveColorId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Indicator alive color"), &g_Config.m_TcIndicatorAlive, ColorRGBA(0.0f, 0.0f, 0.0f), false);
		DoLine_ColorPicker(&s_IndicatorDeadColorId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Indicator in freeze color"), &g_Config.m_TcIndicatorFreeze, ColorRGBA(0.0f, 0.0f, 0.0f), false);
		DoLine_ColorPicker(&s_IndicatorSavedColorId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Indicator safe color"), &g_Config.m_TcIndicatorSaved, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	}
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Pet ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Pet"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcPetShow, TCLocalize("Show the pet"), &g_Config.m_TcPetShow, &Column, LineSize);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcPetSize, &g_Config.m_TcPetSize, &Button, TCLocalize("Pet size"), 10, 500, &CUi::ms_LinearScrollbarScale, 0, "%");
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcPetAlpha, &g_Config.m_TcPetAlpha, &Button, TCLocalize("Pet alpha"), 10, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	Column.HSplitTop(LineSize + MarginExtraSmall, &Button, &Column);
	Button.VSplitMid(&Label, &Button);
	Ui()->DoLabel(&Label, TCLocalize("Pet Skin:"), FontSize, TEXTALIGN_ML);
	static CLineInput s_PetSkin(g_Config.m_TcPetSkin, sizeof(g_Config.m_TcPetSkin));
	Ui()->DoEditBox(&s_PetSkin, &Button, EditBoxFontSize);

	// Pet Preview
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	CUIRect Preview;
	Column.HSplitTop(64.0f, &Preview, &Column);

	CTeeRenderInfo TeeInfo;
	const CSkin *pSkin = GameClient()->m_Skins.Find(g_Config.m_TcPetSkin);
	if(!pSkin || str_comp(pSkin->GetName(), g_Config.m_TcPetSkin) != 0)
		pSkin = GameClient()->m_Skins.Find("default");

	TeeInfo.m_OriginalRenderSkin = pSkin->m_OriginalSkin;
	TeeInfo.m_ColorableRenderSkin = pSkin->m_ColorableSkin;
	TeeInfo.m_SkinMetrics = pSkin->m_Metrics;
	TeeInfo.m_CustomColoredSkin = false;
	TeeInfo.m_ColorBody = ColorRGBA(1.0f, 1.0f, 1.0f);
	TeeInfo.m_ColorFeet = ColorRGBA(1.0f, 1.0f, 1.0f);
	TeeInfo.m_Size = 64.0f;

	const CAnimState *pIdleState = CAnimState::GetIdle();
	vec2 OffsetToMid;
	CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdleState, &TeeInfo, OffsetToMid);
	vec2 TeeRenderPos = Preview.Center();
	TeeRenderPos.y += OffsetToMid.y;

	vec2 Dir = Ui()->MousePos() - TeeRenderPos;
	const float Length = length(Dir);
	if(Length > 0.0f)
		Dir /= Length;
	if(Length < 0.4f * 64.0f)
	{
		Dir = vec2(1.0f, 0.0f);
	}

	int PetEmote = g_Config.m_ClPlayerDefaultEyes;
	RenderTools()->RenderTee(pIdleState, &TeeInfo, PetEmote, Dir, TeeRenderPos);

	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** RightView ***** //
	LeftView = Column;
	Column = RightView;

	// ***** HUD ***** //
	Column.HSplitTop(Margin, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("HUD"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMiniVoteHud, TCLocalize("Show mini vote HUD"), &g_Config.m_TcMiniVoteHud, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMiniDebug, TCLocalize("Show position and angle (mini debug)"), &g_Config.m_TcMiniDebug, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRenderCursorSpec, TCLocalize("Show your cursor when in free spectate"), &g_Config.m_TcRenderCursorSpec, &Column, LineSize);

	Column.HSplitTop(LineSize, &Button, &Column);
	if(g_Config.m_TcRenderCursorSpec)
	{
		Ui()->DoScrollbarOption(&g_Config.m_TcRenderCursorSpecAlpha, &g_Config.m_TcRenderCursorSpecAlpha, &Button, TCLocalize("Spectate cursor alpha"), 0, 100);
	}

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcNotifyWhenLast, TCLocalize("Show when you are the last alive"), &g_Config.m_TcNotifyWhenLast, &Column, LineSize);
	if(g_Config.m_TcNotifyWhenLast)
	{
		CUIRect NotificationConfig;
		Column.HSplitTop(ColorPickerLineSpacing, nullptr, &Column);
		Column.HSplitTop(ColorPickerLineSize, &NotificationConfig, &Column);
		NotificationConfig.VSplitMid(&Button, &NotificationConfig, MarginSmall);
		static CLineInput s_LastInput(g_Config.m_TcNotifyWhenLastText, sizeof(g_Config.m_TcNotifyWhenLastText));
		s_LastInput.SetEmptyText(TCLocalize("Last!"));
		Ui()->DoEditBox(&s_LastInput, &Button, EditBoxFontSize);
		static CButtonContainer s_ClientNotifyWhenLastColor;
		DoLine_ColorPicker(&s_ClientNotifyWhenLastColor, ColorPickerLineSize, ColorPickerLabelSize, 0.0f, &NotificationConfig, "", &g_Config.m_TcNotifyWhenLastColor, ColorRGBA(1.0f, 1.0f, 1.0f), false);
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcNotifyWhenLastX, &g_Config.m_TcNotifyWhenLastX, &Button, TCLocalize("Horizontal Position"), 1, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcNotifyWhenLastY, &g_Config.m_TcNotifyWhenLastY, &Button, TCLocalize("Vertical Position"), 1, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcNotifyWhenLastSize, &g_Config.m_TcNotifyWhenLastSize, &Button, TCLocalize("Font Size"), 1, 50);
	}
	else
	{
		Column.HSplitTop(ColorPickerLineSize + ColorPickerLineSpacing + LineSize * 3.0f, nullptr, &Column);
	}

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcShowCenter, TCLocalize("Show screen center lines"), &g_Config.m_TcShowCenter, &Column, LineSize);
	if(g_Config.m_TcShowCenter)
	{
		static CButtonContainer s_ShowCenterLineColor;
		DoLine_ColorPicker(&s_ShowCenterLineColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Screen center line color"), &g_Config.m_TcShowCenterColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcShowCenterColor, true)), false, nullptr, true);
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcShowCenterWidth, &g_Config.m_TcShowCenterWidth, &Button, TCLocalize("Screen center line width"), 0, 20);
	}
	else
	{
		Column.HSplitTop(ColorPickerLineSize + ColorPickerLineSpacing + LineSize, nullptr, &Column);
	}

	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Dynamic Island (music) ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Dynamic Island (music)"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandEnable, TCLocalize("Enable Dynamic Island music HUD"), &g_Config.m_TcIslandEnable, &Column, LineSize);
	if(g_Config.m_TcIslandEnable)
	{
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandNotch, TCLocalize("Notch style (attach to top edge)"), &g_Config.m_TcIslandNotch, &Column, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandShowLyrics, TCLocalize("Show synced lyrics"), &g_Config.m_TcIslandShowLyrics, &Column, LineSize);
		if(g_Config.m_TcIslandShowLyrics)
		{
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandDoubleLyrics, TCLocalize("Two-line lyrics (current + next)"), &g_Config.m_TcIslandDoubleLyrics, &Column, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandLyricTraditional, TCLocalize("Traditional Chinese lyrics (default simplified)"), &g_Config.m_TcIslandLyricTraditional, &Column, LineSize);
		}
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandShowProgress, TCLocalize("Show game clock"), &g_Config.m_TcIslandShowProgress, &Column, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandShowSongProgress, TCLocalize("Show song progress bar"), &g_Config.m_TcIslandShowSongProgress, &Column, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandLocalClock, TCLocalize("Show local computer time (HH:MM)"), &g_Config.m_TcIslandLocalClock, &Column, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandLinkStatus, TCLocalize("Show network status before the game clock"), &g_Config.m_TcIslandLinkStatus, &Column, LineSize);

		// 灵动岛字体：独立于全局自定义字体；选"跟随全局"时 tc_island_font 留空
		{
			static std::vector<const char *> s_IslandFontNames;
			s_IslandFontNames.clear();
			s_IslandFontNames.push_back(TCLocalize("Follow custom font"));
			for(const std::string &Face : *TextRender()->GetCustomFaces())
				s_IslandFontNames.push_back(Face.c_str());
			static CUi::SDropDownState s_IslandFontDropDownState;
			static CScrollRegion s_IslandFontDropDownScrollRegion;
			s_IslandFontDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_IslandFontDropDownScrollRegion;
			s_IslandFontDropDownState.m_SelectionPopupContext.m_SpecialFontRenderMode = true;
			int IslandFontOld = -1;
			if(g_Config.m_TcIslandFont[0] == '\0')
				IslandFontOld = 0;
			else
			{
				for(size_t i = 0; i < TextRender()->GetCustomFaces()->size(); ++i)
				{
					if(str_find_nocase(g_Config.m_TcIslandFont, TextRender()->GetCustomFaces()->at(i).c_str()))
						IslandFontOld = (int)i + 1;
				}
			}
			CUIRect IslandFontRect;
			Column.HSplitTop(LineSize, &IslandFontRect, &Column);
			IslandFontRect.VSplitLeft(100.0f, &Label, &IslandFontRect);
			Ui()->DoLabel(&Label, TCLocalize("Island Font: "), FontSize, TEXTALIGN_ML);
			const int IslandFontNew = Ui()->DoDropDown(&IslandFontRect, IslandFontOld, s_IslandFontNames.data(), s_IslandFontNames.size(), s_IslandFontDropDownState);
			if(IslandFontOld != IslandFontNew)
			{
				if(IslandFontNew <= 0)
					g_Config.m_TcIslandFont[0] = '\0';
				else
					str_copy(g_Config.m_TcIslandFont, s_IslandFontNames[IslandFontNew]);
			}
		}
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandSize, &g_Config.m_TcIslandSize, &Button, TCLocalize("Size"), 60, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandWidth, &g_Config.m_TcIslandWidth, &Button, TCLocalize("Capsule width"), 320, 1600, &CUi::ms_LinearScrollbarScale, 0, "px");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandLyricOffset, &g_Config.m_TcIslandLyricOffset, &Button, TCLocalize("Lyric offset (ms, - = earlier)"), -5000, 5000, &CUi::ms_LinearScrollbarScale, 0, "ms");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandKaraokeLead, &g_Config.m_TcIslandKaraokeLead, &Button, TCLocalize("Karaoke lead (ms)"), 0, 500, &CUi::ms_LinearScrollbarScale, 0, "ms");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandOffsetX, &g_Config.m_TcIslandOffsetX, &Button, TCLocalize("Horizontal offset"), -600, 600, &CUi::ms_LinearScrollbarScale, 0, "px");
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandOffsetY, &g_Config.m_TcIslandOffsetY, &Button, TCLocalize("Vertical offset"), -600, 600, &CUi::ms_LinearScrollbarScale, 0, "px");
		// 投影强度：胶囊/衬底与游戏画面之间的柔和过渡，0 = 完全硬边
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcIslandShadow, &g_Config.m_TcIslandShadow, &Button, TCLocalize("Edge softness (drop shadow)"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
		// 胶囊配色：两个端点色 + 渐变方向。预设按钮把常用配色一次填好，
		// 免得每次都要在取色器里手调两个色标。
		static CButtonContainer s_IslandColorTopId, s_IslandColorBottomId, s_IslandColorAccentId;
		static CButtonContainer s_aIslandPresetIds[4];
		DoLine_ColorPicker(&s_IslandColorTopId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Capsule top color"), &g_Config.m_TcIslandColorTop, ColorRGBA(0.051f, 0.067f, 0.098f), false);
		DoLine_ColorPicker(&s_IslandColorBottomId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Capsule bottom color"), &g_Config.m_TcIslandColorBottom, ColorRGBA(0.016f, 0.024f, 0.039f), false);
		DoLine_ColorPicker(&s_IslandColorAccentId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Accent color (karaoke, progress, equalizer)"), &g_Config.m_TcIslandColorAccent, ColorRGBA(0.122f, 0.839f, 0.380f), false);
		{
			const char *apIslandGradientNames[] = {
				TCLocalize("Flat (single color)"),
				TCLocalize("Vertical gradient"),
				TCLocalize("Diagonal gradient"),
				TCLocalize("Horizontal gradient")};
			static CUi::SDropDownState s_IslandGradientDropDownState;
			static CScrollRegion s_IslandGradientDropDownScrollRegion;
			s_IslandGradientDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_IslandGradientDropDownScrollRegion;
			CUIRect GradRect;
			Column.HSplitTop(LineSize, &GradRect, &Column);
			GradRect.VSplitLeft(100.0f, &Label, &GradRect);
			Ui()->DoLabel(&Label, TCLocalize("Gradient: "), FontSize, TEXTALIGN_ML);
			const int GradNew = Ui()->DoDropDown(&GradRect, std::clamp(g_Config.m_TcIslandGradient, 0, 3), apIslandGradientNames, std::size(apIslandGradientNames), s_IslandGradientDropDownState);
			if(GradNew != g_Config.m_TcIslandGradient)
				g_Config.m_TcIslandGradient = GradNew;
		}
		{
			// 预设：一行四个按钮，点了直接覆盖上面三个颜色
			CUIRect PresetRow;
			Column.HSplitTop(LineSize, &PresetRow, &Column);
			struct SPreset
			{
				const char *m_pName;
				unsigned m_Top, m_Bottom, m_Accent;
				int m_Mode;
			};
			static const SPreset s_aPresets[] = {
				{"Graphite", 0x9C5113, 0x9C6D07, 0x64BE7A, 1},
				{"Abyss", 0x987D16, 0x9C790A, 0x85DB88, 1},
				{"Twilight", 0xC0691A, 0xBD860A, 0xE9DAB3, 1},
				{"Aurora", 0x889F10, 0x8E9908, 0x70A484, 2},
			};
			const float BtnW = (PresetRow.w - MarginSmall * 3.0f) / 4.0f;
			for(int i = 0; i < 4; i++)
			{
				CUIRect Btn;
				PresetRow.VSplitLeft(BtnW, &Btn, &PresetRow);
				if(i < 3)
					PresetRow.VSplitLeft(MarginSmall, nullptr, &PresetRow);
				if(DoButton_Menu(&s_aIslandPresetIds[i], TCLocalize(s_aPresets[i].m_pName), 0, &Btn))
				{
					g_Config.m_TcIslandColorTop = s_aPresets[i].m_Top;
					g_Config.m_TcIslandColorBottom = s_aPresets[i].m_Bottom;
					g_Config.m_TcIslandColorAccent = s_aPresets[i].m_Accent;
					g_Config.m_TcIslandGradient = s_aPresets[i].m_Mode;
				}
			}
		}
		// 透明模式：单独开关 + 自己的调节项，跟在灵动岛基础选项下面
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcIslandTransparent, TCLocalize("Transparent mode (drop the black capsule)"), &g_Config.m_TcIslandTransparent, &Column, LineSize);
		if(g_Config.m_TcIslandTransparent)
		{
			Column.HSplitTop(LineSize, &Button, &Column);
			Ui()->DoScrollbarOption(&g_Config.m_TcIslandTransparentTextShadow, &g_Config.m_TcIslandTransparentTextShadow, &Button, TCLocalize("Text outline strength"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
		}
	}
	else
		Column.HSplitTop(LineSize, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Frozen Tee Display ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Frozen Tee Display"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcShowFrozenHud, TCLocalize("Show frozen tee display"), &g_Config.m_TcShowFrozenHud, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcShowFrozenHudSkins, TCLocalize("Use skins instead of ninja tees"), &g_Config.m_TcShowFrozenHudSkins, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFrozenHudTeamOnly, TCLocalize("Only show after joining a team"), &g_Config.m_TcFrozenHudTeamOnly, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFrozenTeesAliveOnly, TCLocalize("Show only alive teammates"), &g_Config.m_TcFrozenTeesAliveOnly, &Column, LineSize);

	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcFrozenMaxRows, &g_Config.m_TcFrozenMaxRows, &Button, TCLocalize("Max Rows"), 1, 6);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcFrozenTeesMaxDisplay, &g_Config.m_TcFrozenTeesMaxDisplay, &Button, TCLocalize("Max displayed"), 1, 10);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcFrozenHudTeeSize, &g_Config.m_TcFrozenHudTeeSize, &Button, TCLocalize("Tee Size"), 8, 20);
	// Position and overall scale of the redesigned capsule, same structure as
	// the Dynamic Island sliders above.
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcFrozenTeesOffsetX, &g_Config.m_TcFrozenTeesOffsetX, &Button, TCLocalize("Horizontal offset"), -600, 600, &CUi::ms_LinearScrollbarScale, 0, "px");
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcFrozenTeesOffsetY, &g_Config.m_TcFrozenTeesOffsetY, &Button, TCLocalize("Vertical offset"), -600, 600, &CUi::ms_LinearScrollbarScale, 0, "px");
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcFrozenTeesScale, &g_Config.m_TcFrozenTeesScale, &Button, TCLocalize("Scale"), 60, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
	{
		static CButtonContainer s_FrozenTeesAccentColorId;
		DoLine_ColorPicker(&s_FrozenTeesAccentColorId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Status dot color"), &g_Config.m_TcFrozenTeesAccentColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::TcFrozenTeesAccentColor)), false);
	}

	{
		CUIRect CheckBoxRect, CheckBoxRect2;
		Column.HSplitTop(LineSize, &CheckBoxRect, &Column);
		Column.HSplitTop(LineSize, &CheckBoxRect2, &Column);
		if(DoButton_CheckBox(&g_Config.m_TcShowFrozenText, TCLocalize("Tees left alive text"), g_Config.m_TcShowFrozenText >= 1, &CheckBoxRect))
			g_Config.m_TcShowFrozenText = g_Config.m_TcShowFrozenText >= 1 ? 0 : 1;
		DoToolTipCheckBoxHelp(&g_Config.m_TcShowFrozenText, &CheckBoxRect, &g_Config.m_TcShowFrozenText);

		if(g_Config.m_TcShowFrozenText)
		{
			static int s_CountFrozenText = 0;
			if(DoButton_CheckBox(&s_CountFrozenText, TCLocalize("Count frozen tees"), g_Config.m_TcShowFrozenText == 2, &CheckBoxRect2))
				g_Config.m_TcShowFrozenText = g_Config.m_TcShowFrozenText != 2 ? 2 : 1;
			GameClient()->m_Tooltips.DoToolTip(&s_CountFrozenText, &CheckBoxRect2, TCLocalize("Shows how many teammates are frozen instead of how many are alive."));
		}
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcFrozenTeesShowAll, TCLocalize("Request full-distance tee status (native /showall)"), &g_Config.m_TcFrozenTeesShowAll, &Column, LineSize);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Tile Outlines ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Tile Outlines"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutline, TCLocalize("Show any enabled outlines"), &g_Config.m_TcOutline, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineEntities, TCLocalize("Only show outlines in entities"), &g_Config.m_TcOutlineEntities, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineTransparent, TCLocalize("Cut out freeze borders"), &g_Config.m_TcOutlineTransparent, &Column, LineSize);

	auto DoOutlineType = [&](CButtonContainer &ButtonContainer, const char *pName, int &Enable, int &Width, unsigned int &Color, const unsigned int &ColorDefault) {
		// Checkbox & Color
		DoLine_ColorPicker(&ButtonContainer, ColorPickerLineSize, ColorPickerLabelSize, 0, &Column, pName, &Color, color_cast<ColorRGBA>(ColorHSLA(ColorDefault, true)), true, &Enable, true);
		// Width
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&Width, &Width, &Button, TCLocalize("Width", "Outlines"), 1, 16);
		//
		Column.HSplitTop(ColorPickerLineSpacing, nullptr, &Column);
	};
	Column.HSplitTop(ColorPickerLineSpacing, nullptr, &Column);
	static CButtonContainer s_aOutlineButtonContainers[5];
	DoOutlineType(s_aOutlineButtonContainers[0], TCLocalize("Unhook & hook"), g_Config.m_TcOutlineSolid, g_Config.m_TcOutlineWidthSolid, g_Config.m_TcOutlineColorSolid, DefaultConfig::TcOutlineColorSolid);
	DoOutlineType(s_aOutlineButtonContainers[1], TCLocalize("Freeze & deep"), g_Config.m_TcOutlineFreeze, g_Config.m_TcOutlineWidthFreeze, g_Config.m_TcOutlineColorFreeze, DefaultConfig::TcOutlineColorFreeze);
	DoOutlineType(s_aOutlineButtonContainers[2], TCLocalize("Unfreeze & undeep"), g_Config.m_TcOutlineUnfreeze, g_Config.m_TcOutlineWidthUnfreeze, g_Config.m_TcOutlineColorUnfreeze, DefaultConfig::TcOutlineColorUnfreeze);
	DoOutlineType(s_aOutlineButtonContainers[3], TCLocalize("Kill"), g_Config.m_TcOutlineKill, g_Config.m_TcOutlineWidthKill, g_Config.m_TcOutlineColorKill, DefaultConfig::TcOutlineColorKill);
	DoOutlineType(s_aOutlineButtonContainers[4], TCLocalize("Tele"), g_Config.m_TcOutlineTele, g_Config.m_TcOutlineWidthTele, g_Config.m_TcOutlineColorTele, DefaultConfig::TcOutlineColorTele);
	Column.h -= ColorPickerLineSpacing;

	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineFreeze, TCLocalize("Outline freeze & deep"), &g_Config.m_TcOutlineFreeze, &Column, LineSize);
	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineSolid, TCLocalize("Outline walls"), &g_Config.m_TcOutlineSolid, &Column, LineSize);
	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineTele, TCLocalize("Outline teleporter"), &g_Config.m_TcOutlineTele, &Column, LineSize);
	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineUnfreeze, TCLocalize("Outline unfreeze & undeep"), &g_Config.m_TcOutlineUnfreeze, &Column, LineSize);
	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcOutlineKill, TCLocalize("Outline kill"), &g_Config.m_TcOutlineKill, &Column, LineSize);
	// Column.HSplitTop(LineSize, &Button, &Column);
	// Ui()->DoScrollbarOption(&g_Config.m_TcOutlineWidth, &g_Config.m_TcOutlineWidth, &Button, TCLocalize("Outline width"), 1, 16);
	// Column.HSplitTop(LineSize, &Button, &Column);
	// Ui()->DoScrollbarOption(&g_Config.m_TcOutlineAlpha, &g_Config.m_TcOutlineAlpha, &Button, TCLocalize("Outline alpha"), 0, 100);
	// Column.HSplitTop(LineSize, &Button, &Column);
	// Ui()->DoScrollbarOption(&g_Config.m_TcOutlineAlphaSolid, &g_Config.m_TcOutlineAlphaSolid, &Button, TCLocalize("Outline Alpha (walls)"), 0, 100);
	// static CButtonContainer s_OutlineColorFreezeId, s_OutlineColorSolidId, s_OutlineColorTeleId, s_OutlineColorUnfreezeId, s_OutlineColorKillId;
	// DoLine_ColorPicker(&s_OutlineColorFreezeId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Freeze outline color"), &g_Config.m_TcOutlineColorFreeze, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	// DoLine_ColorPicker(&s_OutlineColorSolidId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Walls outline color"), &g_Config.m_TcOutlineColorSolid, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	// DoLine_ColorPicker(&s_OutlineColorTeleId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Teleporter outline color"), &g_Config.m_TcOutlineColorTele, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	// DoLine_ColorPicker(&s_OutlineColorUnfreezeId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Unfreeze outline color"), &g_Config.m_TcOutlineColorUnfreeze, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	// DoLine_ColorPicker(&s_OutlineColorKillId, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Kill outline color"), &g_Config.m_TcOutlineColorKill, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Ghost Tools ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Ghost Tools"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcShowOthersGhosts, TCLocalize("Show unpredicted ghosts for other players"), &g_Config.m_TcShowOthersGhosts, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcSwapGhosts, TCLocalize("Swap ghosts and normal players"), &g_Config.m_TcSwapGhosts, &Column, LineSize);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcPredGhostsAlpha, &g_Config.m_TcPredGhostsAlpha, &Button, TCLocalize("Predicted alpha"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcUnpredGhostsAlpha, &g_Config.m_TcUnpredGhostsAlpha, &Button, TCLocalize("Unpredicted alpha"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcHideFrozenGhosts, TCLocalize("Hide ghosts of frozen players"), &g_Config.m_TcHideFrozenGhosts, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRenderGhostAsCircle, TCLocalize("Render ghosts as circles"), &g_Config.m_TcRenderGhostAsCircle, &Column, LineSize);

	static CButtonContainer s_ReaderButtonGhost, s_ClearButtonGhost;
	DoLine_KeyReader(Column, s_ReaderButtonGhost, s_ClearButtonGhost, TCLocalize("Toggle ghosts key"), "toggle tc_show_others_ghosts 0 1");

	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Rainbow ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Rainbow"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRainbowTees, TCLocalize("Rainbow Tees"), &g_Config.m_TcRainbowTees, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRainbowWeapon, TCLocalize("Rainbow weapons"), &g_Config.m_TcRainbowWeapon, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRainbowHook, TCLocalize("Rainbow hook"), &g_Config.m_TcRainbowHook, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRainbowOthers, TCLocalize("Rainbow others"), &g_Config.m_TcRainbowOthers, &Column, LineSize);

	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	static std::vector<const char *> s_RainbowDropDownNames;
	s_RainbowDropDownNames = {TCLocalize("Rainbow"), TCLocalize("Pulse"), TCLocalize("Black"), TCLocalize("Random")};
	static CUi::SDropDownState s_RainbowDropDownState;
	static CScrollRegion s_RainbowDropDownScrollRegion;
	s_RainbowDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_RainbowDropDownScrollRegion;
	int RainbowSelectedOld = g_Config.m_TcRainbowMode - 1;
	CUIRect RainbowDropDownRect;
	Column.HSplitTop(LineSize, &RainbowDropDownRect, &Column);
	const int RainbowSelectedNew = Ui()->DoDropDown(&RainbowDropDownRect, RainbowSelectedOld, s_RainbowDropDownNames.data(), s_RainbowDropDownNames.size(), s_RainbowDropDownState);
	if(RainbowSelectedOld != RainbowSelectedNew)
	{
		g_Config.m_TcRainbowMode = RainbowSelectedNew + 1;
	}
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcRainbowSpeed, &g_Config.m_TcRainbowSpeed, &Button, TCLocalize("Rainbow speed"), 0, 5000, &CUi::ms_LogarithmicScrollbarScale, 0, "%");
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	// ***** Tee Trails ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Tee Trails"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTeeTrail, TCLocalize("Enable tee trails"), &g_Config.m_TcTeeTrail, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTeeTrailOthers, TCLocalize("Show other tees' trails"), &g_Config.m_TcTeeTrailOthers, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTeeTrailFade, TCLocalize("Fade trail alpha"), &g_Config.m_TcTeeTrailFade, &Column, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTeeTrailTaper, TCLocalize("Taper trail width"), &g_Config.m_TcTeeTrailTaper, &Column, LineSize);

	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	std::vector<const char *> vTrailDropDownNames;
	vTrailDropDownNames = {TCLocalize("Solid"), TCLocalize("Tee"), TCLocalize("Rainbow"), TCLocalize("Speed")};
	static CUi::SDropDownState s_TrailDropDownState;
	static CScrollRegion s_TrailDropDownScrollRegion;
	s_TrailDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_TrailDropDownScrollRegion;
	int TrailSelectedOld = g_Config.m_TcTeeTrailColorMode - 1;
	CUIRect TrailDropDownRect;
	Column.HSplitTop(LineSize, &TrailDropDownRect, &Column);
	const int TrailSelectedNew = Ui()->DoDropDown(&TrailDropDownRect, TrailSelectedOld, vTrailDropDownNames.data(), vTrailDropDownNames.size(), s_TrailDropDownState);
	if(TrailSelectedOld != TrailSelectedNew)
	{
		g_Config.m_TcTeeTrailColorMode = TrailSelectedNew + 1;
	}
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	static CButtonContainer s_TeeTrailColor;
	if(g_Config.m_TcTeeTrailColorMode == CTrails::COLORMODE_SOLID)
		DoLine_ColorPicker(&s_TeeTrailColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Tee trail color"), &g_Config.m_TcTeeTrailColor, ColorRGBA(1.0f, 1.0f, 1.0f), false);
	else
		Column.HSplitTop(ColorPickerLineSize + ColorPickerLineSpacing, &Button, &Column);

	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcTeeTrailWidth, &g_Config.m_TcTeeTrailWidth, &Button, TCLocalize("Trail width"), 0, 20);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcTeeTrailLength, &g_Config.m_TcTeeTrailLength, &Button, TCLocalize("Trail length"), 0, 200);
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcTeeTrailAlpha, &g_Config.m_TcTeeTrailAlpha, &Button, TCLocalize("Trail alpha"), 0, 100);

	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	// ***** BG Draw ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Background Draw"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	static CButtonContainer s_BgDrawColor;
	DoLine_ColorPicker(&s_BgDrawColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column, TCLocalize("Color"), &g_Config.m_TcBgDrawColor, ColorRGBA(1.0f, 1.0f, 1.0f), false);

	Column.HSplitTop(LineSize * 2.0f, &Button, &Column);
	if(g_Config.m_TcBgDrawFadeTime == 0)
		Ui()->DoScrollbarOption(&g_Config.m_TcBgDrawFadeTime, &g_Config.m_TcBgDrawFadeTime, &Button, TCLocalize("Time until strokes disappear"), 0, 600, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_MULTILINE, TCLocalize(" seconds (never)"));
	else
		Ui()->DoScrollbarOption(&g_Config.m_TcBgDrawFadeTime, &g_Config.m_TcBgDrawFadeTime, &Button, TCLocalize("Time until strokes disappear"), 0, 600, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_MULTILINE, TCLocalize(" seconds"));

	Column.HSplitTop(LineSize * 2.0f, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcBgDrawWidth, &g_Config.m_TcBgDrawWidth, &Button, TCLocalize("Width"), 1, 50, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_MULTILINE);

	static CButtonContainer s_ReaderButtonDraw, s_ClearButtonDraw;
	DoLine_KeyReader(Column, s_ReaderButtonDraw, s_ClearButtonDraw, TCLocalize("Draw where mouse is"), "+bg_draw");

	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	// ***** Finish Name ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Finish Name"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcChangeNameNearFinish, TCLocalize("Attempt to change your name when near finish"), &g_Config.m_TcChangeNameNearFinish, &Column, LineSize);
	if(g_Config.m_TcChangeNameNearFinish)
	{
		Column.HSplitTop(LineSize, &Button, &Column);
		Ui()->DoScrollbarOption(&g_Config.m_TcFinishNameScanRadius, &g_Config.m_TcFinishNameScanRadius, &Button, TCLocalize("Finish scan radius"), 1, 50, &CUi::ms_LinearScrollbarScale, 0, " tiles");
	}
	Column.HSplitTop(LineSize + MarginExtraSmall, &Button, &Column);
	Button.VSplitMid(&Label, &Button);
	Ui()->DoLabel(&Label, TCLocalize("Finish Name:"), FontSize, TEXTALIGN_ML);
	static CLineInput s_FinishName(g_Config.m_TcFinishName, sizeof(g_Config.m_TcFinishName));
	Ui()->DoEditBox(&s_FinishName, &Button, EditBoxFontSize);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;

	// ***** Translate ***** //
	Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	s_SectionBoxes.push_back(Column);
	Column.HSplitTop(HeadlineHeight, &Label, &Column);
	Ui()->DoLabel(&Label, TCLocalize("Translate"), HeadlineFontSize, TEXTALIGN_ML);
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	// Current backend's language table -- Google and LibreTranslate genuinely
	// support different language sets (see translate.h/.cpp's
	// g_aTranslateBackends), so the dropdowns below are backend-scoped
	// rather than one shared list.
	int CurrentBackendIndex = 0;
	for(size_t i = 0; i < g_aTranslateBackends.size(); i++)
	{
		if(str_comp_nocase(g_Config.m_TcTranslateBackend, g_aTranslateBackends[i].m_pValue) == 0)
			CurrentBackendIndex = (int)i;
	}
	const STranslateBackendInfo &CurrentBackend = g_aTranslateBackends[CurrentBackendIndex];

	{
		static std::vector<const char *> s_TranslateBackendNames;
		s_TranslateBackendNames.clear();
		for(const STranslateBackendInfo &Backend : g_aTranslateBackends)
			s_TranslateBackendNames.push_back(Backend.m_pName);

		static CUi::SDropDownState s_TranslateBackendDropDownState;
		static CScrollRegion s_TranslateBackendDropDownScrollRegion;
		s_TranslateBackendDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_TranslateBackendDropDownScrollRegion;
		CUIRect BackendDropDownRect;
		Column.HSplitTop(LineSize, &BackendDropDownRect, &Column);
		BackendDropDownRect.VSplitLeft(120.0f, &Label, &BackendDropDownRect);
		Ui()->DoLabel(&Label, TCLocalize("Backend: "), FontSize, TEXTALIGN_ML);
		const int BackendSelectedNew = Ui()->DoDropDown(&BackendDropDownRect, CurrentBackendIndex, s_TranslateBackendNames.data(), s_TranslateBackendNames.size(), s_TranslateBackendDropDownState);
		if(BackendSelectedNew != CurrentBackendIndex)
			str_copy(g_Config.m_TcTranslateBackend, g_aTranslateBackends[BackendSelectedNew].m_pValue);
	}
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTranslateAuto, TCLocalize("Automatically translate incoming messages"), &g_Config.m_TcTranslateAuto, &Column, LineSize);
	CUIRect IncomingTargetBox;
	Column.HSplitTop(LineSize + MarginExtraSmall, &IncomingTargetBox, &Column);
	if(g_Config.m_TcTranslateAuto)
	{
		IncomingTargetBox.HSplitTop(MarginExtraSmall, nullptr, &IncomingTargetBox);
		IncomingTargetBox.VSplitMid(&Label, &IncomingTargetBox);
		Ui()->DoLabel(&Label, TCLocalize("Translate incoming to:"), FontSize, TEXTALIGN_ML);
		static CUi::SDropDownState s_IncomingLangDropDownState;
		static CScrollRegion s_IncomingLangDropDownScrollRegion;
		s_IncomingLangDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_IncomingLangDropDownScrollRegion;
		static std::vector<const char *> s_IncomingLangNames;
		s_IncomingLangNames.clear();
		for(const STranslateLanguage &Language : CurrentBackend.m_vLanguages)
			s_IncomingLangNames.push_back(Language.m_pName);
		const int IncomingLangOld = TranslateLanguageIndex(CurrentBackend.m_vLanguages, g_Config.m_TcTranslateTarget);
		const int IncomingLangNew = Ui()->DoDropDown(&IncomingTargetBox, IncomingLangOld, s_IncomingLangNames.data(), s_IncomingLangNames.size(), s_IncomingLangDropDownState);
		if(IncomingLangOld != IncomingLangNew)
			str_copy(g_Config.m_TcTranslateTarget, CurrentBackend.m_vLanguages[IncomingLangNew].m_pCode);
	}
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcTranslateOutgoing, TCLocalize("Translate your outgoing messages"), &g_Config.m_TcTranslateOutgoing, &Column, LineSize);
	CUIRect OutgoingTargetBox;
	Column.HSplitTop(LineSize + MarginExtraSmall, &OutgoingTargetBox, &Column);
	if(g_Config.m_TcTranslateOutgoing)
	{
		OutgoingTargetBox.HSplitTop(MarginExtraSmall, nullptr, &OutgoingTargetBox);
		OutgoingTargetBox.VSplitMid(&Label, &OutgoingTargetBox);
		Ui()->DoLabel(&Label, TCLocalize("Translate outgoing to:"), FontSize, TEXTALIGN_ML);
		static CUi::SDropDownState s_OutgoingLangDropDownState;
		static CScrollRegion s_OutgoingLangDropDownScrollRegion;
		s_OutgoingLangDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_OutgoingLangDropDownScrollRegion;
		static std::vector<const char *> s_OutgoingLangNames;
		s_OutgoingLangNames.clear();
		for(const STranslateLanguage &Language : CurrentBackend.m_vLanguages)
			s_OutgoingLangNames.push_back(Language.m_pName);
		const int OutgoingLangOld = TranslateLanguageIndex(CurrentBackend.m_vLanguages, g_Config.m_TcTranslateOutgoingTarget);
		const int OutgoingLangNew = Ui()->DoDropDown(&OutgoingTargetBox, OutgoingLangOld, s_OutgoingLangNames.data(), s_OutgoingLangNames.size(), s_OutgoingLangDropDownState);
		if(OutgoingLangOld != OutgoingLangNew)
			str_copy(g_Config.m_TcTranslateOutgoingTarget, CurrentBackend.m_vLanguages[OutgoingLangNew].m_pCode);
	}
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	if(CurrentBackend.m_NeedsEndpointConfig)
	{
		CUIRect EndpointBox;
		Column.HSplitTop(LineSize + MarginExtraSmall, &EndpointBox, &Column);
		EndpointBox.VSplitMid(&Label, &EndpointBox);
		Ui()->DoLabel(&Label, CurrentBackend.m_pValue[0] == 'l' ? TCLocalize("LibreTranslate endpoint:") : TCLocalize("Endpoint override (optional):"), FontSize, TEXTALIGN_ML);
		static CLineInput s_TranslateEndpoint(g_Config.m_TcTranslateEndpoint, sizeof(g_Config.m_TcTranslateEndpoint));
		s_TranslateEndpoint.SetEmptyText("localhost:5000/translate");
		Ui()->DoEditBox(&s_TranslateEndpoint, &EndpointBox, EditBoxFontSize);
		Column.HSplitTop(MarginExtraSmall, nullptr, &Column);

		CUIRect KeyBox;
		Column.HSplitTop(LineSize + MarginExtraSmall, &KeyBox, &Column);
		KeyBox.VSplitMid(&Label, &KeyBox);
		Ui()->DoLabel(&Label, TCLocalize("LibreTranslate API key:"), FontSize, TEXTALIGN_ML);
		static CLineInput s_TranslateKey(g_Config.m_TcTranslateKey, sizeof(g_Config.m_TcTranslateKey));
		s_TranslateKey.SetEmptyText(TCLocalize("Optional"));
		Ui()->DoEditBox(&s_TranslateKey, &KeyBox, EditBoxFontSize);
	}
	// 一键翻译最近 N 条非中文聊天（绑键 + 条数）
	Column.HSplitTop(MarginSmall, nullptr, &Column);
	{
		static CButtonContainer s_TranslateRecentReaderButton, s_TranslateRecentClearButton;
		DoLine_KeyReader(Column, s_TranslateRecentReaderButton, s_TranslateRecentClearButton, TCLocalize("Translate recent messages key"), "tc_translate_recent");
	}
	Column.HSplitTop(LineSize, &Button, &Column);
	Ui()->DoScrollbarOption(&g_Config.m_TcTranslateRecentCount, &g_Config.m_TcTranslateRecentCount, &Button, TCLocalize("How many recent messages"), 1, 16, &CUi::ms_LinearScrollbarScale, 0, "");
	Column.HSplitTop(MarginSmall, nullptr, &Column);

	// Credential fields of the currently selected backend only (data-driven
	// from g_aTranslateBackends, see translate.cpp).
	{
		static CLineInput s_aTranslateCredentialInputs[4];
		static int s_LastCredentialBackend = -1;
		const bool BackendChanged = s_LastCredentialBackend != CurrentBackendIndex;
		s_LastCredentialBackend = CurrentBackendIndex;
		for(size_t i = 0; i < CurrentBackend.m_vCredentials.size() && i < std::size(s_aTranslateCredentialInputs); i++)
		{
			const STranslateCredentialField &Field = CurrentBackend.m_vCredentials[i];
			CLineInput &Input = s_aTranslateCredentialInputs[i];
			if(BackendChanged)
			{
				// Fresh input so cursor/selection don't carry over from the
				// previous backend's (differently sized) buffer.
				Input.Deactivate();
				Input = CLineInput();
			}
			CUIRect FieldBox;
			Column.HSplitTop(LineSize + MarginExtraSmall, &FieldBox, &Column);
			FieldBox.VSplitMid(&Label, &FieldBox);
			Ui()->DoLabel(&Label, Field.m_pLabel, FontSize, TEXTALIGN_ML);
			Input.SetBuffer(Field.m_pBuf, Field.m_BufSize);
			Input.SetEmptyText(Field.m_pPlaceholder);
			Input.SetHidden(Field.m_Secret);
			Ui()->DoEditBox(&Input, &FieldBox, EditBoxFontSize);
			Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
		}
	}
	Column.HSplitTop(MarginExtraSmall, nullptr, &Column);
	s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;
	// ***** END OF PAGE 1 SETTINGS ***** //
	RightView = Column;

	// Scroll
	CUIRect ScrollRegion;
	ScrollRegion.x = MainView.x;
	ScrollRegion.y = std::max(LeftView.y, RightView.y) + MarginSmall * 2.0f;
	ScrollRegion.w = MainView.w;
	ScrollRegion.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsTClientBindWheel(CUIRect MainView)
{
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	CUIRect LeftView, RightView, Label, Button;
	MainView.VSplitLeft(MainView.w / 2.1f, &LeftView, &RightView);
	if(LiquidGlass)
	{
		LeftView.Margin(TClientLiquidGlass::Px(6.0f), &LeftView);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), LeftView);
		LeftView.Margin(TClientLiquidGlass::Px(14.0f), &LeftView);
	}

	const float Radius = std::min(RightView.w, RightView.h) / 2.0f - (LiquidGlass ? TClientLiquidGlass::Px(8.0f) : 0.0f);
	vec2 Center = RightView.Center();
	// Draw Circle
	if(LiquidGlass)
	{
		TClientLiquidGlass::DrawWheelDisc(Graphics(), Center, Radius, 1.0f, Radius * 0.25f);
	}
	else
	{
		Graphics()->TextureClear();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(0.0f, 0.0f, 0.0f, 0.3f);
		Graphics()->DrawCircle(Center.x, Center.y, Radius, 64);
		Graphics()->QuadsEnd();
	}

	static char s_aBindName[BINDWHEEL_MAX_NAME];
	static char s_aBindCommand[BINDWHEEL_MAX_CMD];

	static int s_SelectedBindIndex = -1;
	int HoveringIndex = -1;

	float MouseDist = distance(Center, Ui()->MousePos());
	const int SegmentCount = GameClient()->m_BindWheel.m_vBinds.size();
	if(!Ui()->IsPopupOpen() && MouseDist < Radius && MouseDist > Radius * 0.25f && SegmentCount > 0)
	{
		float SegmentAngle = 2.0f * pi / SegmentCount;

		float HoveringAngle = angle(Ui()->MousePos() - Center) + SegmentAngle / 2.0f;
		if(HoveringAngle < 0.0f)
			HoveringAngle += 2.0f * pi;

		HoveringIndex = (int)(HoveringAngle / (2.0f * pi) * SegmentCount);
		HoveringIndex = std::clamp(HoveringIndex, 0, SegmentCount - 1);
		if(Ui()->MouseButtonClicked(0))
		{
			s_SelectedBindIndex = HoveringIndex;
			str_copy(s_aBindName, GameClient()->m_BindWheel.m_vBinds[HoveringIndex].m_aName);
			str_copy(s_aBindCommand, GameClient()->m_BindWheel.m_vBinds[HoveringIndex].m_aCommand);
		}
		else if(Ui()->MouseButtonClicked(1) && s_SelectedBindIndex >= 0 && HoveringIndex >= 0 && HoveringIndex != s_SelectedBindIndex)
		{
			CBindWheel::CBind BindA = GameClient()->m_BindWheel.m_vBinds[s_SelectedBindIndex];
			CBindWheel::CBind BindB = GameClient()->m_BindWheel.m_vBinds[HoveringIndex];
			str_copy(GameClient()->m_BindWheel.m_vBinds[s_SelectedBindIndex].m_aName, BindB.m_aName);
			str_copy(GameClient()->m_BindWheel.m_vBinds[s_SelectedBindIndex].m_aCommand, BindB.m_aCommand);
			str_copy(GameClient()->m_BindWheel.m_vBinds[HoveringIndex].m_aName, BindA.m_aName);
			str_copy(GameClient()->m_BindWheel.m_vBinds[HoveringIndex].m_aCommand, BindA.m_aCommand);
		}
		else if(Ui()->MouseButtonClicked(2))
		{
			s_SelectedBindIndex = HoveringIndex;
		}
	}
	else if(!Ui()->IsPopupOpen() && MouseDist < Radius && Ui()->MouseButtonClicked(0))
	{
		s_SelectedBindIndex = -1;
		str_copy(s_aBindName, "");
		str_copy(s_aBindCommand, "");
	}

	const float Theta = pi * 2.0f / std::max<float>(1.0f, GameClient()->m_BindWheel.m_vBinds.size());
	for(int i = 0; i < static_cast<int>(GameClient()->m_BindWheel.m_vBinds.size()); i++)
	{
		TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.92f));

		float SegmentFontSize = FontSize * 1.1f;
		if(i == s_SelectedBindIndex)
		{
			SegmentFontSize = FontSize * 1.7f;
			TextRender()->TextColor(ColorRGBA(0.5f, 1.0f, 0.75f, 1.0f));
		}
		else if(i == HoveringIndex)
		{
			SegmentFontSize = FontSize * 1.35f;
			TextRender()->TextColor(ColorRGBA(1.0f, 0.93f, 0.70f, 1.0f));
		}

		const CBindWheel::CBind Bind = GameClient()->m_BindWheel.m_vBinds[i];
		const float Angle = Theta * i;

		const vec2 Pos = direction(Angle) * (Radius * 0.75f) + Center;
		const float LabelSpan = std::max(64.0f, Radius * 0.62f);
		const CUIRect Rect = CUIRect{Pos.x - LabelSpan * 0.5f, Pos.y - 30.0f, LabelSpan, 60.0f};
		SLabelProperties SegProps;
		SegProps.m_MaxWidth = Rect.w;
		SegProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&Rect, Bind.m_aName, SegmentFontSize, TEXTALIGN_MC, SegProps);
	}

	TextRender()->TextColor(TextRender()->DefaultTextColor());

	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Button.VSplitLeft(100.0f, &Label, &Button);
	Ui()->DoLabel(&Label, TCLocalize("Name:"), FontSize, TEXTALIGN_ML);
	static CLineInput s_NameInput;
	s_NameInput.SetBuffer(s_aBindName, sizeof(s_aBindName));
	s_NameInput.SetEmptyText(TCLocalize("Name"));
	Ui()->DoEditBox(&s_NameInput, &Button, EditBoxFontSize);

	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Button.VSplitLeft(100.0f, &Label, &Button);
	Ui()->DoLabel(&Label, TCLocalize("Command:"), FontSize, TEXTALIGN_ML);
	static CLineInput s_BindInput;
	s_BindInput.SetBuffer(s_aBindCommand, sizeof(s_aBindCommand));
	s_BindInput.SetEmptyText(TCLocalize("Command"));
	Ui()->DoEditBox(&s_BindInput, &Button, EditBoxFontSize);

	static CButtonContainer s_AddButton, s_RemoveButton, s_OverrideButton;

	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	if(DoButton_Menu(&s_OverrideButton, TCLocalize("Override Selected"), 0, &Button) && s_SelectedBindIndex >= 0 && s_SelectedBindIndex < static_cast<int>(GameClient()->m_BindWheel.m_vBinds.size()))
	{
		CBindWheel::CBind TempBind;
		if(str_length(s_aBindName) == 0)
			str_copy(TempBind.m_aName, "*");
		else
			str_copy(TempBind.m_aName, s_aBindName);

		str_copy(GameClient()->m_BindWheel.m_vBinds[s_SelectedBindIndex].m_aName, TempBind.m_aName);
		str_copy(GameClient()->m_BindWheel.m_vBinds[s_SelectedBindIndex].m_aCommand, s_aBindCommand);
	}
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	CUIRect ButtonAdd, ButtonRemove;
	Button.VSplitMid(&ButtonRemove, &ButtonAdd, MarginSmall);
	if(DoButton_Menu(&s_AddButton, TCLocalize("Add Bind"), 0, &ButtonAdd))
	{
		CBindWheel::CBind TempBind;
		if(str_length(s_aBindName) == 0)
			str_copy(TempBind.m_aName, "*");
		else
			str_copy(TempBind.m_aName, s_aBindName);

		GameClient()->m_BindWheel.AddBind(TempBind.m_aName, s_aBindCommand);
		s_SelectedBindIndex = static_cast<int>(GameClient()->m_BindWheel.m_vBinds.size()) - 1;
	}
	if(DoButton_Menu(&s_RemoveButton, TCLocalize("Remove Bind"), 0, &ButtonRemove) && s_SelectedBindIndex >= 0)
	{
		GameClient()->m_BindWheel.RemoveBind(s_SelectedBindIndex);
		s_SelectedBindIndex = -1;
	}

	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("The command is ran in console not chat"), FontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(LineSize * 0.8f, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Use left mouse to select"), FontSize * 0.8f, TEXTALIGN_ML);
	LeftView.HSplitTop(LineSize * 0.8f, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Use right mouse to swap with selected"), FontSize * 0.8f, TEXTALIGN_ML);
	LeftView.HSplitTop(LineSize * 0.8f, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Use middle mouse select without copy"), FontSize * 0.8f, TEXTALIGN_ML);

	LeftView.HSplitBottom(LineSize, &LeftView, &Label);
	static CButtonContainer s_ReaderButtonWheel, s_ClearButtonWheel;
	DoLine_KeyReader(Label, s_ReaderButtonWheel, s_ClearButtonWheel, TCLocalize("Bind Wheel Key"), "+bindwheel");

	LeftView.HSplitBottom(LineSize, &LeftView, &Label);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcResetBindWheelMouse, TCLocalize("Reset position of mouse when opening bindwheel"), &g_Config.m_TcResetBindWheelMouse, &Label, LineSize);
}

void CMenus::RenderSettingsTClientChatBinds(CUIRect MainView)
{
	CUIRect LeftView, RightView, Button, Label;

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ForceShowScrollbar = true;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	static std::vector<CUIRect> s_SectionBoxes;
	const float ScrollOffset = MainView.y;
	static float s_PrevScrollOffset = 0.0f;

	MainView.HSplitTop(Margin, nullptr, &MainView);
	MainView.VSplitRight(5.0f, &MainView, nullptr); // Padding for scrollbar
	MainView.VSplitLeft(5.0f, nullptr, &MainView); // Padding for scrollbar

	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);

	const bool LiquidGlassCards = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	for(CUIRect &Section : s_SectionBoxes)
	{
		if(Section.w <= 0.0f || Section.h <= 0.0f)
			continue;
		float Padding = MarginBetweenViews * 0.6666f;
		Section.w += Padding;
		Section.h += Padding;
		Section.x -= Padding * 0.5f;
		Section.y -= Padding * 0.5f;
		Section.y -= s_PrevScrollOffset - ScrollOffset;
		if(LiquidGlassCards)
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), Section);
		else
			Section.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f), IGraphics::CORNER_ALL, 10.0f);
	}
	s_PrevScrollOffset = ScrollOffset;
	s_SectionBoxes.clear();

	// ***** All the stuff ***** //

	auto DoBindchatDefault = [&](CUIRect &Column, CBindChat::CBindDefault &BindDefault) {
		Column.HSplitTop(MarginSmall, nullptr, &Column);
		Column.HSplitTop(LineSize, &Button, &Column);
		CBindChat::CBind *pOldBind = GameClient()->m_BindChat.GetBind(BindDefault.m_Bind.m_aCommand);
		// 未绑定行各自持有缓冲（2026-11-20 审查 P3-7）：此前全部默认行共用一个
		// static，任一行输入会让所有未绑定行同显同改。
		char *pName;
		if(pOldBind == nullptr)
			pName = BindDefault.m_aTempName;
		else
			pName = pOldBind->m_aName;
		if(DoEditBoxWithLabel(&BindDefault.m_LineInput, &Button, TCLocalize(BindDefault.m_pTitle), BindDefault.m_Bind.m_aName, pName, BINDCHAT_MAX_NAME) && BindDefault.m_LineInput.IsActive())
		{
			if(!pOldBind && pName[0] != '\0')
			{
				auto BindNew = BindDefault.m_Bind;
				str_copy(BindNew.m_aName, pName);
				GameClient()->m_BindChat.RemoveBind(pName); // Prevent duplicates
				GameClient()->m_BindChat.AddBind(BindNew);
				BindDefault.m_aTempName[0] = '\0';
			}
			if(pOldBind && pName[0] == '\0')
			{
				GameClient()->m_BindChat.RemoveBind(pName);
			}
		}
	};

	auto DoBindchatDefaults = [&](CUIRect &Column, const char *pTitle, std::vector<CBindChat::CBindDefault> &vBindchatDefaults) {
		s_SectionBoxes.push_back(Column);
		Column.HSplitTop(HeadlineHeight, &Label, &Column);
		Ui()->DoLabel(&Label, pTitle, HeadlineFontSize, TEXTALIGN_ML);
		Column.HSplitTop(MarginSmall, nullptr, &Column);
		for(CBindChat::CBindDefault &BindchatDefault : vBindchatDefaults)
			DoBindchatDefault(Column, BindchatDefault);
		s_SectionBoxes.back().h = Column.y - s_SectionBoxes.back().y;
		Column.HSplitTop(MarginBetweenSections, nullptr, &Column);
	};

	float SizeL = 0.0f, SizeR = 0.0f;
	for(auto &[pTitle, vBindDefaults] : CBindChat::BIND_DEFAULTS)
	{
		float &Size = SizeL > SizeR ? SizeR : SizeL;
		CUIRect &Column = SizeL > SizeR ? RightView : LeftView;
		DoBindchatDefaults(Column, TCLocalize(pTitle), vBindDefaults);
		Size += vBindDefaults.size() * (MarginSmall + LineSize) + HeadlineHeight + HeadlineFontSize + MarginSmall * 2.0f;
	}

	// Scroll
	CUIRect ScrollRegion;
	ScrollRegion.x = MainView.x;
	ScrollRegion.y = std::max(LeftView.y, RightView.y) + MarginSmall * 2.0f;
	ScrollRegion.w = MainView.w;
	ScrollRegion.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsTClientWarList(CUIRect MainView)
{
	CUIRect RightView, LeftView, Column1, Column2, Column3, Column4, Button, ButtonL, ButtonR, Label;

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.VSplitMid(&LeftView, &RightView, Margin);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);

	// WAR LIST will have 4 columns
	//  [War entries] - [Entry Editing] - [Group Types] - [Recent Players]
	//									 [Group Editing]

	// putting this here so it can be updated by the entry list
	static char s_aEntryName[MAX_NAME_LENGTH];
	static char s_aEntryClan[MAX_CLAN_LENGTH];
	static char s_aEntryReason[MAX_WARLIST_REASON_LENGTH];
	static bool s_IsClan = false;
	static bool s_IsName = true;

	LeftView.VSplitMid(&Column1, &Column2, Margin);
	RightView.VSplitMid(&Column3, &Column4, Margin);
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		for(CUIRect *pCol : {&Column1, &Column2, &Column3, &Column4})
		{
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), *pCol);
			pCol->Margin(TClientLiquidGlass::Px(8.0f), pCol);
		}
	}

	// ======WAR ENTRIES======
	// Selection is stored by value (name/clan/type), not as a pointer: the
	// entry vector is erased/relocated when entries are removed, so a cached
	// pointer would dangle across frames.
	static char s_aSelectedEntryName[MAX_NAME_LENGTH] = "";
	static char s_aSelectedEntryClan[MAX_CLAN_LENGTH] = "";
	static char s_aSelectedEntryType[MAX_WARLIST_TYPE_LENGTH] = "";
	static bool s_HasSelectedEntry = false;

	auto ResolveSelectedEntry = [&]() -> CWarEntry * {
		if(!s_HasSelectedEntry)
			return nullptr;
		for(CWarEntry &Entry : GameClient()->m_WarList.m_vWarEntries)
		{
			if(str_comp(Entry.m_aName, s_aSelectedEntryName) == 0 &&
				str_comp(Entry.m_aClan, s_aSelectedEntryClan) == 0 &&
				Entry.m_pWarType && str_comp(Entry.m_pWarType->m_aWarName, s_aSelectedEntryType) == 0)
				return &Entry;
		}
		return nullptr;
	};
	CWarEntry *pSelectedEntry = ResolveSelectedEntry();
	if(!pSelectedEntry)
		s_HasSelectedEntry = false;
	// Resolve the selection anew each frame: groups may be removed while a popup is open.
	static char s_aSelectedType[MAX_WARLIST_TYPE_LENGTH] = "none";
	CWarType *pSelectedType = GameClient()->m_WarList.FindWarType(s_aSelectedType);
	{
		Column1.HSplitTop(HeadlineHeight, &Label, &Column1);
		Label.VSplitRight(25.0f, &Label, &Button);
		Ui()->DoLabel(&Label, TCLocalize("War Entries"), HeadlineFontSize, TEXTALIGN_ML);
		Column1.HSplitTop(MarginSmall, nullptr, &Column1);

		static CButtonContainer s_ReverseEntries;
		static bool s_Reversed = true;
		if(Ui()->DoButton_FontIcon(&s_ReverseEntries, s_Reversed ? FontIcon::CHEVRON_UP : FontIcon::CHEVRON_DOWN, 0, &Button, IGraphics::CORNER_ALL))
		{
			s_Reversed = !s_Reversed;
		}

		CUIRect EntriesSearch;
		Column1.HSplitBottom(25.0f, &Column1, &EntriesSearch);
		EntriesSearch.HSplitTop(MarginSmall, nullptr, &EntriesSearch);

		// Filter the list
		static CLineInputBuffered<128> s_EntriesFilterInput;
		std::vector<CWarEntry *> vpFilteredEntries;
		for(CWarEntry &Entry : GameClient()->m_WarList.m_vWarEntries)
		{
			if(str_find_nocase(Entry.m_aName, s_EntriesFilterInput.GetString()))
				vpFilteredEntries.push_back(&Entry);
			else if(str_find_nocase(Entry.m_aClan, s_EntriesFilterInput.GetString()))
				vpFilteredEntries.push_back(&Entry);
			else if(str_find_nocase(Entry.m_pWarType->m_aWarName, s_EntriesFilterInput.GetString()))
				vpFilteredEntries.push_back(&Entry);
		}
		if(s_Reversed)
			std::reverse(vpFilteredEntries.begin(), vpFilteredEntries.end());

		int SelectedOldEntry = -1;
		static CListBox s_EntriesListBox;
		s_EntriesListBox.DoStart(35.0f, vpFilteredEntries.size(), 1, 2, SelectedOldEntry, &Column1);

		static std::vector<unsigned char> s_vItemIds;
		static std::vector<CButtonContainer> s_vDeleteButtons;

		const int MaxEntries = GameClient()->m_WarList.m_vWarEntries.size();
		s_vItemIds.resize(MaxEntries);
		s_vDeleteButtons.resize(MaxEntries);

		// Remove the entry only after the list has been rendered. Erasing in
		// the middle of the loop would invalidate every pointer into the range.
		CWarEntry *pDeleteEntry = nullptr;

		for(size_t i = 0; i < vpFilteredEntries.size(); i++)
		{
			CWarEntry *pEntry = vpFilteredEntries[i];

			if(pSelectedEntry && pEntry == pSelectedEntry)
				SelectedOldEntry = i;

			const CListboxItem Item = s_EntriesListBox.DoNextItem(&s_vItemIds[i], SelectedOldEntry >= 0 && (size_t)SelectedOldEntry == i);
			if(!Item.m_Visible)
				continue;

			CUIRect EntryRect, DeleteButton, EntryTypeRect, WarType, ToolTip;
			Item.m_Rect.Margin(0.0f, &EntryRect);
			EntryRect.VSplitLeft(26.0f, &DeleteButton, &EntryRect);
			DeleteButton.HMargin(7.5f, &DeleteButton);
			DeleteButton.VSplitLeft(MarginSmall, nullptr, &DeleteButton);
			DeleteButton.VSplitRight(MarginExtraSmall, &DeleteButton, nullptr);

			if(Ui()->DoButton_FontIcon(&s_vDeleteButtons[i], FontIcon::TRASH, 0, &DeleteButton, IGraphics::CORNER_ALL))
				pDeleteEntry = pEntry;

			bool IsClan = false;
			char aBuf[32];
			if(str_comp(pEntry->m_aClan, "") != 0)
			{
				str_copy(aBuf, pEntry->m_aClan);
				IsClan = true;
			}
			else
			{
				str_copy(aBuf, pEntry->m_aName);
			}
			EntryRect.VSplitLeft(35.0f, &EntryTypeRect, &EntryRect);

			if(IsClan)
			{
				RenderFontIcon(EntryTypeRect, FontIcon::ICON_USERS, 18.0f, TEXTALIGN_MC);
			}
			else
			{
				// TODO: stop misusing this function
				// TODO: render the real skin with skin remembering component (to be added)
				RenderDevSkin(EntryTypeRect.Center(), 35.0f, "default", "default", false, 0, 0, 0, false, false);
			}

			if(str_comp(pEntry->m_aReason, "") != 0)
			{
				EntryRect.VSplitRight(20.0f, &EntryRect, &ToolTip);
				RenderFontIcon(ToolTip, FontIcon::COMMENT, 18.0f, TEXTALIGN_MC);
				GameClient()->m_Tooltips.DoToolTip(&s_vItemIds[i], &ToolTip, pEntry->m_aReason);
				GameClient()->m_Tooltips.SetFadeTime(&s_vItemIds[i], 0.0f);
			}

			EntryRect.HMargin(MarginExtraSmall, &EntryRect);
			EntryRect.HSplitMid(&EntryRect, &WarType, MarginSmall);

			Ui()->DoLabel(&EntryRect, aBuf, StandardFontSize, TEXTALIGN_ML);
			TextRender()->TextColor(pEntry->m_pWarType->m_Color);
			Ui()->DoLabel(&WarType, pEntry->m_pWarType->m_aWarName, StandardFontSize, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		const int NewSelectedEntry = s_EntriesListBox.DoEnd();
		if(NewSelectedEntry >= 0 && (size_t)NewSelectedEntry < vpFilteredEntries.size() &&
			(SelectedOldEntry != NewSelectedEntry || (SelectedOldEntry >= 0 && Ui()->HotItem() == &s_vItemIds[NewSelectedEntry] && Ui()->MouseButtonClicked(0))))
		{
			pSelectedEntry = vpFilteredEntries[NewSelectedEntry];
			s_HasSelectedEntry = true;
			str_copy(s_aSelectedEntryName, pSelectedEntry->m_aName);
			str_copy(s_aSelectedEntryClan, pSelectedEntry->m_aClan);
			str_copy(s_aSelectedEntryType, pSelectedEntry->m_pWarType ? pSelectedEntry->m_pWarType->m_aWarName : "");
			if(!Ui()->LastMouseButton(1) && !Ui()->LastMouseButton(2))
			{
				str_copy(s_aEntryName, pSelectedEntry->m_aName);
				str_copy(s_aEntryClan, pSelectedEntry->m_aClan);
				str_copy(s_aEntryReason, pSelectedEntry->m_aReason);
				if(str_comp(pSelectedEntry->m_aClan, "") != 0)
				{
					s_IsName = false;
					s_IsClan = true;
				}
				else
				{
					s_IsName = true;
					s_IsClan = false;
				}
				pSelectedType = pSelectedEntry->m_pWarType;
			}
		}

		if(pDeleteEntry)
		{
			const bool DeletedSelection = pSelectedEntry == pDeleteEntry;
			GameClient()->m_WarList.RemoveWarEntry(pDeleteEntry);
			if(DeletedSelection)
			{
				s_HasSelectedEntry = false;
				s_aEntryName[0] = '\0';
				s_aEntryClan[0] = '\0';
				s_aEntryReason[0] = '\0';
				s_IsName = true;
				s_IsClan = false;
			}
			// erase() may relocate the remaining entries; never keep a pointer
			// into the vector across it. Re-resolve from the stored identity.
			pSelectedEntry = ResolveSelectedEntry();
			if(!pSelectedEntry)
				s_HasSelectedEntry = false;
		}

		Ui()->DoEditBox_Search(&s_EntriesFilterInput, &EntriesSearch, 14.0f, !Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive());
	}

	// ======WAR ENTRY EDITING======
	Column2.HSplitTop(HeadlineHeight, &Label, &Column2);
	Label.VSplitRight(25.0f, &Label, &Button);
	Ui()->DoLabel(&Label, TCLocalize("Edit Entry"), HeadlineFontSize, TEXTALIGN_ML);
	Column2.HSplitTop(MarginSmall, nullptr, &Column2);
	Column2.HSplitTop(HeadlineFontSize, &Button, &Column2);

	Button.VSplitMid(&ButtonL, &ButtonR, MarginSmall);
	static CLineInput s_NameInput;
	s_NameInput.SetBuffer(s_aEntryName, sizeof(s_aEntryName));
	s_NameInput.SetEmptyText(TCLocalize("Name"));
	if(s_IsName)
	{
		Ui()->DoEditBox(&s_NameInput, &ButtonL, 12.0f);
	}
	else
	{
		ButtonL.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), 15, 3.0f);
		Ui()->ClipEnable(&ButtonL);
		ButtonL.VMargin(2.0f, &ButtonL);
		s_NameInput.Render(&ButtonL, 12.0f, TEXTALIGN_ML, false, -1.0f, 0.0f);
		Ui()->ClipDisable();
	}

	static CLineInput s_ClanInput;
	s_ClanInput.SetBuffer(s_aEntryClan, sizeof(s_aEntryClan));
	s_ClanInput.SetEmptyText(TCLocalize("Clan"));
	if(s_IsClan)
		Ui()->DoEditBox(&s_ClanInput, &ButtonR, 12.0f);
	else
	{
		ButtonR.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), 15, 3.0f);
		Ui()->ClipEnable(&ButtonR);
		ButtonR.VMargin(2.0f, &ButtonR);
		s_ClanInput.Render(&ButtonR, 12.0f, TEXTALIGN_ML, false, -1.0f, 0.0f);
		Ui()->ClipDisable();
	}

	Column2.HSplitTop(MarginSmall, nullptr, &Column2);
	Column2.HSplitTop(LineSize, &Button, &Column2);
	Button.VSplitMid(&ButtonL, &ButtonR, MarginSmall);
	static unsigned char s_NameRadio, s_ClanRadio;
	if(DoButton_CheckBox_Common(&s_NameRadio, TCLocalize("Name"), s_IsName ? "X" : "", &ButtonL, BUTTONFLAG_LEFT))
	{
		s_IsName = true;
		s_IsClan = false;
	}
	if(DoButton_CheckBox_Common(&s_ClanRadio, TCLocalize("Clan"), s_IsClan ? "X" : "", &ButtonR, BUTTONFLAG_LEFT))
	{
		s_IsName = false;
		s_IsClan = true;
	}
	if(!s_IsName)
		str_copy(s_aEntryName, "");
	if(!s_IsClan)
		str_copy(s_aEntryClan, "");

	Column2.HSplitTop(MarginSmall, nullptr, &Column2);
	Column2.HSplitTop(HeadlineFontSize, &Button, &Column2);
	static CLineInput s_ReasonInput;
	s_ReasonInput.SetBuffer(s_aEntryReason, sizeof(s_aEntryReason));
	s_ReasonInput.SetEmptyText(TCLocalize("Reason"));
	Ui()->DoEditBox(&s_ReasonInput, &Button, 12.0f);

	static CButtonContainer s_AddButton, s_OverrideButton;

	Column2.HSplitTop(MarginSmall, nullptr, &Column2);
	Column2.HSplitTop(LineSize * 2.0f, &Button, &Column2);
	Button.VSplitMid(&ButtonL, &ButtonR, MarginSmall);

	if(DoButtonLineSize_Menu(&s_OverrideButton, TCLocalize("Override Entry"), 0, &ButtonL, LineSize) && pSelectedEntry)
	{
		if(pSelectedType && (str_comp(s_aEntryName, "") != 0 || str_comp(s_aEntryClan, "") != 0))
		{
			str_copy(pSelectedEntry->m_aName, s_aEntryName);
			str_copy(pSelectedEntry->m_aClan, s_aEntryClan);
			str_copy(pSelectedEntry->m_aReason, s_aEntryReason);
			pSelectedEntry->m_pWarType = pSelectedType;
			GameClient()->m_WarList.InvalidateCache();
			// Keep the value-based selection in sync with the edited entry.
			str_copy(s_aSelectedEntryName, pSelectedEntry->m_aName);
			str_copy(s_aSelectedEntryClan, pSelectedEntry->m_aClan);
			str_copy(s_aSelectedEntryType, pSelectedEntry->m_pWarType->m_aWarName);
		}
	}
	if(DoButtonLineSize_Menu(&s_AddButton, TCLocalize("Add Entry"), 0, &ButtonR, LineSize))
	{
		if(pSelectedType)
			GameClient()->m_WarList.AddWarEntry(s_aEntryName, s_aEntryClan, s_aEntryReason, pSelectedType->m_aWarName);
	}
	Column2.HSplitTop(MarginSmall, nullptr, &Column2);
	Column2.HSplitTop(HeadlineFontSize + MarginSmall, &Button, &Column2);
	if(pSelectedType)
	{
		float Shade = 0.0f;
		Button.Draw(ColorRGBA(Shade, Shade, Shade, 0.25f), 15, 3.0f);
		TextRender()->TextColor(pSelectedType->m_Color);
		Ui()->DoLabel(&Button, pSelectedType->m_aWarName, HeadlineFontSize, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	const float WarSettingsH = HeadlineHeight + MarginSmall + 6.0f * (LineSize + MarginExtraSmall + 2.0f);
	Column2.HSplitBottom(std::min(Column2.h, std::max(150.0f, WarSettingsH)), nullptr, &Column2);

	Column2.HSplitTop(HeadlineHeight, &Label, &Column2);
	Ui()->DoLabel(&Label, TCLocalize("Settings"), HeadlineFontSize, TEXTALIGN_ML);
	Column2.HSplitTop(MarginSmall, nullptr, &Column2);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListAllowDuplicates, TCLocalize("Allow Duplicate Entries"), &g_Config.m_TcWarListAllowDuplicates, &Column2, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarList, TCLocalize("Enable warlist"), &g_Config.m_TcWarList, &Column2, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListChat, TCLocalize("Colors in chat"), &g_Config.m_TcWarListChat, &Column2, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListScoreboard, TCLocalize("Colors in scoreboard"), &g_Config.m_TcWarListScoreboard, &Column2, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListSpectate, TCLocalize("Colors in spectate select"), &g_Config.m_TcWarListSpectate, &Column2, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcWarListShowClan, TCLocalize("Show clan if war"), &g_Config.m_TcWarListShowClan, &Column2, LineSize);

	// ======WAR TYPE EDITING======

	Column3.HSplitTop(HeadlineHeight, &Label, &Column3);
	Ui()->DoLabel(&Label, TCLocalize("War Groups"), HeadlineFontSize, TEXTALIGN_ML);
	Column3.HSplitTop(MarginSmall, nullptr, &Column3);

	static char s_aTypeName[MAX_WARLIST_TYPE_LENGTH];
	static ColorRGBA s_GroupColor = ColorRGBA(1, 1, 1, 1);

	CUIRect WarTypeList;
	Column3.HSplitBottom(180.0f, &WarTypeList, &Column3);
	bool RemoveWarType = false;
	int SelectedOldType = -1;
	static CListBox s_WarTypeListBox;
	s_WarTypeListBox.DoStart(25.0f, GameClient()->m_WarList.m_WarTypes.size(), 1, 2, SelectedOldType, &WarTypeList, true, IGraphics::CORNER_ALL, true);

	static std::vector<unsigned char> s_vTypeItemIds;
	static std::vector<CButtonContainer> s_vTypeDeleteButtons;

	const int MaxTypes = GameClient()->m_WarList.m_WarTypes.size();
	s_vTypeItemIds.resize(MaxTypes);
	s_vTypeDeleteButtons.resize(MaxTypes);

	for(int i = 0; i < (int)GameClient()->m_WarList.m_WarTypes.size(); i++)
	{
		CWarType *pType = GameClient()->m_WarList.m_WarTypes[i];

		if(!pType)
			continue;

		if(pSelectedType && pType == pSelectedType)
			SelectedOldType = i;

		const CListboxItem Item = s_WarTypeListBox.DoNextItem(&s_vTypeItemIds[i], SelectedOldType >= 0 && SelectedOldType == i);
		if(!Item.m_Visible)
			continue;

		CUIRect TypeRect, DeleteButton;
		Item.m_Rect.Margin(0.0f, &TypeRect);

		if(pType->m_Removable)
		{
			TypeRect.VSplitRight(20.0f, &TypeRect, &DeleteButton);
			DeleteButton.HSplitTop(20.0f, &DeleteButton, nullptr);
			DeleteButton.Margin(2.0f, &DeleteButton);
			if(DoButtonNoRect_FontIcon(&s_vTypeDeleteButtons[i], FontIcon::TRASH, 0, &DeleteButton, IGraphics::CORNER_ALL))
			{
				str_copy(m_aRemoveWarType, pType->m_aWarName);
				RemoveWarType = true;
			}
		}
		TextRender()->TextColor(pType->m_Color);
		Ui()->DoLabel(&TypeRect, pType->m_aWarName, StandardFontSize, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	const int NewSelectedType = s_WarTypeListBox.DoEnd();
	if((SelectedOldType != NewSelectedType && NewSelectedType >= 0) || (NewSelectedType >= 0 && Ui()->HotItem() == &s_vTypeItemIds[NewSelectedType] && Ui()->MouseButtonClicked(0)))
	{
		pSelectedType = GameClient()->m_WarList.m_WarTypes[NewSelectedType];
		if(!Ui()->LastMouseButton(1) && !Ui()->LastMouseButton(2))
		{
			str_copy(s_aTypeName, pSelectedType->m_aWarName);
			s_GroupColor = pSelectedType->m_Color;
		}
	}
	if(RemoveWarType)
	{
		char aMessage[256];
		str_format(aMessage, sizeof(aMessage),
			TCLocalize("Are you sure that you want to remove '%s' from your war groups?"),
			m_aRemoveWarType);
		PopupConfirm(TCLocalize("Remove War Group"), aMessage, TCLocalize("Yes"), TCLocalize("No"), &CMenus::PopupConfirmRemoveWarType);
	}

	static CLineInput s_TypeNameInput;
	Column3.HSplitTop(MarginSmall, nullptr, &Column3);
	Column3.HSplitTop(HeadlineFontSize + MarginSmall, &Button, &Column3);
	s_TypeNameInput.SetBuffer(s_aTypeName, sizeof(s_aTypeName));
	s_TypeNameInput.SetEmptyText(TCLocalize("Group Name"));
	Ui()->DoEditBox(&s_TypeNameInput, &Button, 12.0f);
	static CButtonContainer s_AddGroupButton, s_OverrideGroupButton, s_GroupColorPicker;

	Column3.HSplitTop(MarginSmall, nullptr, &Column3);
	static unsigned int s_ColorValue = 0;
	s_ColorValue = color_cast<ColorHSLA>(s_GroupColor).Pack(false);
	ColorHSLA PickedColor = DoLine_ColorPicker(&s_GroupColorPicker, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &Column3, TCLocalize("Color"), &s_ColorValue, ColorRGBA(1.0f, 1.0f, 1.0f), true);
	s_GroupColor = color_cast<ColorRGBA>(PickedColor);

	Column3.HSplitTop(LineSize * 2.0f, &Button, &Column3);
	Button.VSplitMid(&ButtonL, &ButtonR, MarginSmall);
	bool OverrideDisabled = NewSelectedType == 0;
	if(DoButtonLineSize_Menu(&s_OverrideGroupButton, TCLocalize("Override Group"), 0, &ButtonL, LineSize, OverrideDisabled) && pSelectedType)
	{
		if(pSelectedType && str_comp(s_aTypeName, "") != 0)
		{
			str_copy(pSelectedType->m_aWarName, s_aTypeName);
			pSelectedType->m_Color = s_GroupColor;
			GameClient()->m_WarList.InvalidateCache();
		}
	}
	str_copy(s_aSelectedType, pSelectedType->m_aWarName);
	bool AddDisabled = str_comp(GameClient()->m_WarList.FindWarType(s_aTypeName)->m_aWarName, "none") != 0 || str_comp(s_aTypeName, "none") == 0;
	if(DoButtonLineSize_Menu(&s_AddGroupButton, TCLocalize("Add Group"), 0, &ButtonR, LineSize, AddDisabled))
	{
		GameClient()->m_WarList.AddWarType(s_aTypeName, s_GroupColor);
	}

	// ======ONLINE PLAYER LIST======

	Column4.HSplitTop(HeadlineHeight, &Label, &Column4);
	Ui()->DoLabel(&Label, TCLocalize("Online Players"), HeadlineFontSize, TEXTALIGN_ML);
	Column4.HSplitTop(MarginSmall, nullptr, &Column4);

	CUIRect PlayerSearch;
	Column4.HSplitBottom(25.0f, &Column4, &PlayerSearch);
	PlayerSearch.HSplitTop(MarginSmall, nullptr, &PlayerSearch);
	static CLineInputBuffered<128> s_PlayerSearchInput;
	Ui()->DoEditBox_Search(&s_PlayerSearchInput, &PlayerSearch, 14.0f, !Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive());

	CUIRect PlayerList;
	Column4.HSplitBottom(0.0f, &PlayerList, &Column4);
	std::vector<int> vOnlinePlayerIds;
	vOnlinePlayerIds.reserve(MAX_CLIENTS);
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(!GameClient()->m_Snap.m_apPlayerInfos[i])
			continue;
		const auto &ClientData = GameClient()->m_aClients[i];
		if(!str_find_nocase(ClientData.m_aName, s_PlayerSearchInput.GetString()) &&
			!str_find_nocase(ClientData.m_aClan, s_PlayerSearchInput.GetString()))
			continue;
		vOnlinePlayerIds.push_back(i);
	}

	static CListBox s_PlayerListBox;
	s_PlayerListBox.DoStart(30.0f, vOnlinePlayerIds.size(), 1, 2, -1, &PlayerList, true, IGraphics::CORNER_ALL, true);

	static std::vector<unsigned char> s_vPlayerItemIds;
	static std::vector<CButtonContainer> s_vNameButtons;
	static std::vector<CButtonContainer> s_vClanButtons;

	s_vPlayerItemIds.resize(MAX_CLIENTS);
	s_vNameButtons.resize(MAX_CLIENTS);
	s_vClanButtons.resize(MAX_CLIENTS);

	for(const int i : vOnlinePlayerIds)
	{
		const auto &Client = GameClient()->m_aClients[i];
		const CListboxItem Item = s_PlayerListBox.DoNextItem(&s_vPlayerItemIds[i], false);
		if(!Item.m_Visible)
			continue;

		CUIRect PlayerRect, TeeRect, NameRect, ClanRect;
		Item.m_Rect.Margin(0.0f, &PlayerRect);
		PlayerRect.VSplitLeft(25.0f, &TeeRect, &PlayerRect);

		PlayerRect.VSplitMid(&NameRect, &ClanRect);
		PlayerRect = NameRect;
		PlayerRect.x = TeeRect.x;
		PlayerRect.w += TeeRect.w;
		TextRender()->TextColor(GameClient()->m_WarList.GetWarData(i).m_NameColor);
		ColorRGBA NameButtonColor = Ui()->CheckActiveItem(&s_vNameButtons[i]) ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.75f) :
											(Ui()->HotItem() == &s_vNameButtons[i] ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.33f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.0f));
		PlayerRect.Draw(NameButtonColor, IGraphics::CORNER_L, 5.0f);
		char aStreamerName[MAX_NAME_LENGTH];
		GameClient()->StreamerName(i, aStreamerName, sizeof(aStreamerName));
		Ui()->DoLabel(&NameRect, aStreamerName, StandardFontSize, TEXTALIGN_ML);
		if(Ui()->DoButtonLogic(&s_vNameButtons[i], false, &PlayerRect, BUTTONFLAG_LEFT))
		{
			s_IsName = true;
			s_IsClan = false;
			str_copy(s_aEntryName, Client.m_aName);
		}

		TextRender()->TextColor(GameClient()->m_WarList.GetWarData(i).m_ClanColor);
		ColorRGBA ClanButtonColor = Ui()->CheckActiveItem(&s_vClanButtons[i]) ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.75f) :
											(Ui()->HotItem() == &s_vClanButtons[i] ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.33f) : ColorRGBA(1.0f, 1.0f, 1.0f, 0.0f));
		ClanRect.Draw(ClanButtonColor, IGraphics::CORNER_R, 5.0f);
		Ui()->DoLabel(&ClanRect, Client.m_aClan, StandardFontSize, TEXTALIGN_ML);
		if(Ui()->DoButtonLogic(&s_vClanButtons[i], false, &ClanRect, BUTTONFLAG_LEFT))
		{
			s_IsName = false;
			s_IsClan = true;
			str_copy(s_aEntryClan, Client.m_aClan);
		}
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		CTeeRenderInfo TeeInfo = Client.m_RenderInfo;
		TeeInfo.m_Size = 25.0f;
		RenderTeeCute(CAnimState::GetIdle(), &TeeInfo, 0, vec2(1.0f, 0.0f), TeeRect.Center() + vec2(-1.0f, 2.5f), true);
	}
	s_PlayerListBox.DoEnd();
}

void CMenus::RenderSettingsTClientPing(CUIRect MainView)
{
	const float LineSize = 20.0f;
	const float MarginSmall = 2.0f;
	CUIRect View, Button, Label, Row, Btn;
	View = MainView;
	View.VSplitLeft(20.0f, nullptr, &View);
	View.VSplitRight(20.0f, &View, nullptr);
	if(View.w > 520.0f)
	{
		View.x += (View.w - 520.0f) / 2;
		View.w = 520.0f;
	}
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		CUIRect CardWrap = View;
		CardWrap.HMargin(TClientLiquidGlass::Px(4.0f), &CardWrap);
		CardWrap.VMargin(-TClientLiquidGlass::Px(14.0f), &CardWrap);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), CardWrap);
		View.HMargin(TClientLiquidGlass::Px(12.0f), &View);
	}
	View.HSplitTop(MarginSmall, nullptr, &View);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcPingwheel, TCLocalize("Enable ping wheel (off = cannot send, does not receive others)"), &g_Config.m_TcPingwheel, &View, LineSize);
	static CButtonContainer s_PingReaderButton, s_PingClearButton;
	DoLine_KeyReader(View, s_PingReaderButton, s_PingClearButton, TCLocalize("Ping wheel key (hold to choose)"), "+tc_pingwheel");
#if defined(CONF_FAMILY_WINDOWS)
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcRelayCf,
		g_Config.m_TcRelayCfOnly ? TCLocalize("Cloudflare signals (no UDP fallback)") : TCLocalize("Cloudflare signal backup (UDP preferred)"),
		&g_Config.m_TcRelayCf, &View, LineSize);
#endif

	View.HSplitTop(MarginSmall * 4, nullptr, &View);
	View.HSplitTop(LineSize, &Button, &View);
	Ui()->DoScrollbarOption(&g_Config.m_TcPingwheelVolume, &g_Config.m_TcPingwheelVolume, &Button, TCLocalize("Signal sound volume"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(LineSize, &Button, &View);
	Ui()->DoScrollbarOption(&g_Config.m_TcPingwheelMarkerOpacity, &g_Config.m_TcPingwheelMarkerOpacity, &Button, TCLocalize("Marker opacity"), 10, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(LineSize, &Button, &View);
	Ui()->DoScrollbarOption(&g_Config.m_TcPingwheelCursorOpacity, &g_Config.m_TcPingwheelCursorOpacity, &Button, TCLocalize("Locator cursor opacity (0 = hidden)"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(LineSize, &Row, &View);
	Row.VSplitRight(40.0f, &Label, &Button);
	Ui()->DoLabel(&Label, TCLocalize("Spectator locator cursor preview"), 14.0f, TEXTALIGN_ML);
	Button.Draw(ColorRGBA(0.12f, 0.15f, 0.18f, 0.8f), IGraphics::CORNER_ALL, 4.0f);
	GameClient()->m_PingWheel.RenderLocatorCursor(Button.Center());
	View.HSplitTop(LineSize, &Button, &View);
	Ui()->DoScrollbarOption(&g_Config.m_TcPingwheelSoundRange, &g_Config.m_TcPingwheelSoundRange, &Button, TCLocalize("Sound audible range (0 = whole map)"), 0, 5000, &CUi::ms_LinearScrollbarScale, 0, "");
	View.HSplitTop(MarginSmall * 4, nullptr, &View);

	// 只调顺序：8 行 = 预览 + 名称 + 序号 + 上/下
	static CButtonContainer s_aUpButtons[CPingWheel::NUM_SIGNALS];
	static CButtonContainer s_aDownButtons[CPingWheel::NUM_SIGNALS];
	char aBuf[32];
	for(int Slot = 0; Slot < CPingWheel::NUM_SIGNALS; Slot++)
	{
		View.HSplitTop(LineSize, &Row, &View);
		const int Type = GameClient()->m_PingWheel.LayoutType(Slot);

		// 预览
		Row.VSplitLeft(Row.h, &Button, &Row);
		Row.VSplitLeft(6.0f, nullptr, &Row);
		if(GameClient()->m_PingWheel.SignalTextureValid(Type))
		{
			Graphics()->TextureSet(*GameClient()->m_PingWheel.SignalTexture(Type));
			Graphics()->QuadsSetSubset(0, 0, 1, 1);
			Graphics()->QuadsBegin();
			IGraphics::CQuadItem QuadItem(Button.x + Button.w / 2, Button.y + Button.h / 2, Button.h * 0.9f, Button.h * 0.9f);
			Graphics()->QuadsDraw(&QuadItem, 1);
			Graphics()->QuadsEnd();
		}
		else
		{
			TextRender()->TextColor(0.6f, 0.6f, 0.6f, 1.0f);
			Ui()->DoLabel(&Button, "?", 14.0f, TEXTALIGN_MC);
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		}

		// 序号 + 名称
		Row.VSplitLeft(34.0f, &Label, &Row);
		str_format(aBuf, sizeof(aBuf), "%d.", Slot + 1);
		Ui()->DoLabel(&Label, aBuf, 14.0f, TEXTALIGN_ML);
		Row.VSplitLeft(90.0f, &Label, &Row);
		Ui()->DoLabel(&Label, CPingWheel::SignalName(Type), 14.0f, TEXTALIGN_ML);

		// 上/下（交换相邻扇区，实时写存档）
		Row.VSplitRight(44.0f, &Row, &Btn);
		if(DoButton_Menu(&s_aDownButtons[Slot], TCLocalize("Down"), 0, &Btn))
			GameClient()->m_PingWheel.LayoutMove(Slot, 1);
		Row.VSplitRight(4.0f, &Row, nullptr);
		Row.VSplitRight(44.0f, &Row, &Btn);
		if(DoButton_Menu(&s_aUpButtons[Slot], TCLocalize("Up"), 0, &Btn))
			GameClient()->m_PingWheel.LayoutMove(Slot, -1);
	}
	// 说明
	View.HSplitTop(LineSize, &Label, &View);
	Ui()->DoLabel(&Label, TCLocalize("Order in the ping wheel. Icons and sounds live in data/tclient/pings/"), 14.0f, TEXTALIGN_ML);
}

void CMenus::RenderSettingsTClientStatusBar(CUIRect MainView)
{
	CUIRect LeftView, RightView, Button, Label, StatusBar;
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitBottom(100.0f, &MainView, &StatusBar);

	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);
	const bool GlassStatusBar = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(GlassStatusBar)
	{
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), LeftView);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), RightView);
		CUIRect BarWrap = StatusBar;
		BarWrap.HSplitTop(TClientLiquidGlass::Px(6.0f), nullptr, &BarWrap);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), BarWrap);
		LeftView.Margin(TClientLiquidGlass::Px(12.0f), &LeftView);
		RightView.Margin(TClientLiquidGlass::Px(12.0f), &RightView);
		StatusBar = BarWrap;
		StatusBar.Margin(TClientLiquidGlass::Px(8.0f), &StatusBar);
	}

	static CScrollRegion s_StatusLeftScroll;
	CScrollRegionParams StatusScrollParams;
	StatusScrollParams.m_ScrollUnit = TClientLiquidGlass::Px(42.0f);
	StatusScrollParams.m_ScrollbarThickness = TClientLiquidGlass::Px(7.0f);
	StatusScrollParams.m_ScrollbarMargin = TClientLiquidGlass::Px(2.0f);
	StatusScrollParams.m_GlassEdgeFadeSurface = -1;
	s_StatusLeftScroll.Begin(&LeftView, &StatusScrollParams);
	const float LeftStartY = LeftView.y;

	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Status Bar"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcStatusBar, TCLocalize("Show status bar"), &g_Config.m_TcStatusBar, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcStatusBarLabels, TCLocalize("Show labels on status bar items"), &g_Config.m_TcStatusBarLabels, &LeftView, LineSize);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Ui()->DoScrollbarOption(&g_Config.m_TcStatusBarHeight, &g_Config.m_TcStatusBarHeight, &Button, TCLocalize("Status bar height"), 1, 16);

	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);

	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Local Time"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcStatusBar12HourClock, TCLocalize("Use 12 hour clock"), &g_Config.m_TcStatusBar12HourClock, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcStatusBarLocalTimeSeconds, TCLocalize("Show seconds on clock"), &g_Config.m_TcStatusBarLocalTimeSeconds, &LeftView, LineSize);
	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);

	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Colors"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	static CButtonContainer s_StatusbarColor, s_StatusbarTextColor;

	DoLine_ColorPicker(&s_StatusbarColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &LeftView, TCLocalize("Status bar color"), &g_Config.m_TcStatusBarColor, ColorRGBA(0.0f, 0.0f, 0.0f), false);
	DoLine_ColorPicker(&s_StatusbarTextColor, ColorPickerLineSize, ColorPickerLabelSize, ColorPickerLineSpacing, &LeftView, TCLocalize("Text color"), &g_Config.m_TcStatusBarTextColor, ColorRGBA(1.0f, 1.0f, 1.0f), false);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Ui()->DoScrollbarOption(&g_Config.m_TcStatusBarAlpha, &g_Config.m_TcStatusBarAlpha, &Button, TCLocalize("Status bar alpha"), 0, 100);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Ui()->DoScrollbarOption(&g_Config.m_TcStatusBarTextAlpha, &g_Config.m_TcStatusBarTextAlpha, &Button, TCLocalize("Text alpha"), 0, 100);

	CUIRect LeftContent = LeftView;
	LeftContent.y = LeftStartY;
	LeftContent.h = std::max(0.0f, LeftView.y - LeftStartY + MarginSmall);
	s_StatusLeftScroll.AddRect(LeftContent);
	s_StatusLeftScroll.End();

	static CScrollRegion s_StatusRightScroll;
	s_StatusRightScroll.Begin(&RightView, &StatusScrollParams);
	const float RightStartY = RightView.y;

	RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("Status Bar Codes:"), HeadlineFontSize, TEXTALIGN_ML);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("a = Angle"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("p = Ping"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("d = Prediction"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("c = Position"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("l = Local Time"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("r = Race Time"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("f = FPS"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("v = Velocity"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("z = Zoom"), FontSize, TEXTALIGN_ML);
	RightView.HSplitTop(LineSize, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("_ or ' ' = Space"), FontSize, TEXTALIGN_ML);

	CUIRect RightContent = RightView;
	RightContent.y = RightStartY;
	RightContent.h = std::max(0.0f, RightView.y - RightStartY + MarginSmall);
	s_StatusRightScroll.AddRect(RightContent);
	s_StatusRightScroll.End();
	static int s_SelectedItem = -1;
	static int s_TypeSelectedOld = -1;

	CUIRect StatusScheme, StatusButtons, ItemLabel;
	static CButtonContainer s_ApplyButton, s_AddButton, s_RemoveButton;
	StatusBar.HSplitBottom(LineSize + MarginSmall, &StatusBar, &StatusScheme);
	StatusBar.HSplitTop(LineSize + MarginSmall, &ItemLabel, &StatusBar);
	StatusScheme.HSplitTop(MarginSmall, nullptr, &StatusScheme);

	if(s_TypeSelectedOld >= 0)
		Ui()->DoLabel(&ItemLabel, GameClient()->m_StatusBar.m_StatusItemTypes[s_TypeSelectedOld].m_aDesc, FontSize, TEXTALIGN_ML);

	StatusScheme.VSplitMid(&StatusButtons, &StatusScheme, MarginSmall);
	const float ApplyBtnW = std::min(StatusScheme.w * 0.24f, TClientLiquidGlass::Px(74.0f));
	StatusScheme.VSplitRight(ApplyBtnW, &StatusScheme, &Button);
	StatusScheme.VSplitRight(MarginSmall, &StatusScheme, nullptr);
	const char *pSchemeLabel = TCLocalize("Status Scheme:");
	const float SchemeLabelW = std::min(StatusScheme.w * 0.44f, TextRender()->TextWidth(FontSize, pSchemeLabel) + TClientLiquidGlass::Px(8.0f));
	StatusScheme.VSplitLeft(SchemeLabelW, &Label, &StatusScheme);
	StatusScheme.VSplitLeft(MarginExtraSmall, nullptr, &StatusScheme);
	if(DoButton_Menu(&s_ApplyButton, TCLocalize("Apply"), 0, &Button))
	{
		GameClient()->m_StatusBar.ApplyStatusBarScheme(g_Config.m_TcStatusBarScheme);
		GameClient()->m_StatusBar.UpdateStatusBarScheme(g_Config.m_TcStatusBarScheme);
		s_SelectedItem = -1;
	}
	SLabelProperties SchemeProps;
	SchemeProps.m_MaxWidth = Label.w;
	SchemeProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Label, pSchemeLabel, FontSize, TEXTALIGN_MR, SchemeProps);
	static CLineInput s_StatusScheme(g_Config.m_TcStatusBarScheme, sizeof(g_Config.m_TcStatusBarScheme));
	s_StatusScheme.SetEmptyText("");
	Ui()->DoEditBox(&s_StatusScheme, &StatusScheme, EditBoxFontSize);

	static std::vector<const char *> s_DropDownNames = {};
	for(const CStatusItem &StatusItemType : GameClient()->m_StatusBar.m_StatusItemTypes)
		if(s_DropDownNames.size() != GameClient()->m_StatusBar.m_StatusItemTypes.size())
			s_DropDownNames.push_back(StatusItemType.m_aName);

	static CUi::SDropDownState s_DropDownState;
	static CScrollRegion s_DropDownScrollRegion;
	s_DropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_DropDownScrollRegion;
	CUIRect DropDownRect;

	StatusButtons.VSplitMid(&DropDownRect, &StatusButtons, MarginSmall);
	const int TypeSelectedNew = Ui()->DoDropDown(&DropDownRect, s_TypeSelectedOld, s_DropDownNames.data(), s_DropDownNames.size(), s_DropDownState);
	if(s_TypeSelectedOld != TypeSelectedNew)
	{
		s_TypeSelectedOld = TypeSelectedNew;
		if(s_SelectedItem >= 0)
		{
			GameClient()->m_StatusBar.m_StatusBarItems[s_SelectedItem] = &GameClient()->m_StatusBar.m_StatusItemTypes[s_TypeSelectedOld];
			GameClient()->m_StatusBar.UpdateStatusBarScheme(g_Config.m_TcStatusBarScheme);
		}
	}
	CUIRect ButtonL, ButtonR;
	StatusButtons.VSplitMid(&ButtonL, &ButtonR, MarginSmall);
	size_t NumItems = GameClient()->m_StatusBar.m_StatusBarItems.size();
	if(DoButton_Menu(&s_AddButton, TCLocalize("Add Item"), 0, &ButtonL) && s_TypeSelectedOld >= 0 && NumItems < 128)
	{
		GameClient()->m_StatusBar.m_StatusBarItems.push_back(&GameClient()->m_StatusBar.m_StatusItemTypes[s_TypeSelectedOld]);
		GameClient()->m_StatusBar.UpdateStatusBarScheme(g_Config.m_TcStatusBarScheme);
		s_SelectedItem = (int)GameClient()->m_StatusBar.m_StatusBarItems.size() - 1;
	}
	if(DoButton_Menu(&s_RemoveButton, TCLocalize("Remove Item"), 0, &ButtonR) && s_SelectedItem >= 0)
	{
		GameClient()->m_StatusBar.m_StatusBarItems.erase(GameClient()->m_StatusBar.m_StatusBarItems.begin() + s_SelectedItem);
		GameClient()->m_StatusBar.UpdateStatusBarScheme(g_Config.m_TcStatusBarScheme);
		s_SelectedItem = -1;
	}

	// color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcStatusBarColor)).WithAlpha(0.5f)
	StatusBar.Draw(ColorRGBA(0, 0, 0, 0.5f), IGraphics::CORNER_ALL, 5.0f);
	int ItemCount = GameClient()->m_StatusBar.m_StatusBarItems.size();
	float AvailableWidth = StatusBar.w;
	// AvailableWidth -= (ItemCount - 1) * MarginSmall;
	AvailableWidth -= MarginSmall;
	StatusBar.VSplitLeft(MarginExtraSmall, nullptr, &StatusBar);
	float ItemWidth = AvailableWidth / (float)std::max(1, ItemCount);
	CUIRect StatusItemButton;
	static std::vector<CButtonContainer *> s_pItemButtons;
	static std::vector<CButtonContainer> s_ItemButtons;
	static vec2 s_ActivePos = vec2(0.0f, 0.0f);
	class CSwapItem
	{
	public:
		vec2 m_InitialPosition = vec2(0.0f, 0.0f);
		float m_Duration = 0.0f;
	};

	static std::vector<CSwapItem> s_ItemSwaps;

	if((int)s_ItemButtons.size() != ItemCount)
	{
		s_ItemSwaps.resize(ItemCount);
		s_pItemButtons.resize(ItemCount);
		s_ItemButtons.resize(ItemCount);
		for(int i = 0; i < ItemCount; ++i)
		{
			s_pItemButtons[i] = &s_ItemButtons[i];
		}
	}
	bool StatusItemActive = false;
	int HotStatusIndex = 0;
	for(int i = 0; i < ItemCount; ++i)
	{
		if(Ui()->ActiveItem() == s_pItemButtons[i])
		{
			StatusItemActive = true;
			HotStatusIndex = i;
		}
	}

	for(int i = 0; i < ItemCount; ++i)
	{
		// if(i > 0)
		//	StatusBar.VSplitLeft(MarginSmall, nullptr, &StatusBar);
		StatusBar.VSplitLeft(ItemWidth, &StatusItemButton, &StatusBar);
		StatusItemButton.HMargin(MarginSmall, &StatusItemButton);
		StatusItemButton.VMargin(MarginExtraSmall, &StatusItemButton);
		CStatusItem *StatusItem = GameClient()->m_StatusBar.m_StatusBarItems[i];
		ColorRGBA Col = ColorRGBA(1.0f, 1.0f, 1.0f, 0.5f);
		if(s_SelectedItem == i)
			Col = ColorRGBA(1.0f, 0.35f, 0.35f, 0.75f);
		CUIRect TempItemButton = StatusItemButton;
		TempItemButton.y = 0, TempItemButton.h = 10000.0f;
		if(StatusItemActive && Ui()->ActiveItem() != s_pItemButtons[i] && Ui()->MouseInside(&TempItemButton))
		{
			std::swap(s_pItemButtons[i], s_pItemButtons[HotStatusIndex]);
			std::swap(GameClient()->m_StatusBar.m_StatusBarItems[i], GameClient()->m_StatusBar.m_StatusBarItems[HotStatusIndex]);
			s_SelectedItem = -2;
			s_ItemSwaps[HotStatusIndex].m_InitialPosition = vec2(StatusItemButton.x, StatusItemButton.y);
			s_ItemSwaps[HotStatusIndex].m_Duration = 0.15f;
			s_ItemSwaps[i].m_InitialPosition = vec2(s_ActivePos.x, s_ActivePos.y);
			s_ItemSwaps[i].m_Duration = 0.15f;
			GameClient()->m_StatusBar.UpdateStatusBarScheme(g_Config.m_TcStatusBarScheme);
		}
		TempItemButton = StatusItemButton;
		s_ItemSwaps[i].m_Duration = std::max(0.0f, s_ItemSwaps[i].m_Duration - Client()->RenderFrameTime());
		if(s_ItemSwaps[i].m_Duration > 0.0f)
		{
			float Progress = std::pow(2.0, -5.0 * (1.0 - s_ItemSwaps[i].m_Duration / 0.15f));
			TempItemButton.x = mix(TempItemButton.x, s_ItemSwaps[i].m_InitialPosition.x, Progress);
		}
		if(DoButtonLineSize_Menu(s_pItemButtons[i], StatusItem->m_aDisplayName, 0, &TempItemButton, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, Col))
		{
			if(s_SelectedItem == -2)
				s_SelectedItem++;
			else if(s_SelectedItem != i)
			{
				s_SelectedItem = i;
				for(int t = 0; t < (int)GameClient()->m_StatusBar.m_StatusItemTypes.size(); ++t)
					if(str_comp(GameClient()->m_StatusBar.m_StatusItemTypes[t].m_aName, StatusItem->m_aName) == 0)
						s_TypeSelectedOld = t;
			}
			else
			{
				s_SelectedItem = -1;
				s_TypeSelectedOld = -1;
			}
		}
		if(Ui()->ActiveItem() == s_pItemButtons[i])
			s_ActivePos = vec2(StatusItemButton.x, StatusItemButton.y);
	}
	if(!StatusItemActive)
		s_SelectedItem = std::max(-1, s_SelectedItem);
}

void CMenus::RenderSettingsTClientInfo(CUIRect MainView)
{
	CUIRect LeftView, RightView, Button, Label, LowerLeftView;
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), LeftView);
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), RightView);
		LeftView.Margin(TClientLiquidGlass::Px(14.0f), &LeftView);
		RightView.Margin(TClientLiquidGlass::Px(14.0f), &RightView);
	}
	LeftView.HSplitMid(&LeftView, &LowerLeftView, 0.0f);

	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("TClient Links"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

	static CButtonContainer s_DiscordButton, s_WebsiteButton, s_GithubButton, s_SupportButton;
	CUIRect ButtonLeft, ButtonRight;

	LeftView.HSplitTop(LineSize * 2.0f, &Button, &LeftView);
	Button.VSplitMid(&ButtonLeft, &ButtonRight, MarginSmall);
	if(DoButtonLineSize_Menu(&s_DiscordButton, TCLocalize("Discord"), 0, &ButtonLeft, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		Client()->ViewLink("https://discord.gg/fBvhH93Bt6");
	if(DoButtonLineSize_Menu(&s_WebsiteButton, TCLocalize("Website"), 0, &ButtonRight, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		Client()->ViewLink("https://tclient.app/");

	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	LeftView.HSplitTop(LineSize * 2.0f, &Button, &LeftView);
	Button.VSplitMid(&ButtonLeft, &ButtonRight, MarginSmall);

	if(DoButtonLineSize_Menu(&s_GithubButton, TCLocalize("Github"), 0, &ButtonLeft, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		Client()->ViewLink("https://github.com/sjrc6/TaterClient-ddnet");
	if(DoButtonLineSize_Menu(&s_SupportButton, TCLocalize("Support ♥"), 0, &ButtonRight, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		Client()->ViewLink("https://ko-fi.com/Totar");

	LeftView = LowerLeftView;
	LeftView.HSplitBottom(LineSize * 4.0f + MarginSmall * 2.0f + HeadlineFontSize, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Config Files"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

	char aBuf[128 + IO_MAX_PATH_LENGTH];
	CUIRect TClientConfig, ProfilesFile, WarlistFile, ChatbindsFile;

	LeftView.HSplitTop(LineSize * 2.0f, &Button, &LeftView);
	Button.VSplitMid(&TClientConfig, &ProfilesFile, MarginSmall);

	static CButtonContainer s_Config, s_Profiles, s_Warlist, s_Chatbinds;
	if(DoButtonLineSize_Menu(&s_Config, TCLocalize("TClient Settings"), 0, &TClientConfig, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, s_aConfigDomains[ConfigDomain::TCLIENT].m_aConfigPath, aBuf, sizeof(aBuf));
		Client()->ViewFile(aBuf);
	}
	if(DoButtonLineSize_Menu(&s_Profiles, TCLocalize("Profiles"), 0, &ProfilesFile, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, s_aConfigDomains[ConfigDomain::TCLIENTPROFILES].m_aConfigPath, aBuf, sizeof(aBuf));
		Client()->ViewFile(aBuf);
	}
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

	LeftView.HSplitTop(LineSize * 2.0f, &Button, &LeftView);
	Button.VSplitMid(&WarlistFile, &ChatbindsFile, MarginSmall);

	if(DoButtonLineSize_Menu(&s_Warlist, TCLocalize("War List"), 0, &WarlistFile, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, s_aConfigDomains[ConfigDomain::TCLIENTWARLIST].m_aConfigPath, aBuf, sizeof(aBuf));
		Client()->ViewFile(aBuf);
	}
	if(DoButtonLineSize_Menu(&s_Chatbinds, TCLocalize("Chat Binds"), 0, &ChatbindsFile, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, s_aConfigDomains[ConfigDomain::TCLIENTCHATBINDS].m_aConfigPath, aBuf, sizeof(aBuf));
		Client()->ViewFile(aBuf);
	}

	// =======RIGHT VIEW========
	static CScrollRegion s_InfoRightScroll;
	CScrollRegionParams InfoScrollParams;
	InfoScrollParams.m_ScrollUnit = TClientLiquidGlass::Px(46.0f);
	InfoScrollParams.m_ScrollbarThickness = TClientLiquidGlass::Px(7.0f);
	InfoScrollParams.m_ScrollbarMargin = TClientLiquidGlass::Px(2.0f);
	InfoScrollParams.m_GlassEdgeFadeSurface = -1;
	s_InfoRightScroll.Begin(&RightView, &InfoScrollParams);
	const float InfoRightStartY = RightView.y;

	RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("TClient Developers"), HeadlineFontSize, TEXTALIGN_ML);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);

	const float TeeSize = 50.0f;
	const float CardSize = TeeSize + MarginSmall;
	CUIRect TeeRect, DevCardRect;
	static CButtonContainer s_LinkButton1, s_LinkButton2, s_LinkButton3, s_LinkButton4, s_LinkButton5;
	{
		RightView.HSplitTop(CardSize, &DevCardRect, &RightView);
		DevCardRect.VSplitLeft(CardSize, &TeeRect, &Label);
		Label.VSplitLeft(TextRender()->TextWidth(LineSize, "Tater"), &Label, &Button);
		Button.VSplitLeft(MarginSmall, nullptr, &Button);
		Button.w = LineSize, Button.h = LineSize, Button.y = Label.y + (Label.h / 2.0f - Button.h / 2.0f);
		Ui()->DoLabel(&Label, "Tater", LineSize, TEXTALIGN_ML);
		if(Ui()->DoButton_FontIcon(&s_LinkButton1, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &Button, IGraphics::CORNER_ALL))
			Client()->ViewLink("https://github.com/sjrc6");
		RenderDevSkin(TeeRect.Center(), 50.0f, "glow_mermyfox", "mermyfox", true, 0, 0, 0, false, true, ColorRGBA(0.92f, 0.29f, 0.48f, 1.0f), ColorRGBA(0.55f, 0.64f, 0.76f, 1.0f));
	}
	{
		RightView.HSplitTop(CardSize, &DevCardRect, &RightView);
		DevCardRect.VSplitLeft(CardSize, &TeeRect, &Label);
		Label.VSplitLeft(TextRender()->TextWidth(LineSize, "SollyBunny / bun bun"), &Label, &Button);
		Button.VSplitLeft(MarginSmall, nullptr, &Button);
		Button.w = LineSize, Button.h = LineSize, Button.y = Label.y + (Label.h / 2.0f - Button.h / 2.0f);
		Ui()->DoLabel(&Label, "SollyBunny / bun bun", LineSize, TEXTALIGN_ML);
		if(Ui()->DoButton_FontIcon(&s_LinkButton3, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &Button, IGraphics::CORNER_ALL))
			Client()->ViewLink("https://github.com/SollyBunny");
		RenderDevSkin(TeeRect.Center(), 50.0f, "tuzi", "tuzi", false, 0, 0, 2, true, true, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f));
	}
	{
		RightView.HSplitTop(CardSize, &DevCardRect, &RightView);
		DevCardRect.VSplitLeft(CardSize, &TeeRect, &Label);
		Label.VSplitLeft(TextRender()->TextWidth(LineSize, "PeBox"), &Label, &Button);
		Button.VSplitLeft(MarginSmall, nullptr, &Button);
		Button.w = LineSize, Button.h = LineSize, Button.y = Label.y + (Label.h / 2.0f - Button.h / 2.0f);
		Ui()->DoLabel(&Label, "PeBox", LineSize, TEXTALIGN_ML);
		if(Ui()->DoButton_FontIcon(&s_LinkButton2, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &Button, IGraphics::CORNER_ALL))
			Client()->ViewLink("https://github.com/danielkempf");
		RenderDevSkin(TeeRect.Center(), 50.0f, "greyfox", "greyfox", true, 0, 0, 2, false, true, ColorRGBA(0.00f, 0.09f, 1.00f, 1.00f), ColorRGBA(1.00f, 0.92f, 0.00f, 1.00f));
	}
	{
		RightView.HSplitTop(CardSize, &DevCardRect, &RightView);
		DevCardRect.VSplitLeft(CardSize, &TeeRect, &Label);
		Label.VSplitLeft(TextRender()->TextWidth(LineSize, "Teero"), &Label, &Button);
		Button.VSplitLeft(MarginSmall, nullptr, &Button);
		Button.w = LineSize, Button.h = LineSize, Button.y = Label.y + (Label.h / 2.0f - Button.h / 2.0f);
		Ui()->DoLabel(&Label, "Teero", LineSize, TEXTALIGN_ML);
		if(Ui()->DoButton_FontIcon(&s_LinkButton4, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &Button, IGraphics::CORNER_ALL))
			Client()->ViewLink("https://github.com/Teero888");
		RenderDevSkin(TeeRect.Center(), 50.0f, "glow_mermyfox", "mermyfox", true, 0, 0, 0, false, true, ColorRGBA(1.00f, 1.00f, 1.00f, 1.00f), ColorRGBA(1.00f, 0.02f, 0.13f, 1.00f));
	}
	{
		RightView.HSplitTop(CardSize, &DevCardRect, &RightView);
		DevCardRect.VSplitLeft(CardSize, &TeeRect, &Label);
		Label.VSplitLeft(TextRender()->TextWidth(LineSize, "ChillerDragon"), &Label, &Button);
		Button.VSplitLeft(MarginSmall, nullptr, &Button);
		Button.w = LineSize, Button.h = LineSize, Button.y = Label.y + (Label.h / 2.0f - Button.h / 2.0f);
		Ui()->DoLabel(&Label, "ChillerDragon", LineSize, TEXTALIGN_ML);
		if(Ui()->DoButton_FontIcon(&s_LinkButton5, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &Button, IGraphics::CORNER_ALL))
			Client()->ViewLink("https://github.com/ChillerDragon");
		RenderDevSkin(TeeRect.Center(), 50.0f, "glow_greensward", "greensward", false, 0, 0, 0, false, true, ColorRGBA(1.00f, 1.00f, 1.00f, 1.00f), ColorRGBA(1.00f, 0.02f, 0.13f, 1.00f));
	}

	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("Hide Settings Tabs"), HeadlineFontSize, TEXTALIGN_ML);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	CUIRect LeftSettings, RightSettings;

	RightView.VSplitMid(&LeftSettings, &RightSettings, MarginSmall);
	RightView.HSplitTop(LineSize * 3.5f, nullptr, &RightView);

	const char *apTabNames[] = {
		TCLocalize("Settings"),
		TCLocalize("Bind Wheel"),
		TCLocalize("War List"),
		TCLocalize("Chat Binds"),
		TCLocalize("Ping", "TClient settings"),
		TCLocalize("Info"),
		TCLocalize("Statusbar"),
		TCLocalize("Assets"),
		TCLocalize("Gradient")};
	static int s_aShowTabs[NUMBER_OF_TCLIENT_TABS] = {};
	static bool s_ShowTabsInit = false;
	if(!s_ShowTabsInit)
	{
		// 首次打开本页时从配置回填勾选态:否则静态零值把已隐藏的标签当成
		// 未勾选,一进页面就整排写 0,把隐藏状态悄悄清掉
		for(int i = 0; i < NUMBER_OF_TCLIENT_TABS; ++i)
			s_aShowTabs[i] = IsFlagSet(g_Config.m_TcTClientSettingsTabs, i) ? 1 : 0;
		s_ShowTabsInit = true;
	}
	for(int i = 0; i < NUMBER_OF_TCLIENT_TABS; ++i)
	{
		DoButton_CheckBoxAutoVMarginAndSet(&s_aShowTabs[i], apTabNames[i], &s_aShowTabs[i], i % 2 == 0 ? &LeftSettings : &RightSettings, LineSize);
		SetFlag(g_Config.m_TcTClientSettingsTabs, i, s_aShowTabs[i]);
	}

	CUIRect InfoRightContent = RightView;
	InfoRightContent.y = InfoRightStartY;
	InfoRightContent.h = std::max(0.0f, std::max(LeftSettings.y, RightSettings.y) - InfoRightStartY + MarginSmall);
	s_InfoRightScroll.AddRect(InfoRightContent);
	s_InfoRightScroll.End();

	// RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	// Ui()->DoLabel(&Label, TCLocalize("Integration"), HeadlineFontSize, TEXTALIGN_ML);
	// RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	// DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcDiscordRPC, TCLocalize("Enable Discord Integration"), &g_Config.m_TcDiscordRPC, &RightView, LineSize);
}

void CMenus::RenderSettingsTClientProfiles(CUIRect MainView)
{
	int *pCurrentUseCustomColor = m_Dummy ? &g_Config.m_ClDummyUseCustomColor : &g_Config.m_ClPlayerUseCustomColor;

	const char *pCurrentSkinName = m_Dummy ? g_Config.m_ClDummySkin : g_Config.m_ClPlayerSkin;
	const unsigned CurrentColorBody = *pCurrentUseCustomColor == 1 ? (m_Dummy ? g_Config.m_ClDummyColorBody : g_Config.m_ClPlayerColorBody) : -1;
	const unsigned CurrentColorFeet = *pCurrentUseCustomColor == 1 ? (m_Dummy ? g_Config.m_ClDummyColorFeet : g_Config.m_ClPlayerColorFeet) : -1;
	const int CurrentFlag = m_Dummy ? g_Config.m_ClDummyCountry : g_Config.m_PlayerCountry;
	const int Emote = m_Dummy ? g_Config.m_ClDummyDefaultEyes : g_Config.m_ClPlayerDefaultEyes;
	const char *pCurrentName = m_Dummy ? g_Config.m_ClDummyName : g_Config.m_PlayerName;
	const char *pCurrentClan = m_Dummy ? g_Config.m_ClDummyClan : g_Config.m_PlayerClan;

	const CProfile CurrentProfile(
		CurrentColorBody,
		CurrentColorFeet,
		CurrentFlag,
		Emote,
		pCurrentSkinName,
		pCurrentName,
		pCurrentClan);

	static int s_SelectedProfile = -1;

	CUIRect Label, Button;

	auto RenderProfile = [&](CUIRect Rect, const CProfile &Profile, bool Main) {
		auto RenderCross = [&](CUIRect Cross, float MaxSize = 0.0f) {
			float MaxExtent = std::max(Cross.w, Cross.h);
			if(MaxSize > 0.0f && MaxExtent > MaxSize)
				MaxExtent = MaxSize;
			TextRender()->TextColor(ColorRGBA(1.0f, 0.0f, 0.0f));
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			const auto TextBoundingBox = TextRender()->TextBoundingBox(MaxExtent * 0.8f, FontIcon::XMARK);
			TextRender()->Text(Cross.x + (Cross.w - TextBoundingBox.m_W) / 2.0f, Cross.y + (Cross.h - TextBoundingBox.m_H) / 2.0f, MaxExtent * 0.8f, FontIcon::XMARK);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		};
		{
			CUIRect Skin;
			Rect.VSplitLeft(50.0f, &Skin, &Rect);
			if(!Main && Profile.m_SkinName[0] == '\0')
			{
				RenderCross(Skin, 20.0f);
			}
			else
			{
				CTeeRenderInfo TeeRenderInfo;
				TeeRenderInfo.Apply(GameClient()->m_Skins.Find(Profile.m_SkinName));
				TeeRenderInfo.ApplyColors(Profile.m_BodyColor >= 0 && Profile.m_FeetColor > 0, Profile.m_BodyColor, Profile.m_FeetColor);
				TeeRenderInfo.m_Size = 50.0f;
				const vec2 Pos = Skin.Center() + vec2(0.0f, TeeRenderInfo.m_Size / 10.0f); // Prevent overflow from hats
				vec2 Dir = vec2(1.0f, 0.0f);
				if(Main)
					RenderTeeCute(CAnimState::GetIdle(), &TeeRenderInfo, std::max(0, Profile.m_Emote), Dir, Pos, false);
				else
					RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeRenderInfo, std::max(0, Profile.m_Emote), Dir, Pos);
			}
		}
		Rect.VSplitLeft(5.0f, nullptr, &Rect);
		{
			CUIRect Colors;
			Rect.VSplitLeft(10.0f, &Colors, &Rect);
			CUIRect BodyColor{Colors.Center().x - 5.0f, Colors.Center().y - 11.0f, 10.0f, 10.0f};
			CUIRect FeetColor{Colors.Center().x - 5.0f, Colors.Center().y + 1.0f, 10.0f, 10.0f};
			if(Profile.m_BodyColor >= 0 && Profile.m_FeetColor > 0)
			{
				// Body Color
				Graphics()->DrawRect(BodyColor.x, BodyColor.y, BodyColor.w, BodyColor.h,
					color_cast<ColorRGBA>(ColorHSLA(Profile.m_BodyColor).UnclampLighting(ColorHSLA::DARKEST_LGT)).WithAlpha(1.0f),
					IGraphics::CORNER_ALL, 2.0f);
				// Feet Color;
				Graphics()->DrawRect(FeetColor.x, FeetColor.y, FeetColor.w, FeetColor.h,
					color_cast<ColorRGBA>(ColorHSLA(Profile.m_FeetColor).UnclampLighting(ColorHSLA::DARKEST_LGT)).WithAlpha(1.0f),
					IGraphics::CORNER_ALL, 2.0f);
			}
			else
			{
				RenderCross(BodyColor);
				RenderCross(FeetColor);
			}
		}
		Rect.VSplitLeft(5.0f, nullptr, &Rect);
		{
			CUIRect Flag;
			Rect.VSplitRight(50.0f, &Rect, &Flag);
			Flag = {Flag.x, Flag.y + (Flag.h - 25.0f) / 2.0f, Flag.w, 25.0f};
			if(Profile.m_CountryFlag == -2)
				RenderCross(Flag, 20.0f);
			else if(!GameClient()->StreamerDefaultFlags())
				GameClient()->m_CountryFlags.Render(Profile.m_CountryFlag, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), Flag.x, Flag.y, Flag.w, Flag.h);
		}
		Rect.VSplitRight(5.0f, &Rect, nullptr);
		{
			const float Height = Rect.h / 3.0f;
			if(Main)
			{
				char aBuf[256];
				Rect.HSplitTop(Height, &Label, &Rect);
				str_format(aBuf, sizeof(aBuf), TCLocalize("Name: %s"), Profile.m_Name);
				Ui()->DoLabel(&Label, aBuf, Height / LineSize * FontSize, TEXTALIGN_ML);
				Rect.HSplitTop(Height, &Label, &Rect);
				str_format(aBuf, sizeof(aBuf), TCLocalize("Clan: %s"), Profile.m_Clan);
				Ui()->DoLabel(&Label, aBuf, Height / LineSize * FontSize, TEXTALIGN_ML);
				Rect.HSplitTop(Height, &Label, &Rect);
				str_format(aBuf, sizeof(aBuf), TCLocalize("Skin: %s"), Profile.m_SkinName);
				Ui()->DoLabel(&Label, aBuf, Height / LineSize * FontSize, TEXTALIGN_ML);
			}
			else
			{
				Rect.HSplitTop(Height, &Label, &Rect);
				Ui()->DoLabel(&Label, Profile.m_Name, Height / LineSize * FontSize, TEXTALIGN_ML);
				Rect.HSplitTop(Height, &Label, &Rect);
				Ui()->DoLabel(&Label, Profile.m_Clan, Height / LineSize * FontSize, TEXTALIGN_ML);
			}
		}
	};

	const bool GlassProfiles = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	static int s_AllowDelete = 0;
	{
		CUIRect Top;
		const float SettingsRowsH = 6.0f * (LineSize + MarginExtraSmall + 2.0f);
		const float ActionsRowsH = (s_AllowDelete ? 4.0f : 2.0f) * 35.0f + LineSize + MarginExtraSmall;
		const float PreviewRowsH = 2.0f * (LineSize + MarginSmall + 50.0f);
		const float TopH = std::min(MainView.h * 0.56f, std::max({160.0f, SettingsRowsH, ActionsRowsH, PreviewRowsH}) + (GlassProfiles ? TClientLiquidGlass::Px(20.0f) : 0.0f));
		MainView.HSplitTop(TopH, &Top, &MainView);
		if(GlassProfiles)
		{
			TClientLiquidGlass::DrawIosGroupCard(Graphics(), Top);
			Top.Margin(TClientLiquidGlass::Px(10.0f), &Top);
		}
		CUIRect Profiles, Settings, Actions;
		Top.VSplitLeft(std::min(Top.w * 0.42f, TClientLiquidGlass::Px(300.0f)), &Profiles, &Top);
		{
			CUIRect Skin;
			Profiles.HSplitTop(LineSize, &Label, &Profiles);
			Ui()->DoLabel(&Label, TCLocalize("Your profile"), FontSize, TEXTALIGN_ML);
			Profiles.HSplitTop(MarginSmall, nullptr, &Profiles);
			Profiles.HSplitTop(50.0f, &Skin, &Profiles);
			RenderProfile(Skin, CurrentProfile, true);

			// After load
			if(s_SelectedProfile != -1 && s_SelectedProfile < (int)GameClient()->m_SkinProfiles.m_Profiles.size())
			{
				Profiles.HSplitTop(MarginSmall, nullptr, &Profiles);
				Profiles.HSplitTop(LineSize, &Label, &Profiles);
				Ui()->DoLabel(&Label, TCLocalize("After Load"), FontSize, TEXTALIGN_ML);
				Profiles.HSplitTop(MarginSmall, nullptr, &Profiles);
				Profiles.HSplitTop(50.0f, &Skin, &Profiles);

				CProfile LoadProfile = CurrentProfile;
				const CProfile &Profile = GameClient()->m_SkinProfiles.m_Profiles[s_SelectedProfile];
				if(g_Config.m_TcProfileSkin && strlen(Profile.m_SkinName) != 0)
					str_copy(LoadProfile.m_SkinName, Profile.m_SkinName);
				if(g_Config.m_TcProfileColors && Profile.m_BodyColor != -1 && Profile.m_FeetColor != -1)
				{
					LoadProfile.m_BodyColor = Profile.m_BodyColor;
					LoadProfile.m_FeetColor = Profile.m_FeetColor;
				}
				if(g_Config.m_TcProfileEmote && Profile.m_Emote != -1)
					LoadProfile.m_Emote = Profile.m_Emote;
				if(g_Config.m_TcProfileName && strlen(Profile.m_Name) != 0)
					str_copy(LoadProfile.m_Name, Profile.m_Name);
				if(g_Config.m_TcProfileClan && (strlen(Profile.m_Clan) != 0 || g_Config.m_TcProfileOverwriteClanWithEmpty))
					str_copy(LoadProfile.m_Clan, Profile.m_Clan);
				if(g_Config.m_TcProfileFlag && Profile.m_CountryFlag != -2)
					LoadProfile.m_CountryFlag = Profile.m_CountryFlag;

				RenderProfile(Skin, LoadProfile, true);
			}
		}
		Top.VSplitLeft(20.0f, nullptr, &Top);
		Top.VSplitMid(&Settings, &Actions, 20.0f);
		{
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcProfileSkin, TCLocalize("Save/Load Skin"), &g_Config.m_TcProfileSkin, &Settings, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcProfileColors, TCLocalize("Save/Load Colors"), &g_Config.m_TcProfileColors, &Settings, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcProfileEmote, TCLocalize("Save/Load Emote"), &g_Config.m_TcProfileEmote, &Settings, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcProfileName, TCLocalize("Save/Load Name"), &g_Config.m_TcProfileName, &Settings, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcProfileClan, TCLocalize("Save/Load Clan"), &g_Config.m_TcProfileClan, &Settings, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcProfileFlag, TCLocalize("Save/Load Flag"), &g_Config.m_TcProfileFlag, &Settings, LineSize);
		}
		{
			Actions.HSplitTop(30.0f, &Button, &Actions);
			static CButtonContainer s_LoadButton;
			if(DoButton_Menu(&s_LoadButton, TCLocalize("Load"), 0, &Button))
			{
				if(s_SelectedProfile != -1 && s_SelectedProfile < (int)GameClient()->m_SkinProfiles.m_Profiles.size())
				{
					CProfile LoadProfile = GameClient()->m_SkinProfiles.m_Profiles[s_SelectedProfile];
					GameClient()->m_SkinProfiles.ApplyProfile(m_Dummy, LoadProfile);
				}
			}
			Actions.HSplitTop(5.0f, nullptr, &Actions);

			Actions.HSplitTop(30.0f, &Button, &Actions);
			static CButtonContainer s_SaveButton;
			if(DoButton_Menu(&s_SaveButton, TCLocalize("Save"), 0, &Button))
			{
				GameClient()->m_SkinProfiles.AddProfile(
					g_Config.m_TcProfileColors ? CurrentColorBody : -1,
					g_Config.m_TcProfileColors ? CurrentColorFeet : -1,
					g_Config.m_TcProfileFlag ? CurrentFlag : -2,
					g_Config.m_TcProfileEmote ? Emote : -1,
					g_Config.m_TcProfileSkin ? pCurrentSkinName : "",
					g_Config.m_TcProfileName ? pCurrentName : "",
					g_Config.m_TcProfileClan ? pCurrentClan : "");
			}
			Actions.HSplitTop(5.0f, nullptr, &Actions);

			DoButton_CheckBoxAutoVMarginAndSet(&s_AllowDelete, TCLocalize("Enable Deleting"), &s_AllowDelete, &Actions, LineSize);
			Actions.HSplitTop(5.0f, nullptr, &Actions);

			if(s_AllowDelete)
			{
				Actions.HSplitTop(30.0f, &Button, &Actions);
				static CButtonContainer s_DeleteButton;
				if(DoButton_Menu(&s_DeleteButton, TCLocalize("Delete"), 0, &Button))
					if(s_SelectedProfile != -1 && s_SelectedProfile < (int)GameClient()->m_SkinProfiles.m_Profiles.size())
						GameClient()->m_SkinProfiles.m_Profiles.erase(GameClient()->m_SkinProfiles.m_Profiles.begin() + s_SelectedProfile);
				Actions.HSplitTop(5.0f, nullptr, &Actions);

				Actions.HSplitTop(30.0f, &Button, &Actions);
				static CButtonContainer s_OverrideButton;
				if(DoButton_Menu(&s_OverrideButton, TCLocalize("Override"), 0, &Button))
				{
					if(s_SelectedProfile != -1 && s_SelectedProfile < (int)GameClient()->m_SkinProfiles.m_Profiles.size())
					{
						GameClient()->m_SkinProfiles.m_Profiles[s_SelectedProfile] = CProfile(
							g_Config.m_TcProfileColors ? CurrentColorBody : -1,
							g_Config.m_TcProfileColors ? CurrentColorFeet : -1,
							g_Config.m_TcProfileFlag ? CurrentFlag : -2,
							g_Config.m_TcProfileEmote ? Emote : -1,
							g_Config.m_TcProfileSkin ? pCurrentSkinName : "",
							g_Config.m_TcProfileName ? pCurrentName : "",
							g_Config.m_TcProfileClan ? pCurrentClan : "");
					}
				}
			}
		}
	}
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	{
		CUIRect Options;
		MainView.HSplitTop(LineSize, &Options, &MainView);

		Options.VSplitLeft(150.0f, &Button, &Options);
		if(DoButton_CheckBox(&m_Dummy, TCLocalize("Dummy"), m_Dummy, &Button))
			m_Dummy = 1 - m_Dummy;

		Options.VSplitLeft(150.0f, &Button, &Options);
		static int s_CustomColorId = 0;
		if(DoButton_CheckBox(&s_CustomColorId, TCLocalize("Custom colors"), *pCurrentUseCustomColor, &Button))
		{
			*pCurrentUseCustomColor = *pCurrentUseCustomColor ? 0 : 1;
			SetNeedSendInfo();
		}

		Button = Options;
		if(DoButton_CheckBox(&g_Config.m_TcProfileOverwriteClanWithEmpty, TCLocalize("Overwrite clan even if empty"), g_Config.m_TcProfileOverwriteClanWithEmpty, &Button))
			g_Config.m_TcProfileOverwriteClanWithEmpty = 1 - g_Config.m_TcProfileOverwriteClanWithEmpty;
	}
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	{
		CUIRect SelectorRect;
		MainView.HSplitBottom(LineSize + MarginSmall, &MainView, &SelectorRect);
		SelectorRect.HSplitTop(MarginSmall, nullptr, &SelectorRect);

		static CButtonContainer s_ProfilesFile;
		SelectorRect.VSplitLeft(130.0f, &Button, &SelectorRect);
		if(DoButton_Menu(&s_ProfilesFile, TCLocalize("Profiles file"), 0, &Button))
		{
			char aBuf[IO_MAX_PATH_LENGTH];
			Storage()->GetCompletePath(IStorage::TYPE_SAVE, s_aConfigDomains[ConfigDomain::TCLIENTPROFILES].m_aConfigPath, aBuf, sizeof(aBuf));
			Client()->ViewFile(aBuf);
		}
	}

	if(GlassProfiles)
	{
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), MainView);
		MainView.Margin(TClientLiquidGlass::Px(6.0f), &MainView);
	}
	const std::vector<CProfile> &ProfileList = GameClient()->m_SkinProfiles.m_Profiles;
	static CListBox s_ListBox;
	const int ProfilesPerRow = std::max(1, (int)(MainView.w / (GlassProfiles ? TClientLiquidGlass::Px(200.0f) : 200.0f)));
	s_ListBox.DoStart(GlassProfiles ? TClientLiquidGlass::Px(50.0f) : 50.0f, ProfileList.size(), ProfilesPerRow, 3, s_SelectedProfile, &MainView, !GlassProfiles, IGraphics::CORNER_ALL, true);

	static std::vector<unsigned char> s_vProfileIds;
	s_vProfileIds.resize(ProfileList.size());

	for(size_t i = 0; i < ProfileList.size(); ++i)
	{
		CListboxItem Item = s_ListBox.DoNextItem(&s_vProfileIds[i], s_SelectedProfile >= 0 && (size_t)s_SelectedProfile == i);
		if(!Item.m_Visible)
			continue;

		RenderProfile(Item.m_Rect, ProfileList[i], false);
	}

	s_SelectedProfile = s_ListBox.DoEnd();
}

void CMenus::RenderSettingsTClientConfigs(CUIRect MainView)
{
	// hi hello, this is a relatively self contained mess, sorry if you're forking or need to modify this -Tater

	struct SIntStage
	{
		int m_Value;
	};
	struct SFloatStage
	{
		float m_Value;
	};
	struct SStrStage
	{
		std::string m_Value;
	};
	struct SColStage
	{
		unsigned m_Value;
	};
	static std::unordered_map<const SConfigVariable *, SIntStage> s_StagedInts;
	static std::unordered_map<const SConfigVariable *, SFloatStage> s_StagedFloats;
	static std::unordered_map<const SConfigVariable *, SStrStage> s_StagedStrs;
	static std::unordered_map<const SConfigVariable *, SColStage> s_StagedCols;

	struct SIntState
	{
		CLineInputNumber m_Input;
		int m_LastValue = 0;
		bool m_Inited = false;
	};
	struct SFloatState
	{
		CLineInputNumber m_Input;
		float m_LastValue = 0.0f;
		bool m_Inited = false;
	};
	struct SStrState
	{
		CLineInputBuffered<512> m_Input;
		bool m_Inited = false;
	};
	struct SColState
	{
		unsigned m_LastValue = 0;
		unsigned m_Working = 0;
		bool m_Inited = false;
	};
	static std::unordered_map<const SConfigVariable *, SIntState> s_IntInputs;
	static std::unordered_map<const SConfigVariable *, SFloatState> s_FloatInputs;
	static std::unordered_map<const SConfigVariable *, SStrState> s_StrInputs;
	static std::unordered_map<const SConfigVariable *, SColState> s_ColInputs;

	auto ClearStagedAndCaches = [&]() {
		s_StagedInts.clear();
		s_StagedFloats.clear();
		s_StagedStrs.clear();
		s_StagedCols.clear();
		s_IntInputs.clear();
		s_FloatInputs.clear();
		s_StrInputs.clear();
		s_ColInputs.clear();
	};

	char aFloatBuf[32];
	auto FormatFloat = [&](float Value, char *pBuf, size_t BufSize) {
		str_format(pBuf, BufSize, "%.9g", (double)Value);
	};
	(void)FormatFloat;

	size_t ChangesCount = 0;

	CUIRect ApplyBar, TopBar, ListArea;
	MainView.VSplitRight(5.0f, &MainView, nullptr); // padding for scrollbar
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	MainView.HSplitTop(LineSize + MarginSmall, &ApplyBar, &MainView);
	MainView.HSplitTop(LineSize + MarginSmall, &TopBar, &ListArea);
	ListArea.HSplitTop(MarginSmall, nullptr, &ListArea);
	if(TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		TClientLiquidGlass::DrawIosGroupCard(Graphics(), ListArea);
		ListArea.Margin(TClientLiquidGlass::Px(8.0f), &ListArea);
	}

	static CLineInputBuffered<128> s_SearchInput;

	ChangesCount = s_StagedInts.size() + s_StagedFloats.size() + s_StagedStrs.size() + s_StagedCols.size();
	{
		CUIRect LeftHalf, RightHalf;
		ApplyBar.VSplitMid(&LeftHalf, &RightHalf, 0.0f);
		CUIRect Row = LeftHalf;
		Row.HMargin(MarginSmall, &Row);
		Row.h = LineSize;
		Row.y = ApplyBar.y + (ApplyBar.h - LineSize) / 2.0f;

		const float BtnWidth = 120.0f;
		CUIRect ApplyBtn, ClearBtn, Counter;
		Row.VSplitLeft(BtnWidth, &ApplyBtn, &Row);
		Row.VSplitLeft(MarginSmall, nullptr, &Row);
		Row.VSplitLeft(BtnWidth, &ClearBtn, &Row);
		Row.VSplitLeft(MarginSmall, nullptr, &Counter);

		static CButtonContainer s_ApplyBtn, s_ClearBtn;
		const int ApplyStyle = ChangesCount > 0 ? 1 : -1;
		const int DisabledStyle = ChangesCount > 0 ? 0 : -1;
		const bool ApplyClicked = DoButton_Menu(&s_ApplyBtn, Localize("Apply Changes"), ApplyStyle, &ApplyBtn);
		if(ChangesCount > 0 && ApplyClicked)
		{
			// NOLINTBEGIN(bugprone-nondeterministic-pointer-iteration-order)
			for(const auto &It : s_StagedInts)
			{
				const SConfigVariable *pVar = It.first;
				char aCmd[256];
				str_format(aCmd, sizeof(aCmd), "%s %d", pVar->m_pScriptName, It.second.m_Value);
				Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
			}
			for(const auto &It : s_StagedFloats)
			{
				const SConfigVariable *pVar = It.first;
				char aCmd[256];
				str_format(aCmd, sizeof(aCmd), "%s %.9g", pVar->m_pScriptName, (double)It.second.m_Value);
				Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
			}
			for(const auto &It : s_StagedStrs)
			{
				const SConfigVariable *pVar = It.first;
				char aEsc[1024];
				aEsc[0] = '\0';
				char *pDst = aEsc;
				str_escape(&pDst, It.second.m_Value.c_str(), aEsc + sizeof(aEsc));
				char aCmd[1200];
				str_format(aCmd, sizeof(aCmd), "%s \"%s\"", pVar->m_pScriptName, aEsc);
				Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
			}
			for(const auto &It : s_StagedCols)
			{
				const SConfigVariable *pVar = It.first;
				char aCmd[256];
				str_format(aCmd, sizeof(aCmd), "%s %u", pVar->m_pScriptName, It.second.m_Value);
				Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
			}
			// NOLINTEND(bugprone-nondeterministic-pointer-iteration-order)
			ClearStagedAndCaches();
		}
		const bool ClearClicked = DoButton_Menu(&s_ClearBtn, Localize("Clear Changes"), DisabledStyle, &ClearBtn);
		if(ChangesCount > 0 && ClearClicked)
		{
			ClearStagedAndCaches();
		}

		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), Localize("Changes: %d"), (int)ChangesCount);
		Ui()->DoLabel(&Counter, aBuf, FontSize, TEXTALIGN_ML);

		CUIRect RightRow = RightHalf;
		RightRow.h = LineSize;
		RightRow.y = ApplyBar.y + (ApplyBar.h - LineSize) / 2.0f;
		const float RightInset = 24.0f;
		RightRow.VSplitLeft(RightInset, nullptr, &RightRow);
		CUIRect TopCol1, TopCol2;
		RightRow.VSplitMid(&TopCol1, &TopCol2, 0.0f);
		if(DoButton_CheckBox(&g_Config.m_TcUiShowTClient, Localize("TClient"), g_Config.m_TcUiShowTClient, &TopCol1))
			g_Config.m_TcUiShowTClient ^= 1;
		if(DoButton_CheckBox(&g_Config.m_TcUiCompactList, Localize("Compact List"), g_Config.m_TcUiCompactList, &TopCol2))
			g_Config.m_TcUiCompactList ^= 1;
	}

	const float SearchLabelW = 60.0f;
	{
		CUIRect SearchRow = TopBar;
		SearchRow.h = LineSize;
		SearchRow.y = TopBar.y + (TopBar.h - LineSize) / 2.0f;

		CUIRect LeftHalf, RightHalf;
		SearchRow.VSplitMid(&LeftHalf, &RightHalf, 0.0f);

		CUIRect SearchLabel, SearchEdit;
		LeftHalf.VSplitLeft(SearchLabelW, &SearchLabel, &SearchEdit);
		Ui()->DoLabel(&SearchLabel, Localize("Search"), FontSize, TEXTALIGN_ML);
		Ui()->DoClearableEditBox(&s_SearchInput, &SearchEdit, EditBoxFontSize);

		CUIRect RightCol1, RightCol2;
		const float RightInset2 = 24.0f;
		RightHalf.VSplitLeft(RightInset2, nullptr, &RightHalf);
		RightHalf.VSplitMid(&RightCol1, &RightCol2, 0.0f);
		if(DoButton_CheckBox(&g_Config.m_TcUiShowDDNet, Localize("DDNet"), g_Config.m_TcUiShowDDNet, &RightCol1))
			g_Config.m_TcUiShowDDNet ^= 1;
		if(DoButton_CheckBox(&g_Config.m_TcUiOnlyModified, Localize("Only modified"), g_Config.m_TcUiOnlyModified, &RightCol2))
			g_Config.m_TcUiOnlyModified ^= 1;
	}

	const int FlagMask = CFGFLAG_CLIENT;

	struct SEntry
	{
		const SConfigVariable *m_pVar;
	};
	std::vector<SEntry> vEntries;
	vEntries.reserve(256);

	auto Collector = [](const SConfigVariable *pVar, void *pUserData) {
		auto *pVec = static_cast<std::vector<SEntry> *>(pUserData);
		pVec->push_back({pVar});
	};
	ConfigManager()->PossibleConfigVariables("", FlagMask, Collector, &vEntries);

	auto DomainEnabled = [&](ConfigDomain Domain) {
		if(Domain == ConfigDomain::DDNET)
			return g_Config.m_TcUiShowDDNet != 0;
		if(Domain == ConfigDomain::TCLIENT)
			return g_Config.m_TcUiShowTClient != 0;
		// only show DDNet and TClient domains
		return false;
	};

	const char *pSearch = s_SearchInput.GetString();

	auto IsEffectiveDefaultVar = [&](const SConfigVariable *p) -> bool {
		if(p->m_Type == SConfigVariable::VAR_INT)
		{
			const SIntConfigVariable *pInt = static_cast<const SIntConfigVariable *>(p);
			auto It = s_StagedInts.find(p);
			int Value = It != s_StagedInts.end() ? It->second.m_Value : *pInt->m_pVariable;
			return Value == pInt->m_Default;
		}
		if(p->m_Type == SConfigVariable::VAR_FLOAT)
		{
			const SFloatConfigVariable *pFloat = static_cast<const SFloatConfigVariable *>(p);
			auto It = s_StagedFloats.find(p);
			float Value = It != s_StagedFloats.end() ? It->second.m_Value : *pFloat->m_pVariable;
			return Value == pFloat->m_Default;
		}
		if(p->m_Type == SConfigVariable::VAR_STRING)
		{
			const SStringConfigVariable *pStr = static_cast<const SStringConfigVariable *>(p);
			auto It = s_StagedStrs.find(p);
			const char *pValue = It != s_StagedStrs.end() ? It->second.m_Value.c_str() : pStr->m_pStr;
			return str_comp(pValue, pStr->m_pDefault) == 0;
		}
		if(p->m_Type == SConfigVariable::VAR_COLOR)
		{
			const SColorConfigVariable *pColor = static_cast<const SColorConfigVariable *>(p);
			auto It = s_StagedCols.find(p);
			unsigned Value = It != s_StagedCols.end() ? It->second.m_Value : *pColor->m_pVariable;
			return Value == pColor->m_Default;
		}
		return true;
	};

	std::vector<const SConfigVariable *> vpFiltered;
	vpFiltered.reserve(vEntries.size());
	for(const auto &E : vEntries)
	{
		const SConfigVariable *pVar = E.m_pVar;
		if(!DomainEnabled(pVar->m_ConfigDomain))
			continue;
		if(g_Config.m_TcUiOnlyModified && IsEffectiveDefaultVar(pVar))
			continue;
		if(pSearch && pSearch[0])
		{
				const char *pName = pVar->m_pScriptName ? pVar->m_pScriptName : "";
				const char *pHelp = pVar->m_pHelp ? pVar->m_pHelp : "";
				const char *pLocalizedHelp = TCLocalize(pHelp, "ConfigVariableHelp");
				if(!str_find_nocase(pName, pSearch) && !str_find_nocase(pHelp, pSearch) && !str_find_nocase(pLocalizedHelp, pSearch))
					continue;
		}
		vpFiltered.push_back(pVar);
	}

	std::sort(vpFiltered.begin(), vpFiltered.end(), [](const SConfigVariable *a, const SConfigVariable *b) {
		if(a->m_ConfigDomain != b->m_ConfigDomain)
			return a->m_ConfigDomain < b->m_ConfigDomain;
		return str_comp(a->m_pScriptName, b->m_pScriptName) < 0;
	});

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ForceShowScrollbar = true;
	s_ScrollRegion.Begin(&ListArea, &ScrollParams);

	ListArea.VSplitRight(5.0f, &ListArea, nullptr);
	CUIRect Content = ListArea;

	auto DomainName = [](ConfigDomain Domain) {
		switch(Domain)
		{
		case ConfigDomain::DDNET: return "DDNet";
		case ConfigDomain::TCLIENT: return "TClient";
		default: return "Other";
		}
	};

	ConfigDomain CurrentDomain = ConfigDomain::NUM;
	for(const SConfigVariable *pVar : vpFiltered)
	{
		if(pVar->m_ConfigDomain != CurrentDomain)
		{
			CurrentDomain = pVar->m_ConfigDomain;
			CUIRect Header;
			Content.HSplitTop(HeadlineHeight, &Header, &Content);
			if(s_ScrollRegion.AddRect(Header))
				Ui()->DoLabel(&Header, DomainName(CurrentDomain), HeadlineFontSize, TEXTALIGN_ML);
			Content.HSplitTop(MarginSmall, nullptr, &Content);
		}

		CUIRect RowItem;
		const float RowHeight = g_Config.m_TcUiCompactList ? (std::max(LineSize, ColorPickerLineSize) + 5.0f) : 55.0f;
		Content.HSplitTop(RowHeight, &RowItem, &Content);
		Content.HSplitTop(MarginExtraSmall, nullptr, &Content);
		const bool Visible = s_ScrollRegion.AddRect(RowItem);
		if(!Visible)
			continue;

		const bool Modified = !IsEffectiveDefaultVar(pVar);
		const ColorRGBA BgModified = ColorRGBA(1.0f, 0.8f, 0.0f, 0.15f);
		const ColorRGBA BgNormal = ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f);
		RowItem.Draw(Modified ? BgModified : BgNormal, IGraphics::CORNER_ALL, 6.0f);

		CUIRect RowContent;
		RowItem.Margin(5.0f, &RowContent);

		CUIRect TopLine, Below;
		if(g_Config.m_TcUiCompactList)
		{
			const float UsedHeight = (pVar->m_Type == SConfigVariable::VAR_COLOR) ? ColorPickerLineSize : LineSize;
			TopLine = RowContent;
			TopLine.h = UsedHeight;
			TopLine.y = round_to_int(RowContent.y + (RowContent.h - UsedHeight) / 2.0f);
			Below = RowContent;
		}
		else
		{
			RowContent.HSplitTop(LineSize, &TopLine, &Below);
		}
		CUIRect NameLine, Right;
		TopLine.VSplitRight(320.0f, &NameLine, &Right);
		NameLine.VSplitLeft(10.0f, nullptr, &NameLine);

		Ui()->DoLabel(&NameLine, pVar->m_pScriptName, FontSize, TEXTALIGN_ML);

		CUIRect Controls, ResetRect;
		Right.VSplitRight(120.0f, &Controls, &ResetRect);
		Controls.h = LineSize;
		Controls.y = TopLine.y + (TopLine.h - LineSize) / 2.0f;
		ResetRect.h = LineSize;
		ResetRect.y = Controls.y;
		Controls.VSplitRight(MarginSmall, &Controls, nullptr);

		const char *pHelp = pVar->m_pHelp ? pVar->m_pHelp : "";
		const char *pLocalizedHelp = TCLocalize(pHelp, "ConfigVariableHelp");
		if(!g_Config.m_TcUiCompactList)
		{
			CUIRect Help;
			Below.HSplitTop(TClientLiquidGlass::Px(2.0f), nullptr, &Below);
			Help = Below;
			Help.VSplitLeft(TClientLiquidGlass::Px(10.0f), nullptr, &Help);
			Help.VSplitRight(TClientLiquidGlass::Px(6.0f), &Help, nullptr);
			SLabelProperties HelpProps;
			HelpProps.m_MaxWidth = Help.w;
			HelpProps.m_EllipsisAtEnd = true;
			const CLabelResult LabelResult = Ui()->DoLabel(&Help, pLocalizedHelp, TClientLiquidGlass::Px(11.0f), TEXTALIGN_ML, HelpProps);
			if(LabelResult.m_Truncated)
				GameClient()->m_Tooltips.DoToolTip(pVar, &Help, pLocalizedHelp);
		}
		else
			GameClient()->m_Tooltips.DoToolTip(pVar, &RowItem, pLocalizedHelp);

		static std::unordered_map<const SConfigVariable *, CButtonContainer> s_ResetBtns;
		if(Modified && pVar->m_Type != SConfigVariable::VAR_COLOR)
		{
			CButtonContainer &ResetBtn = s_ResetBtns[pVar];
			if(DoButton_Menu(&ResetBtn, Localize("Reset"), 0, &ResetRect))
			{
				if(pVar->m_Type == SConfigVariable::VAR_INT)
				{
					const SIntConfigVariable *pInt = static_cast<const SIntConfigVariable *>(pVar);
					s_StagedInts[pVar] = {pInt->m_Default};
				}
				else if(pVar->m_Type == SConfigVariable::VAR_FLOAT)
				{
					const SFloatConfigVariable *pFloat = static_cast<const SFloatConfigVariable *>(pVar);
					s_StagedFloats[pVar] = {pFloat->m_Default};
				}
				else if(pVar->m_Type == SConfigVariable::VAR_STRING)
				{
					const SStringConfigVariable *pStr = static_cast<const SStringConfigVariable *>(pVar);
					s_StagedStrs[pVar] = {std::string(pStr->m_pDefault)};
				}
			}
		}

		if(pVar->m_Type == SConfigVariable::VAR_INT)
		{
			const SIntConfigVariable *pInt = static_cast<const SIntConfigVariable *>(pVar);
			// treat 0 1 ints as checkboxes
			if(pInt->m_Min == 0 && pInt->m_Max == 1)
			{
				const int Effective = s_StagedInts.contains(pVar) ? s_StagedInts[pVar].m_Value : *pInt->m_pVariable;
				if(DoButton_CheckBox(pVar, "", Effective, &Controls))
				{
					const int NewVal = Effective ? 0 : 1;
					if(NewVal == *pInt->m_pVariable)
						s_StagedInts.erase(pVar);
					else
						s_StagedInts[pVar] = {NewVal};
				}
			}
			else
			{
				SIntState &State = s_IntInputs[pVar];
				const int Effective = s_StagedInts.contains(pVar) ? s_StagedInts[pVar].m_Value : *pInt->m_pVariable;
				if(!State.m_Inited)
				{
					State.m_Input.SetInteger(Effective);
					State.m_LastValue = Effective;
					State.m_Inited = true;
				}
				else if(!State.m_Input.IsActive() && State.m_LastValue != Effective)
				{
					State.m_Input.SetInteger(Effective);
					State.m_LastValue = Effective;
				}

				CUIRect InputBox, Dummy;
				Controls.VSplitLeft(60.0f, &InputBox, &Dummy);

				if(Ui()->DoEditBox(&State.m_Input, &InputBox, EditBoxFontSize))
				{
					int NewVal = State.m_Input.GetInteger();
					bool InRange = true;
					if(pInt->m_Min != pInt->m_Max)
					{
						if(NewVal < pInt->m_Min)
							InRange = false;
						if(pInt->m_Max != 0 && NewVal > pInt->m_Max)
							InRange = false;
					}
					if(InRange && NewVal != State.m_LastValue)
					{
						if(NewVal == *pInt->m_pVariable)
							s_StagedInts.erase(pVar);
						else
							s_StagedInts[pVar] = {NewVal};
						State.m_LastValue = NewVal;
					}
				}
			}
		}
		else if(pVar->m_Type == SConfigVariable::VAR_FLOAT)
		{
			const SFloatConfigVariable *pFloat = static_cast<const SFloatConfigVariable *>(pVar);
			SFloatState &State = s_FloatInputs[pVar];
			const float Effective = s_StagedFloats.contains(pVar) ? s_StagedFloats[pVar].m_Value : *pFloat->m_pVariable;
			if(!State.m_Inited)
			{
				FormatFloat(Effective, aFloatBuf, sizeof(aFloatBuf));
				State.m_Input.Set(aFloatBuf);
				State.m_LastValue = Effective;
				State.m_Inited = true;
			}
			else if(!State.m_Input.IsActive() && State.m_LastValue != Effective)
			{
				FormatFloat(Effective, aFloatBuf, sizeof(aFloatBuf));
				State.m_Input.Set(aFloatBuf);
				State.m_LastValue = Effective;
			}

			CUIRect InputBox, Dummy;
			Controls.VSplitLeft(90.0f, &InputBox, &Dummy);

			if(Ui()->DoEditBox(&State.m_Input, &InputBox, EditBoxFontSize))
			{
				const char *pStr = State.m_Input.GetString();
				float NewVal = 0.0f;
				const bool Valid = pStr[0] != '\0' && str_tofloat(pStr, &NewVal) && std::isfinite(NewVal);
				bool InRange = true;
				if(pFloat->m_Min != pFloat->m_Max)
				{
					if(NewVal < pFloat->m_Min || (pFloat->m_Max != 0.0f && NewVal > pFloat->m_Max))
						InRange = false;
				}
				if(Valid && InRange && NewVal != State.m_LastValue)
				{
					if(NewVal == *pFloat->m_pVariable)
						s_StagedFloats.erase(pVar);
					else
						s_StagedFloats[pVar] = {NewVal};
					State.m_LastValue = NewVal;
				}
			}
		}
		else if(pVar->m_Type == SConfigVariable::VAR_STRING)
		{
			const SStringConfigVariable *pStr = static_cast<const SStringConfigVariable *>(pVar);
			SStrState &State = s_StrInputs[pVar];
			const char *Effective = s_StagedStrs.contains(pVar) ? s_StagedStrs[pVar].m_Value.c_str() : pStr->m_pStr;
			if(!State.m_Inited)
			{
				State.m_Input.Set(Effective);
				State.m_Inited = true;
			}
			else if(!State.m_Input.IsActive())
			{
				if(str_comp(State.m_Input.GetString(), Effective) != 0)
					State.m_Input.Set(Effective);
			}

			if(Ui()->DoEditBox(&State.m_Input, &Controls, EditBoxFontSize))
			{
				const char *NewVal = State.m_Input.GetString();
				if(str_comp(NewVal, pStr->m_pStr) == 0)
					s_StagedStrs.erase(pVar);
				else
					s_StagedStrs[pVar] = {std::string(NewVal)};
			}
		}
		else if(pVar->m_Type == SConfigVariable::VAR_COLOR)
		{
			const SColorConfigVariable *pCol = static_cast<const SColorConfigVariable *>(pVar);
			CUIRect ColorRect;
			ColorRect.x = Controls.x;
			ColorRect.h = ColorPickerLineSize;
			ColorRect.y = TopLine.y + (TopLine.h - ColorPickerLineSize) / 2.0f;
			ColorRect.w = ColorPickerLineSize + 8.0f + 60.0f;
			const ColorRGBA DefaultColor = color_cast<ColorRGBA>(ColorHSLA(pCol->m_Default, true).UnclampLighting(pCol->m_DarkestLighting));
			static std::unordered_map<const SConfigVariable *, CButtonContainer> s_ColorResetIds;
			CButtonContainer &ResetId = s_ColorResetIds[pVar];

			SColState &ColState = s_ColInputs[pVar];
			unsigned Effective = s_StagedCols.contains(pVar) ? s_StagedCols[pVar].m_Value : *pCol->m_pVariable;
			if(!ColState.m_Inited)
			{
				ColState.m_Working = Effective;
				ColState.m_LastValue = Effective;
				ColState.m_Inited = true;
			}
			else
			{
				const bool EditingThis = Ui()->IsPopupOpen(&m_ColorPickerPopupContext) && m_ColorPickerPopupContext.m_pHslaColor == &ColState.m_Working;
				if(!EditingThis && ColState.m_Working != Effective)
				{
					ColState.m_Working = Effective;
					ColState.m_LastValue = Effective;
				}
			}

			DoLine_ColorPicker(&ResetId, ColorPickerLineSize, ColorPickerLabelSize, 0.0f, &ColorRect, "", &ColState.m_Working, DefaultColor, false, nullptr, pCol->m_Alpha);
			if(ColState.m_Working != Effective)
			{
				if(ColState.m_Working == *pCol->m_pVariable)
					s_StagedCols.erase(pVar);
				else
					s_StagedCols[pVar] = {ColState.m_Working};
				ColState.m_LastValue = ColState.m_Working;
			}
		}
	}

	CUIRect EndPad{Content.x, Content.y, Content.w, 5.0f};
	s_ScrollRegion.AddRect(EndPad);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsMe(CUIRect MainView)
{
	static CButtonContainer s_aTabs[3];
	static CButtonContainer s_StackTeeHintReaderButton, s_StackTeeHintClearButton;
	const bool LiquidGlass = TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	if(!LiquidGlass)
	{
		const char *apNames[] = {TCLocalize("Settings"), TCLocalize("Visuals"), TCLocalize("Get assets")};
		CUIRect TabBar, TabButton;
		MainView.HSplitTop(LineSize, &TabBar, &MainView);
		const float TabWidth = TabBar.w / std::size(apNames);
		for(size_t Page = 0; Page < std::size(apNames); ++Page)
		{
			TabBar.VSplitLeft(TabWidth, &TabButton, &TabBar);
			const int Corners = Page == 0 ? IGraphics::CORNER_L : Page == std::size(apNames) - 1 ? IGraphics::CORNER_R :
													       IGraphics::CORNER_NONE;
			if(DoButton_MenuTab(&s_aTabs[Page], apNames[Page], m_SettingsMeSubTab == (int)Page, &TabButton, Corners))
				m_SettingsMeSubTab = Page;
		}
		MainView.HSplitTop(Margin, nullptr, &MainView);
	}
	if(m_SettingsMeSubTab == 1)
	{
		RenderSettingsTClientModern(MainView);
		return;
	}
	if(m_SettingsMeSubTab == 2)
	{
		RenderSettingsTClientGetAssets(MainView);
		return;
	}
	CUIRect LeftView, RightView, Button, Label;
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ForceShowScrollbar = true;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	MainView.Margin(Margin, &MainView);
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);

	// ***** 新界面总开关（ME 首页顶部直达，经典与新界面双向可切）***** //
	{
		static CButtonContainer s_MeMasterGlassToggle;
		if(LiquidGlass)
		{
			LeftView.HSplitTop(TClientLiquidGlass::Px(6.0f), nullptr, &LeftView);
			LeftView.HSplitTop(TClientLiquidGlass::Px(20.0f), &Label, &LeftView);
			s_ScrollRegion.AddRect(Label);
			DoSettingsGroupTitle(Label, TCLocalize("Interface style"), 11.5f);
			LeftView.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &LeftView);

			const float RowH = TClientLiquidGlass::Px(36.0f);
			const float PadY = TClientLiquidGlass::Px(4.0f);
			CUIRect CardRect;
			LeftView.HSplitTop(RowH + 2.0f * PadY, &CardRect, &LeftView);
			if(s_ScrollRegion.AddRect(CardRect))
			{
				TClientLiquidGlass::DrawIosGroupCard(Graphics(), CardRect);
				CUIRect RowR = CardRect;
				RowR.HMargin(PadY, &RowR);
				const ColorRGBA BadgeCol(1.00f, 0.42f, 0.34f, 1.0f);
				m_InIosGroupCard = true;
				DrawIosSettingsRowFrame(&s_MeMasterGlassToggle, RowR, &BadgeCol, FontIcon::LAYER_GROUP, false);
				CUIRect Inner = RowR;
				Inner.VSplitLeft(TClientLiquidGlass::Px(38.0f), nullptr, &Inner);
				Inner.VSplitRight(TClientLiquidGlass::Px(12.0f), &Inner, nullptr);
				if(DoButton_CheckBox_Common(&s_MeMasterGlassToggle, TCLocalize("Liquid Glass UI"), g_Config.m_TcUiLiquidGlass != 0 ? "X" : "", &Inner, BUTTONFLAG_LEFT))
					g_Config.m_TcUiLiquidGlass = g_Config.m_TcUiLiquidGlass != 0 ? 0 : 1;
				m_InIosGroupCard = false;
			}
			LeftView.HSplitTop(TClientLiquidGlass::Px(8.0f), nullptr, &LeftView);
		}
		else
		{
			LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
			LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
			s_ScrollRegion.AddRect(Label);
			Ui()->DoLabel(&Label, TCLocalize("Interface style"), HeadlineFontSize, TEXTALIGN_ML);
			LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
			LeftView.HSplitTop(LineSize, &Button, &LeftView);
			if(s_ScrollRegion.AddRect(Button))
			{
				if(DoButton_CheckBox(&s_MeMasterGlassToggle, TCLocalize("Liquid Glass UI"), g_Config.m_TcUiLiquidGlass != 0, &Button))
					g_Config.m_TcUiLiquidGlass = g_Config.m_TcUiLiquidGlass != 0 ? 0 : 1;
			}
		}
	}

		// ***** 客户端更新（v1.4 起，GitHub Releases；2026-11-21 与主播模式换位，更新排第一）***** //
		LeftView.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(8.0f) : MarginBetweenSections, nullptr, &LeftView);
		if(LiquidGlass)
		{
			LeftView.HSplitTop(TClientLiquidGlass::Px(22.0f), &Label, &LeftView);
			DoSettingsGroupTitle(Label, TCLocalize("Updates"), 11.5f);
			LeftView.HSplitTop(TClientLiquidGlass::Px(4.0f), nullptr, &LeftView);
		}
		else
		{
			LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
			Ui()->DoLabel(&Label, TCLocalize("Updates"), HeadlineFontSize, TEXTALIGN_ML);
			LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
		}

	const auto DoWrappedNote = [&](CUIRect &Col, const char *pNoteText, float NoteFontSize) {
		const float MaxW = std::max(40.0f, Col.w);
		const STextBoundingBox Box = TextRender()->TextBoundingBox(NoteFontSize, pNoteText, -1, MaxW);
		Col.HSplitTop(std::max(LineSize, Box.m_H + 4.0f), &Label, &Col);
		SLabelProperties NoteProps;
		NoteProps.m_MaxWidth = Label.w;
		Ui()->DoLabel(&Label, pNoteText, NoteFontSize, TEXTALIGN_TL, NoteProps);
	};

	{
		CTClient &TC = GameClient()->m_TClient;
		char aLine[256];
		str_format(aLine, sizeof(aLine), TCLocalize("Current version: %s"), TCLIENT_APP_VERSION);
		LeftView.HSplitTop(LineSize, &Label, &LeftView);
		Ui()->DoLabel(&Label, aLine, FontSize, TEXTALIGN_ML);

		LeftView.HSplitTop(LineSize, &Label, &LeftView);
		Ui()->DoLabel(&Label, TC.UpdateStateText(), FontSize, TEXTALIGN_ML);

		const CTClient::EUpdateState State = TC.GetUpdateState();
		if(State == CTClient::EUpdateState::FAILED || State == CTClient::EUpdateState::CHECKING || State == CTClient::EUpdateState::DOWNLOADING || State == CTClient::EUpdateState::AVAILABLE || State == CTClient::EUpdateState::DOWNLOADED)
		{
			LeftView.HSplitTop(LineSize, &Label, &LeftView);
			Ui()->DoLabel(&Label, TC.UpdateStatusText(), EditBoxFontSize, TEXTALIGN_ML);
		}
		if(State == CTClient::EUpdateState::DOWNLOADING)
		{
			LeftView.HSplitTop(LineSize, &Button, &LeftView);
			Ui()->RenderProgressBar(Button, std::clamp(TC.UpdateDownloadPercent() / 100.0f, 0.0f, 1.0f));
		}

		// 三步完全手动：获取更新清单 / 下载 / 安装并重启。每一步都要玩家点；
		// 下载完成只显示待安装状态，普通退出不弹出安装提示也不启动 helper。
		static CButtonContainer s_CheckButton, s_DownloadButton, s_InstallButton;
		CUIRect CheckRect, DownloadRect, InstallRect;
		if(LeftView.w >= 400.0f + 2.0f * MarginSmall)
		{
			CUIRect Row;
			LeftView.HSplitTop(LineSize + MarginExtraSmall, &Row, &LeftView);
			Row.VSplitLeft(120.0f, &CheckRect, &Row);
			Row.VSplitLeft(MarginSmall, nullptr, &Row);
			Row.VSplitLeft(120.0f, &DownloadRect, &Row);
			Row.VSplitLeft(MarginSmall, nullptr, &Row);
			Row.VSplitLeft(160.0f, &InstallRect, &Row);
		}
		else
		{
			LeftView.HSplitTop(LineSize + MarginExtraSmall, &CheckRect, &LeftView);
			LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
			LeftView.HSplitTop(LineSize + MarginExtraSmall, &DownloadRect, &LeftView);
			LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
			LeftView.HSplitTop(LineSize + MarginExtraSmall, &InstallRect, &LeftView);
		}

		if(DoButton_Menu(&s_CheckButton, TCLocalize("Get update"), 0, &CheckRect) && State != CTClient::EUpdateState::CHECKING && State != CTClient::EUpdateState::DOWNLOADING)
			TC.UpdateCheck(true);
		if(DoButton_Menu(&s_DownloadButton, TCLocalize("Download"), 0, &DownloadRect) && State == CTClient::EUpdateState::AVAILABLE)
			TC.UpdateStartDownload();
		if(DoButton_Menu(&s_InstallButton, TCLocalize("Install and restart"), 0, &InstallRect) && State == CTClient::EUpdateState::DOWNLOADED)
			TC.UpdateInstallAndRestart();

		LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
		DoWrappedNote(LeftView, TCLocalize("Updates are downloaded from the public GitHub releases of this client. Your config, demos and custom fonts are not touched."), EditBoxFontSize);
	}

	// 落水榜（默认关闭）：只统计 落水/救援/钩人
	// 三列；列掩码锁定，全队冻结重置默认开启且不再展示开关。
	// 2026-11-21 位置调整：挪到客户端更新之后。
	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Drown board"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcDrownBoard, TCLocalize("Show the team drown board on Gores maps"), &g_Config.m_TcDrownBoard, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcDrownBoardIncludeTeam0, TCLocalize("Include Team 0"), &g_Config.m_TcDrownBoardIncludeTeam0, &LeftView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcDrownBoardShowTee, TCLocalize("Show player Tee"), &g_Config.m_TcDrownBoardShowTee, &LeftView, LineSize);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	Ui()->DoScrollbarOption(&g_Config.m_TcDrownBoardMaxPlayers, &g_Config.m_TcDrownBoardMaxPlayers, &Button, TCLocalize("Players shown"), 1, 16, &CUi::ms_LinearScrollbarScale, 0, "");
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
		Ui()->DoScrollbarOption(&g_Config.m_TcDrownBoardOpacity, &g_Config.m_TcDrownBoardOpacity, &Button, TCLocalize("Board opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
		LeftView.HSplitTop(LiquidGlass ? TClientLiquidGlass::Px(24.0f) : LineSize, &Button, &LeftView);
		Ui()->DoScrollbarOption(&g_Config.m_TcDrownBoardScale, &g_Config.m_TcDrownBoardScale, &Button, TCLocalize("Drown board scale"), 50, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
		DoWrappedNote(LeftView, TCLocalize("Counts drownings, saves (the tee leaves freeze) and player hooks for your DDRace team. Only shown on Gores maps."), EditBoxFontSize);

	// Keep the preference accessible offline, even without a Gores connection.
	if((Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK) || GameClient()->m_TClient.IsGoresGameMode())
	{
		LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
		LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
		Ui()->DoLabel(&Label, TCLocalize("Map progress"), HeadlineFontSize, TEXTALIGN_ML);
		LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMapProgress, TCLocalize("Show estimated finish percentage"), &g_Config.m_TcMapProgress, &LeftView, LineSize);
		if(g_Config.m_TcMapProgress)
		{
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMapProgressStyle, TCLocalize("Use the Dynamic Island instead of the HUD"), &g_Config.m_TcMapProgressStyle, &LeftView, LineSize);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcMapProgressFollowAccent, TCLocalize("Follow the interface accent color"), &g_Config.m_TcMapProgressFollowAccent, &LeftView, LineSize);
			LeftView.HSplitTop(LineSize, &Button, &LeftView);
			Ui()->DoScrollbarOption(&g_Config.m_TcMapProgressFontSize, &g_Config.m_TcMapProgressFontSize, &Button, TCLocalize("Font size"), 50, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
			DoWrappedNote(LeftView, TCLocalize("On Gores, shows your finish progress or that of the player you are watching. No target or route: --."), EditBoxFontSize);
		}
	}

	// 一键缩放（从 Ping 页挪来）
	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Quick zoom"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	static CButtonContainer s_QuickZoomReaderButton, s_QuickZoomClearButton;
	DoLine_KeyReader(LeftView, s_QuickZoomReaderButton, s_QuickZoomClearButton, TCLocalize("Quick zoom key (press to toggle, press again to restore)"), tclient_me_binds::QUICK_ZOOM);
	LeftView.HSplitTop(LineSize, &Button, &LeftView);
	DoSliderFloat(&g_Config.m_TcQuickZoom, &g_Config.m_TcQuickZoom, &Button, TCLocalize("Quick zoom target"), 0.0f, 20.0f, 0.1f, "");

	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Weapon switching"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	static CButtonContainer s_HammerGunReaderButton, s_HammerGunClearButton;
	DoLine_KeyReader(LeftView, s_HammerGunReaderButton, s_HammerGunClearButton, TCLocalize("Hammer / gun toggle"), tclient_me_binds::HAMMER_GUN);

	// 观战选择器好友分列。
	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Spectator"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcSpectatorFriendsFirst, TCLocalize("Show friends as a separate group in the spectator selector"), &g_Config.m_TcSpectatorFriendsFirst, &LeftView, LineSize);
	DoWrappedNote(LeftView, TCLocalize("Friends are listed first with their own group title, then everyone else."), EditBoxFontSize);

	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Stack Tee"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	DoLine_KeyReader(LeftView, s_StackTeeHintReaderButton, s_StackTeeHintClearButton,
		TCLocalize("Stack Tee hint toggle key"), tclient_stack_tee::BIND_COMMAND);

	// TClient 企鹅徽标：记分板识别同服 TClient 玩家（ddnet-custom-clients 皮肤颜色法）
	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Client badge"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeClientBadge, TCLocalize("Show a penguin next to TClient players on the scoreboard"), &g_Config.m_MeClientBadge, &LeftView, LineSize);
	DoWrappedNote(LeftView, TCLocalize("TClient identity is always broadcast so other TClient users can recognise you; this option only controls whether you see the penguin."), EditBoxFontSize);

	// [STEAM-HIDE] Steam 隐藏：不连 Steam，好友列表不再显示"正在玩"
	LeftView.HSplitTop(MarginBetweenSections, nullptr, &LeftView);
	LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
	Ui()->DoLabel(&Label, TCLocalize("Steam"), HeadlineFontSize, TEXTALIGN_ML);
	LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);
	if(DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeSteamHide, TCLocalize("Hide from Steam (don't connect Steam, friends can't see you playing)"), &g_Config.m_MeSteamHide, &LeftView, LineSize))
	{
		ISteam *pSteam = Kernel()->RequestInterface<ISteam>();
		if(g_Config.m_MeSteamHide)
		{
			if(pSteam)
				pSteam->HideFromSteam();
		}
		else if(pSteam && !pSteam->Reconnect())
		{
			GameClient()->Echo(TCLocalize("Steam reconnect failed; restart the client to connect again"));
		}
	}
	DoWrappedNote(LeftView, TCLocalize("Unchecking reconnects Steam immediately; if Steam is unavailable, restart the client."), EditBoxFontSize);

	RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("Message muting"), HeadlineFontSize, TEXTALIGN_ML);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeMuteTeamChat, TCLocalize("Mute team chat"), &g_Config.m_MeMuteTeamChat, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeMuteWhisper, TCLocalize("Mute whispers"), &g_Config.m_MeMuteWhisper, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeMuteSystemChat, TCLocalize("Mute system messages"), &g_Config.m_MeMuteSystemChat, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeMuteKillFeed, TCLocalize("Mute kill feed"), &g_Config.m_MeMuteKillFeed, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeMuteFinishFeed, TCLocalize("Mute finish feed"), &g_Config.m_MeMuteFinishFeed, &RightView, LineSize);

	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	DoWrappedNote(RightView, TCLocalize("Console commands: me_mute_team_chat / me_mute_whisper / me_mute_system_chat / me_mute_kill_feed / me_mute_finish_feed"), EditBoxFontSize);

	// ***** 主播模式（2026-11-21 与客户端更新换位）***** //
	RightView.HSplitTop(MarginBetweenSections, nullptr, &RightView);
	RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
	Ui()->DoLabel(&Label, TCLocalize("Streamer Mode"), HeadlineFontSize, TEXTALIGN_ML);
	RightView.HSplitTop(MarginSmall, nullptr, &RightView);

	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeStreamerMode, TCLocalize("Enable streamer mode"), &g_Config.m_MeStreamerMode, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeStreamerFilterWords, TCLocalize("Filter sensitive words (chat, names, clans)"), &g_Config.m_MeStreamerFilterWords, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeStreamerHideNames, TCLocalize("Hide non-friend names (show client ID) and clans"), &g_Config.m_MeStreamerHideNames, &RightView, LineSize);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_MeStreamerHideSkins, TCLocalize("Non-friends use default skin"), &g_Config.m_MeStreamerHideSkins, &RightView, LineSize);
	// 国旗不再是子开关：主播模式开启时始终不画（含记分板、名牌、服务器浏览器、
	// 皮肤资料卡），避免"开了主播模式国旗还露"。
	DoWrappedNote(RightView, TCLocalize("Country flags are always hidden while streamer mode is on"), FontSize);

	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	if(RightView.w >= 280.0f)
	{
		RightView.HSplitTop(LineSize + MarginExtraSmall, &Button, &RightView);
		Button.VSplitLeft(140.0f, &Label, &Button);
	}
	else
	{
		RightView.HSplitTop(LineSize, &Label, &RightView);
		RightView.HSplitTop(LineSize + MarginExtraSmall, &Button, &RightView);
	}
	Ui()->DoLabel(&Label, TCLocalize("Custom word list file"), FontSize, TEXTALIGN_ML);
	static CLineInput s_WordsFile(g_Config.m_MeStreamerWordsFile, sizeof(g_Config.m_MeStreamerWordsFile));
	s_WordsFile.SetEmptyText(TCLocalize("One word per line, # starts a comment"));
	Ui()->DoEditBox(&s_WordsFile, &Button, EditBoxFontSize);

	RightView.HSplitTop(MarginSmall, nullptr, &RightView);
	DoWrappedNote(RightView, TCLocalize("You and your friends are never hidden. Sub-options only apply while the master switch is on."), EditBoxFontSize);

	// The columns' remaining height may be negative after scrolling; only their consumed height is content.
	// （冻结卡锤/卡钩高亮已于 2026-11-21 迁到 ME → 视觉页。）
	CUIRect Content = MainView;
	Content.h = std::max(LeftView.y, RightView.y) - Content.y + Margin;
	s_ScrollRegion.AddRect(Content);
	s_ScrollRegion.End();
}
