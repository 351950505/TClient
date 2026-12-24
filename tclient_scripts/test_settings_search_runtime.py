#!/usr/bin/env python3
"""Run the production settings matcher and extracted menu cache/filter/routes, without DDNet."""
import argparse
import json
import os
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tclient_scripts"))
from test_low_risk_render import extract
from verify_tclient import read_cache, run_command


def source(relative):
    return (ROOT / relative).read_text(encoding="utf-8")


def translations():
    result = {}
    for relative in ("data/languages/simplified_chinese.txt", "data/tclient/languages/simplified_chinese.txt"):
        key, context = "", ""
        for line in source(relative).splitlines():
            if not line or line.startswith("#"):
                continue
            if line.startswith("[") and line.endswith("]"):
                context = line[1:-1]
            elif line.startswith("== "):
                result[(key, context)] = line[3:]
                key, context = "", ""
            else:
                key = line
    return result


def reveal_fragments(menu, header):
    scroll = source("src/game/client/ui_scrollregion.cpp")
    scroll_header = source("src/game/client/ui_scrollregion.h")
    ui = source("src/game/client/ui.cpp")
    ui_header = source("src/game/client/ui.h")
    controls = source("src/game/client/components/menus.cpp")
    names = ("Reset", "Begin", "End", "AddRect", "ScrollHere", "RectClipped", "ContentOverflows", "ContentAreaPos", "ContentAreaSize", "MaxScroll", "AdvanceAnimation")
    methods = "\n".join(extract(scroll, next(line for line in scroll.splitlines() if "CScrollRegion::" + name + "(" in line)) for name in names)
    if "void CScrollRegion::ScrollToRect(" in scroll:
        methods += "\n" + extract(scroll, "void CScrollRegion::ScrollToRect(")
    slider = scroll[scroll.index("void CScrollRegion::DoSlider()"):scroll.index("\n\tif(TClientLiquidGlass::IsAnyActive", scroll.index("void CScrollRegion::DoSlider()"))] + "\n}"
    label = ui[ui.index("CLabelResult CUi::DoLabel(const CUIRect *"):ui.index("\n\tconst int Flags", ui.index("CLabelResult CUi::DoLabel(const CUIRect *"))]
    label = label[label.index("{") + 1:] + "\nreturn {};"
    checkbox = controls[controls.index("int CMenus::DoButton_CheckBox_Common("):controls.index("const bool Checkable", controls.index("int CMenus::DoButton_CheckBox_Common("))]
    checkbox = checkbox[checkbox.index("{") + 1:] + "Ui()->DoLabel(pRect, pText); } return 0;"
    fields = ""
    menu_methods = ""
    if "void CMenus::StartSettingsSearchReveal(" in menu:
        fields = header[header.index("\t// Search result reveal state"):header.index("\t// End search result reveal state")]
        for name in ("SettingsSearchSubTab", "StartSettingsSearchReveal", "CancelSettingsSearchReveal", "BeginSettingsSearchReveal", "EndSettingsSearchReveal", "ObserveSettingsSearchLabel"):
            signature = next(line for line in menu.splitlines() if "CMenus::" + name + "(" in line)
            method = extract(menu, signature)
            fields += method[:method.index("{")].replace("CMenus::", "").strip() + ";\n"
            menu_methods += method.replace("CMenus", "Menu") + "\n"
    else:
        fields = "void BeginSettingsSearchReveal(const CUIRect &) {} void EndSettingsSearchReveal() {}"
    observer = "void ObserveLabel(const CUIRect &, const char *) const {}"
    if "void ObserveLabel(" in ui_header:
        observer = extract(ui_header, "void ObserveLabel(")
    glass = source("src/game/client/components/tclient/liquid_glass.h")
    curves = extract(glass, "enum class ECurve") + ";\n" + extract(glass, "inline float SampleCubicBezier(") + "\n" + extract(glass, "inline float EvaluateCurve(")
    option = extract(ui, "bool CUi::DoScrollbarOption(")
    option_prefix = option[option.index("{") + 1:option.index("\n\tconst bool Infinite")]
    option_label = option[option.index("CUIRect Label, ScrollBar;"):option.index("\n\t// Ctrl")]
    close = controls[controls.index("\tconst bool SearchSettingsIngame"):controls.index("\n\tif(!IsActive() || Client()->State()", controls.index("void CMenus::OnRender()"))]
    cached = extract(ui, "int CUi::DoButton_Menu(CUIElement")
    cached_geometry = cached[cached.index("CUIRect Text ="):cached.index("if(!UIElement.AreRectsInit()")]
    cached_observe = "\n".join(re.findall(r"(?:if\(HasLabelObserver\(\)\)\s*)?ObserveLabel\([^;]+;", cached[cached.index("// render"):]))
    cached_build = extract(ui, "void CUi::DoLabel(CUIElement")
    cached_build_observe = "\n".join(re.findall(r"ObserveLabel\([^;]+;", cached_build))
    streamed = extract(ui, "void CUi::DoLabelStreamed(")
    streamed_observe = "\n".join(re.findall(r"ObserveLabel\([^;]+;", streamed))
    me = source("src/game/client/components/tclient/menus_tclient.cpp")
    scale_call = next(line.strip() for line in me.splitlines() if 'TCLocalize("Drown board scale")' in line)
    scale_pos = me.index(scale_call)
    scale_row = me[me.rfind("LeftView.HSplitTop(", 0, scale_pos):scale_pos + len(scale_call)]
    return {
        "@REVEAL_FIELDS@": fields,
        "@CLOSE@": close,
        "@SCALE_ROW@": scale_row,
        "@CURVES@": curves,
        "@OPTION_PREFIX@": option_prefix,
        "@REVEAL_METHODS@": menu_methods,
        "@UI_SEAM@": r'''
#include <cmath>
using std::abs;
struct vec2 {float x=0,y=0;};
constexpr unsigned BUTTONFLAG_LEFT=1;
constexpr int TEXTALIGN_ML=0;
float absolute(float value) { return std::abs(value); }
struct ColorRGBA { float r,g,b,a; ColorRGBA(float R=0,float G=0,float B=0,float A=0):r(R),g(G),b(B),a(A){} ColorRGBA WithAlpha(float A) const {return {r,g,b,A};} };
struct CUIRect {
    float x=0,y=0,w=0,h=0;
    void VMargin(float v,CUIRect *out) const {*out={x+v,y,w-2*v,h};}
    void HMargin(float v,CUIRect *out) const {*out={x,y+v,w,h-2*v};}
    void VSplitRight(float size,CUIRect *left,CUIRect *right) const {const auto r=*this;if(left)*left={r.x,r.y,r.w-size,r.h};if(right)*right={r.x+r.w-size,r.y,size,r.h};}
    void VSplitMid(CUIRect *left,CUIRect *right,float spacing=0) const {const auto r=*this;const float half=(r.w-spacing)/2;if(left)*left={r.x,r.y,half,r.h};if(right)*right={r.x+half+spacing,r.y,half,r.h};}
    void HSplitMid(CUIRect *top,CUIRect *bottom) const {HSplitTop(h/2,top,bottom);}
    void Draw(ColorRGBA,int,float) const {}
    void HSplitTop(float size,CUIRect *top,CUIRect *bottom) const {const auto r=*this;if(top)*top={r.x,r.y,r.w,size};if(bottom)*bottom={r.x,r.y+size,r.w,r.h-size};}
};
struct CLabelResult {bool m_Truncated=false;};
struct FakeInput {bool ModifierIsPressed() const {return false;}} g_Input;
struct IClient {enum {STATE_ONLINE=1,STATE_DEMOPLAYBACK=2};};
constexpr int PAGE_SETTINGS=99;
struct IGraphics {enum {CORNER_ALL=15};};
struct FakeGraphics : IGraphics {};
int outlines=0; CUIRect lastOutline; float lastAlpha=0;
namespace TClientLiquidGlass {
enum class ESurface { PANEL, PANEL_DEEP, POPOVER, CARD, DOCK };
struct SPanelSurfaceSpec { ColorRGBA m_TopColor{0.055f,0.068f,0.095f,0.92f}; };
inline SPanelSurfaceSpec PanelSurfaceSpec(ESurface) {return {};}
inline uint64_t ConsumeRowFrameId(const void *) {static uint64_t s_Id=0;return ++s_Id;}
float Px(float value) {return value;}
bool IsAnyActive(int,int,bool) {return true;}
@CURVES@
ColorRGBA Accent(int) {return {0.1f,0.5f,1,1};}
void DrawRoundedBorder(IGraphics *,const CUIRect &r,ColorRGBA c,ColorRGBA,int,float,float) {++outlines;lastOutline=r;lastAlpha=c.a;}
void DrawScrollEdgeFade(IGraphics *,const CUIRect &,float,float,float=18.0f,float=0.72f,ESurface=ESurface::PANEL) {}
}
class CScrollRegion;
struct CUIElement {struct RectData {std::string m_Text;}; RectData data; bool valid=false; RectData *Rect(int) {return &data;}};
int sliderInputVisits=0;
struct CUi {
    static constexpr float ms_FontmodHeight=0.8f;
    static constexpr int ms_LinearScrollbarScale=0;
    Protocol protocol; Protocol *Client() {return &protocol;}
    const void *HotItem() const {return nullptr;}
    std::vector<CUIRect> clips;
    CScrollRegion *m_pCurrentScrollRegion=nullptr;
    void (*m_pLabelObserver)(void *, const CUIRect &, const char *)=nullptr;
    void *m_pLabelObserverContext=nullptr;
    void SetLabelObserver(void (*fn)(void *,const CUIRect &,const char *),void *ctx) {m_pLabelObserver=fn;m_pLabelObserverContext=ctx;}
    bool HasLabelObserver() const {return m_pLabelObserver!=nullptr;}
    CScrollRegion *CurrentScrollRegion() const {return m_pCurrentScrollRegion;}
    void SetCurrentScrollRegion(CScrollRegion *p) {m_pCurrentScrollRegion=p;}
    @OBSERVER@
    void ClipEnable(const CUIRect *r) {clips.push_back(*r);}
    void ClipDisable() {clips.pop_back();}
    const CUIRect *ClipArea() const {return &clips.back();}
    bool IsClipped() const {return !clips.empty();}
    bool IsRectClipped(const CUIRect &r,float margin=2) const {if(!IsClipped())return false;const auto &c=*ClipArea();return r.y+r.h+margin<c.y||r.y-margin>c.y+c.h;}
    CLabelResult DoLabel(const CUIRect *pRect,const char *pText,float Size=12,int Align=0) const { @LABEL@ }
    void BuildCachedLabel(const CUIRect *pRect,const char *pText) { @CACHE_BUILD_OBSERVE@ }
    void CachedButton(CUIElement &UIElement,const CUIRect *pRect,const char *pText) {
        struct {float m_FontFactor=0;bool m_ShowDropDownIcon=false;} Props;
        @CACHE_GEOMETRY@
        if(!UIElement.valid) {UIElement.data.m_Text=pText;BuildCachedLabel(&Text,pText);UIElement.valid=true;}
        @CACHE_OBSERVE@
    }
    void StreamedLabel(const CUIRect *pRect,const char *pText,bool recreate) {
        @STREAM_OBSERVE@
        if(recreate) {CUIRect tmp{0,0,pRect->w,pRect->h};BuildCachedLabel(&tmp,pText);}
    }
    bool DoScrollbarOption(const void *pId,int *pOption,const CUIRect *pRect,const char *pStr,int,int,const void *,unsigned,const char *pSuffix) {
        @OPTION_PREFIX@
        const bool MultiLine=false;
        char aBuf[256];str_format(aBuf,sizeof(aBuf),"%s: %i%s",pStr,*pOption,pSuffix);
        @OPTION_LABEL@
        ++sliderInputVisits;return false;
    }
    int DoButtonLogic(const void *,int,const CUIRect *,unsigned) {return 0;}
    bool CheckActiveItem(const void *) const {return false;}
    const void *ActiveItem() const {return nullptr;}
    float MouseX() const {return 0;} float MouseY() const {return 0;}
    bool MouseHovered(const CUIRect *) const {return false;}
} g_Ui;
Protocol g_Client;
FakeGraphics g_Graphics;
struct CUIElementBase {CUi *Ui() const {return &g_Ui;} Protocol *Client() const {return &g_Client;} FakeInput *Input() const {return &g_Input;} IGraphics *Graphics() const {return &g_Graphics;}};
@SCROLL_PARAMS@
@SCROLL_CLASS@;
CScrollRegion::CScrollRegion() {Reset();}
CUIRect CScrollRegion::SplitContentArea() {m_RailRect=m_ContentAreaRect;return m_ContentAreaRect;}
void CScrollRegion::DrawBackground(const CUIRect &) {}
void CScrollRegion::DoScrollInput() {}
void CScrollRegion::UpdateHotScrollRegion() {}
@SCROLL_METHODS@
@SLIDER@
'''.replace("@SCROLL_PARAMS@", extract(scroll_header, "struct CScrollRegionParams") + ";").replace("@SCROLL_CLASS@", extract(scroll_header, "class CScrollRegion :").replace("private:", "public:")).replace("@SCROLL_METHODS@", methods).replace("@SLIDER@", slider).replace("@OBSERVER@", observer).replace("@LABEL@", label).replace("@CURVES@", curves).replace("@OPTION_PREFIX@", option_prefix).replace("@OPTION_LABEL@", option_label).replace("@CACHE_BUILD_OBSERVE@", cached_build_observe).replace("@CACHE_GEOMETRY@", cached_geometry).replace("@CACHE_OBSERVE@", cached_observe).replace("@STREAM_OBSERVE@", streamed_observe),
        "@CHECKBOX@": checkbox,
        "@REVEAL_TESTS@": r'''
    // A real layout rectangle below the clip, not merely a matching string/page.
    str_copy(g_Config.m_ClLanguagefile, "languages/simplified_chinese.txt");
    menu.Update("Enable Dynamic Island music HUD"); menu.Click(SETTINGS_TCLIENT);
    CScrollRegion region;
    CUIRect viewport{0,0,240,120}, target;
    auto frame=[&](bool show=true) {
        menu.BeginSettingsSearchReveal(viewport);
        CUIRect layout=viewport; region.Begin(&layout);
        CUIRect preceding; layout.HSplitTop(viewport.h*3,&preceding,&layout); region.AddRect(preceding);
        layout.HSplitTop(28,&target,&layout); region.AddRect(target);
        if(show) menu.Checkbox(&target,Localize("Enable Dynamic Island music HUD"));
        region.End(); menu.EndSettingsSearchReveal();
        g_Client.now += 0.016f; menu.protocol.now=g_Client.now;
    };
    frame();
    Check(target.y>viewport.y+viewport.h,"reveal fixture starts below viewport");
    Check(outlines==0,"no outline at stale off-screen position");
    frame();
    Check(target.y>=viewport.y && target.y+target.h<=viewport.y+viewport.h,"clicked result scrolls actual target into view next frame");
    Check(outlines>0 && lastOutline.y>=viewport.y-2 && lastOutline.y<viewport.y+viewport.h,"highlight follows revealed target, not old Y");
    Check(lastOutline.x>=viewport.x && lastOutline.y>=viewport.y && lastOutline.x+lastOutline.w<=viewport.x+viewport.w && lastOutline.y+lastOutline.h<=viewport.y+viewport.h,"entire last-row outline stays inside clip");
    const float revealedOffset=region.m_ScrollPos;
    region.m_AnimTargetScrollPos=0; region.m_ScrollPos=0; region.m_ContentScrollOffset=0;
    frame(); frame();
    Check(revealedOffset>0 && region.m_ScrollPos==0,"manual scroll after reveal is not pulled back");
    CUIRect visibleButton{10,20,180,28}; CUIElement warmCache;
    g_Ui.CachedButton(warmCache,&visibleButton,Localize("Windowed"));
    menu.Update("Windowed"); menu.Click(SETTINGS_GRAPHICS);
    int beforeOutline=outlines;
    menu.BeginSettingsSearchReveal(viewport);g_Ui.CachedButton(warmCache,&visibleButton,Localize("Windowed"));menu.EndSettingsSearchReveal();
    Check(outlines==beforeOutline+1,"prewarmed cached dropdown observes actual text rectangle");
    beforeOutline=outlines;menu.protocol.now+=0.1f;
    menu.BeginSettingsSearchReveal(viewport);g_Ui.CachedButton(warmCache,&visibleButton,Localize("Windowed"));menu.EndSettingsSearchReveal();
    Check(outlines==beforeOutline+1,"cache hit keeps the short highlight visible");
    menu.Click(SETTINGS_GRAPHICS);beforeOutline=outlines;
    CUIRect streamedOffscreen{10,400,180,28};
    menu.BeginSettingsSearchReveal(viewport);g_Ui.StreamedLabel(&streamedOffscreen,Localize("Windowed"),true);menu.EndSettingsSearchReveal();
    Check(outlines==beforeOutline && menu.m_SettingsSearchReveal.m_HighlightStarted<0,"cache measurement origin is never a search target");
    // Actual ME slider layout/call, including the offscreen input guard.
    menu.Update("Drown board scale");menu.Click(SETTINGS_ME);
    Check(g_Config.m_UiSettingsPage==SETTINGS_ME && menu.m_SettingsMeSubTab==0,"new scale setting routes to ME, not TClient");
    CScrollRegion scaleRegion;
    auto scaleFrame=[&](bool atTop=false) {
        menu.BeginSettingsSearchReveal(viewport);CUIRect layout=viewport;scaleRegion.Begin(&layout);
        if(!atTop)layout.HSplitTop(viewport.h*3,nullptr,&layout);
        target=menu.DrawMeScale(layout);scaleRegion.AddRect(target);
        if(atTop) {CUIRect footer{layout.x,layout.y+500,layout.w,0};scaleRegion.AddRect(footer);}
        scaleRegion.End();menu.EndSettingsSearchReveal();
    };
    int inputBefore=sliderInputVisits;scaleFrame();
    Check(sliderInputVisits==inputBefore && g_Config.m_TcDrownBoardScale==70,"offscreen slider observation does not execute input or change configuration");
    scaleFrame();
    Check(target.y>=viewport.y && target.y+target.h<=viewport.y+viewport.h && menu.m_SettingsSearchReveal.m_HighlightStarted>=0,"actual ME scale slider is revealed and highlighted");
    Check(lastOutline.y>=viewport.y && lastOutline.y+lastOutline.h<=viewport.y+viewport.h,"ME last-row complete outline respects content boundary");
    menu.Click(SETTINGS_ME);scaleRegion.m_ScrollPos=200;scaleRegion.m_AnimTargetScrollPos=200;scaleRegion.m_ContentScrollOffset=-200;scaleRegion.m_ContentSize=500;
    scaleFrame(true);scaleFrame(true);
    Check(target.y>=viewport.y && lastOutline.y>=viewport.y && lastOutline.y+lastOutline.h<=viewport.y+viewport.h,"first row above viewport reveals with complete outline");
    menu.Click(SETTINGS_ME);beforeOutline=outlines;
    menu.BeginSettingsSearchReveal(viewport);target=menu.DrawMeScale(visibleButton);CUIRect firstOutline=lastOutline;
    g_Ui.ObserveLabel(target,Localize("Drown board scale"));menu.EndSettingsSearchReveal();
    Check(outlines==beforeOutline+1 && lastOutline.y==firstOutline.y && lastOutline.w==firstOutline.w,"duplicate label callbacks draw one stable outline per frame");
    const float started=menu.m_SettingsSearchReveal.m_HighlightStarted;
    menu.protocol.now=started+0.98f;menu.BeginSettingsSearchReveal(viewport);menu.DrawMeScale(visibleButton);menu.EndSettingsSearchReveal();
    Check(lastAlpha>0 && lastAlpha<1,"highlight fades using production spring-smooth curve");
    menu.protocol.now=started+1.07f;menu.BeginSettingsSearchReveal(viewport);menu.EndSettingsSearchReveal();
    Check(!menu.m_SettingsSearchReveal.m_pEntry && !g_Ui.HasLabelObserver(),"highlight expiry releases observer");
    menu.Click(SETTINGS_ME);menu.protocol.now+=1.01f;menu.BeginSettingsSearchReveal(viewport);menu.EndSettingsSearchReveal();
    Check(!menu.m_SettingsSearchReveal.m_pEntry && g_Config.m_TcDrownBoardScale==70,"hidden target times out without enabling a setting");
    menu.Click(SETTINGS_ME);menu.Update("new query");
    Check(!menu.m_SettingsSearchReveal.m_pEntry,"query edit cancels pending reveal");
    menu.Update("Drown board scale");menu.Click(SETTINGS_ME);str_copy(g_Config.m_ClLanguagefile,"");menu.Update("Drown board scale");
    Check(!menu.m_SettingsSearchReveal.m_pEntry,"language change cancels pending reveal");
    menu.Click(SETTINGS_ME);menu.m_SettingsMeSubTab=1;menu.BeginSettingsSearchReveal(viewport);menu.EndSettingsSearchReveal();
    Check(!menu.m_SettingsSearchReveal.m_pEntry,"switching subtab cancels instead of matching another same-page label");
    menu.Click(SETTINGS_ME);g_Config.m_UiSettingsPage=SETTINGS_TCLIENT;menu.BeginSettingsSearchReveal(viewport);menu.EndSettingsSearchReveal();
    Check(!menu.m_SettingsSearchReveal.m_pEntry,"different page cannot capture the old target");
    menu.Click(SETTINGS_ME);menu.active=false;menu.CloseFrame();menu.active=true;
    Check(!menu.m_SettingsSearchReveal.m_pEntry,"actual menu close guard cancels reveal");
    beforeOutline=outlines;g_Ui.DoLabel(&visibleButton,Localize("Drown board scale"));
    Check(outlines==beforeOutline && !g_Ui.HasLabelObserver(),"sidebar and non-content labels have no observer");
    CScrollRegion parent,child;CUIRect parentView=viewport,childView{10,10,100,60};
    parent.Begin(&parentView);child.Begin(&childView);child.End();
    Check(g_Ui.CurrentScrollRegion()==&parent,"nested scroll restores parent region");
    CUIRect sentinel{0,500,100,20};parent.AddRect(sentinel);
    const float contentSize=parent.m_ContentSize;const auto lastAdded=parent.m_LastAddedRect;
    parent.ScrollToRect(visibleButton);
    Check(parent.m_ContentSize==contentSize && parent.m_LastAddedRect.y==lastAdded.y && parent.m_LastAddedRect.h==lastAdded.h,"reveal request preserves layout measurement and last-added rectangle");
    parent.End();Check(g_Ui.CurrentScrollRegion()==nullptr,"outer scroll restores null region");
''',
    }


def fixture():
    menu = source("src/game/client/components/menus_settings.cpp")
    header = source("src/game/client/components/menus.h")
    enums = header[header.index("SETTINGS_LANGUAGE = 0,"):header.index("SETTINGS_LENGTH,") + len("SETTINGS_LENGTH,")]
    tabs = re.search(r"const char \*apTabs\[[^]]*\]\s*=\s*\{.*?\};", menu, re.S).group(0)
    update_begin = re.search(r"m_SettingsTabScrollRegion.Begin\([^;]*\);", menu).end()
    update = menu[update_begin:menu.index("static constexpr int s_aSettingsOrder")]
    visible = re.search(r"if\(HasSearchQuery && m_aSettingsSearchMatchCounts\[SettingsIndex\] <= 0\)\s*continue;", menu).group(0)
    click = extract(menu, "if(Ui()->DoButtonLogic(&s_aTabButtons[SettingsIndex]")
    click = click[click.index("{") + 1:click.rindex("}")]
    localized = translations()
    table = "\n".join("{" + ",".join(json.dumps(value, ensure_ascii=True) for value in (*key, value)) + "}," for key, value in localized.items())
    # Commit text to the same input-buffer seam used by RenderSettings. Keyboard/IME and GPU are not mocked as passing.
    result = r'''
#include <base/str.h>
#include <game/client/components/tclient/settings_search.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <base/dbg.h>
[[noreturn]] void dbg_assert_imp(const char *, int, const char *, ...) { std::abort(); }
struct Translation { const char *key, *context, *value; };
static const Translation TRANSLATIONS[] = { @TRANSLATIONS@ };
struct { char m_ClLanguagefile[256] = {}; int m_UiSettingsPage = 0, m_TcUiLiquidGlass = 1, m_ClEditor = 0, m_TcDrownBoardScale = 70; } g_Config;
const char *Localize(const char *key, const char *context = "") {
    if(g_Config.m_ClLanguagefile[0])
        for(const auto &entry : TRANSLATIONS)
            if(str_comp(entry.key, key) == 0 && str_comp(entry.context, context) == 0) return entry.value;
    return key;
}
const char *TCLocalize(const char *key, const char *context = "") { return Localize(key, context); }
enum { @ENUMS@ };
struct InputBuffer { std::string text; const char *GetString() const { return text.c_str(); } };
struct Protocol { bool sixup = false; float now=10; bool IsSixup() const { return sixup; } float LocalTime() const {return now;} float RenderFrameTime() const {return 0.016f;} int State() const {return 0;} };
@UI_SEAM@
struct Menu {
    @REVEAL_FIELDS@
    bool active=true,m_ShowStart=false; int m_MenuPage=PAGE_SETTINGS,m_GamePage=PAGE_SETTINGS;
    bool IsActive() const {return active;}
    void CloseFrame() { @CLOSE@ }
    CUIRect DrawMeScale(CUIRect LeftView) {CUIRect Button;const bool LiquidGlass=true;const float LineSize=28; @SCALE_ROW@ return Button;}
    CUi *Ui() const {return &g_Ui;}
    FakeGraphics graphics; IGraphics *Graphics() {return &graphics;}
    int Checkbox(const CUIRect *pRect,const char *pText) {const void *pId=this; const char *pBoxText="X"; const unsigned Flags=0; @CHECKBOX@ }
    InputBuffer m_SettingsSearchInput;
    Protocol protocol;
    char m_aSettingsSearchCachedQuery[128] = {}, m_aSettingsSearchCachedLanguage[256] = {};
    int m_aSettingsSearchMatchCounts[SETTINGS_LENGTH] = {}, m_aSettingsSearchBestSubTabs[SETTINGS_LENGTH];
    int m_SettingsAppearanceSubTab = -1, m_SettingsAssetsSubTab = -1, m_SettingsTClientSubTab = -1, m_SettingsMeSubTab = -1;
    bool m_Dummy = false, m_CustomSkinMenu = false, s_IngameQuickSettingsActive = false;
    Protocol *Client() { return &protocol; }
    const Protocol *Client() const { return &protocol; }
    Menu() { std::fill(std::begin(m_aSettingsSearchBestSubTabs), std::end(m_aSettingsSearchBestSubTabs), -1); }
    std::vector<int> Update(const std::string &query) {
        m_SettingsSearchInput.text = query;
        @TABS@
        @UPDATE@
        std::vector<int> pages;
        for(int SettingsIndex = 0; SettingsIndex < SETTINGS_LENGTH; ++SettingsIndex) {
            @VISIBLE@
            pages.push_back(SettingsIndex);
        }
        return pages;
    }
    void Click(int SettingsIndex) {
        const char *pSearchQuery = m_aSettingsSearchCachedQuery;
        const bool HasSearchQuery = pSearchQuery[0] != '\0';
        const bool Sixup = Client()->IsSixup();
        @CLICK@
    }
};
@REVEAL_METHODS@
int cases = 0, failures = 0;
void Check(bool ok, const std::string &message) {
    ++cases;
    if(!ok) { ++failures; std::printf("FAIL: %s\n", message.c_str()); }
}
void Find(Menu &menu, const std::string &query, int page, int subtab, const char *label) {
    const auto pages = menu.Update(query);
    const bool found = std::find(pages.begin(), pages.end(), page) != pages.end();
    Check(found && menu.m_aSettingsSearchMatchCounts[page] > 0, std::string(label) + " -> expected page " + std::to_string(page));
    if(found) {
        menu.Click(page);
        Check(g_Config.m_UiSettingsPage == page, std::string(label) + " -> page click");
        int routed = -1;
        if(page == SETTINGS_APPEARANCE) routed = menu.m_SettingsAppearanceSubTab;
        else if(page == SETTINGS_TCLIENT) routed = menu.m_SettingsTClientSubTab;
        else if(page == SETTINGS_ME) routed = menu.m_SettingsMeSubTab;
        if(subtab >= 0) Check(routed == subtab, std::string(label) + " -> subtab " + std::to_string(subtab));
    }
}
int main() {
    Menu menu;
    str_copy(g_Config.m_ClLanguagefile, "languages/simplified_chinese.txt");
    Find(menu, Localize("Name"), SETTINGS_PLAYER, -1, "displayed Chinese Name");
    Find(menu, Localize("Clan"), SETTINGS_PLAYER, -1, "displayed Chinese Clan");
    Find(menu, Localize("Jump"), SETTINGS_CONTROLS, -1, "displayed Chinese Jump");
    Find(menu, Localize("Hook"), SETTINGS_CONTROLS, -1, "displayed Chinese Hook");
    Find(menu, Localize("V-Sync"), SETTINGS_GRAPHICS, -1, "displayed Chinese V-Sync");
    Find(menu, Localize("Default zoom"), SETTINGS_DDNET, -1, "displayed Chinese Default zoom");
    Check(menu.Update(Localize("Censor profanity")).empty(), "commented-out setting is not searchable");
    Find(menu, Localize("Show ingame HUD"), SETTINGS_APPEARANCE, 0, "Chinese HUD positive control");
    Find(menu, "\u7075\u52a8\u5c9b", SETTINGS_TCLIENT, 0, "Chinese Dynamic Island positive control");
    Find(menu, Localize("Chat font size"), SETTINGS_APPEARANCE, 1, "Chinese chat font route");
    Find(menu, "Chat font size", SETTINGS_APPEARANCE, 1, "English source key in Chinese UI");
    Find(menu, "  \u7075\u52a8\u5c9b  ", SETTINGS_TCLIENT, 0, "pasted Chinese query with padding");
    Find(menu, "\u3000\u7075\u52a8\u5c9b\u3000", SETTINGS_TCLIENT, 0, "Chinese full-width whitespace");
    Find(menu, Localize("Liquid Glass UI"), SETTINGS_ME, 0, "ME translated setting route");
    std::printf("INFO: configuration identifier pages=%zu (aliases are not indexed)\n", menu.Update("tc_ui_liquid_glass").size());
    Check(menu.Update("no-such-setting-8bd3").empty(), "unknown query has no pages");
    Check(menu.Update("").size() == SETTINGS_LENGTH, "clearing query restores all pages");
    Check(menu.Update(" \t\u3000 ").size() == SETTINGS_LENGTH, "whitespace-only query restores all pages");
    str_copy(g_Config.m_ClLanguagefile, "");
    Find(menu, "sHoW InGaMe HuD", SETTINGS_APPEARANCE, 0, "English case folding after language change");
    for(bool sixup : {false, true}) {
        menu.protocol.sixup = sixup;
        Find(menu, "Custom colors", SETTINGS_TEE, -1, "protocol refresh");
        menu.Click(SETTINGS_TEE);
        Check(menu.m_aSettingsSearchBestSubTabs[SETTINGS_TEE] == (sixup ? 3 : -1), "protocol-specific skin route");
        if(sixup) Check(menu.m_CustomSkinMenu, "sixup custom skin navigation");
    }
    @REVEAL_TESTS@
    std::printf("cases=%d failures=%d\n", cases, failures);
    return failures ? 1 : 0;
}
'''.replace("@TRANSLATIONS@", table).replace("@ENUMS@", enums).replace("@TABS@", tabs).replace("@UPDATE@", update).replace("@VISIBLE@", visible).replace("@CLICK@", click)
    for marker, fragment in reveal_fragments(menu, header).items():
        result = result.replace(marker, fragment)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    cache = read_cache(args.build_dir)
    if Path(cache.get("CMAKE_HOME_DIRECTORY", "")).resolve() != ROOT.resolve():
        raise RuntimeError("build directory does not belong to this source tree")
    metadata = list((args.build_dir / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"))
    if len(metadata) != 1:
        raise RuntimeError("expected one configured compiler in the existing build")
    compiler = Path(re.search(r'set\(CMAKE_CXX_COMPILER "([^"]+)"\)', metadata[0].read_text(encoding="utf-8")).group(1))
    msvc = compiler.parents[3]
    kits = Path("C:/Program Files (x86)/Windows Kits/10")
    sdk = max((kits / "Include").glob("10.*"), key=lambda path: tuple(map(int, path.name.split(".")))).name
    env = os.environ.copy()
    env.pop("CL", None)
    env.pop("_CL_", None)
    env["INCLUDE"] = os.pathsep.join(map(str, [msvc / "include", kits / "Include" / sdk / "ucrt", kits / "Include" / sdk / "shared", kits / "Include" / sdk / "um"]))
    env["LIB"] = os.pathsep.join(map(str, [msvc / "lib/x64", kits / "Lib" / sdk / "ucrt/x64", kits / "Lib" / sdk / "um/x64"]))
    env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
    work = args.output_dir or Path(tempfile.mkdtemp(prefix="tclient-settings-search-"))
    if args.output_dir:
        work.mkdir(parents=True, exist_ok=False)
    cpp, exe = work / "settings_search_fixture.cpp", work / "settings_search_fixture.exe"
    cpp.write_text(fixture(), encoding="utf-8")
    command = [str(compiler), "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/MP1", "/Gy", "/Gw", "/Od", "/I" + str(ROOT / "src"), str(cpp), str(ROOT / "src/base/str.cpp"), str(ROOT / "src/base/mem.cpp"), str(ROOT / "src/base/unicode/tolower.cpp"), str(ROOT / "src/base/unicode/tolower_data.cpp"), "/Fe:" + str(exe), "/link", "/OPT:REF"]
    built = run_command(command, work, work / "compile.log", timeout=60, env=env, allow_msvc_vctip=True)
    print("evidence=" + str(work), flush=True)
    if built["status"] != "PASS":
        print((work / "compile.log").read_text(encoding="utf-8", errors="replace"))
        return 2
    result = run_command([str(exe)], work, work / "runtime.log", timeout=30, env=env)
    print((work / "runtime.log").read_text(encoding="utf-8", errors="replace"), end="")
    print("LIMIT: committed input text, actual index/matcher/cache/filter/click routes; no keyboard/IME, GPU or live client.")
    return 0 if result["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
