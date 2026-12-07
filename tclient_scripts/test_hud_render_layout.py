#!/usr/bin/env python3
"""Small extracted-production HUD regression; never starts DDNet or changes settings.

Run: python -X utf8 -I -B tclient_scripts/test_hud_render_layout.py -v
Reuses test_player_status_ui's hidden, BelowNormal, /MP1 compiler/runner.
Seams: restored non-team score branch, SScoreInfo reset, OnRender reserve,
and the plain-text drown-board drawing block with its real style constants.
Text metrics, time formatting, gradients, icons and nominal tee bounds are
substitutes; this does NOT cover GPU legibility/skin bounds, team HUD, networking
or drown statistics/sorting. Names use the real MAX_NAME_LENGTH (16-byte buffer).
The restored score HUD does not impose the removed 64-unit truncation budget.
"""
import importlib.util
from pathlib import Path
import re
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location(
    "hud_fixture_tools", Path(__file__).with_name("test_player_status_ui.py"))
_tools = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_tools)
extract_block = _tools.extract_block


def fixture_source():
    hud = (ROOT / "src/game/client/components/hud.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/game/client/components/hud.h").read_text(encoding="utf-8")
    protocol = (ROOT / "src/engine/shared/protocol.h").read_text(encoding="utf-8")
    config = (ROOT / "src/engine/shared/config_variables_tclient.h").read_text(encoding="utf-8")
    config = "\n".join(line for line in config.splitlines() if line.startswith("MACRO_CONFIG_INT(TcDrownBoard"))
    settings = (ROOT / "src/game/client/components/tclient/menus_tclient.cpp").read_text(encoding="utf-8")
    settings_start = settings.index('// 落水榜（QmClient')
    settings = settings[settings_start:settings.index('// Keep the preference accessible', settings_start)]
    score = extract_block(hud, "void CHud::RenderScoreHud()")
    team = extract_block(score, "if(GameClient()->IsTeamPlay() && GameClient()->m_Snap.m_pGameDataObj)")
    # Remove only the team alternative; retain the production entry/initialization,
    # gradient lambda and complete non-team body. No copied layout implementation.
    team_start = score.index(team)
    else_start = team_start + len(team)
    if not score[else_start:].lstrip().startswith("else"):
        raise AssertionError("score non-team seam changed")
    else_end = score.index("else", else_start) + len("else")
    score = score[:team_start] + score[else_end:]
    anchor = re.search(r"float RightHudTop = [^;]+;", hud).group(0)
    drown = extract_block(hud, "void CHud::RenderDrownBoard(")
    # Keep production opacity, columns, formatting, geometry, icon glyphs and
    # drawing/restoration. Inject already-selected rows; do not mock statistics.
    alpha = drown[drown.index("const float BoardAlpha ="):drown.index("const int LocalId =")]
    columns = drown[drown.index("struct SColumn"):drown.index("struct SEntry")]
    entries = extract_block(drown, "struct SEntry") + ";"
    drawing = drown[drown.index("const int MaxRows ="):drown.rfind("}")]
    limits = "\n".join("constexpr int " + re.search(r"\b" + name + r"\s*=\s*\d+", protocol).group(0) + ";"
                       for name in ("MAX_CLIENTS", "MAX_NAME_LENGTH"))
    return (FIXTURE.replace("@LIMITS@", limits)
            .replace("@SCORE_INFO@", extract_block(header, "struct SScoreInfo") + ";")
            .replace("@SCORE@", score).replace("@ANCHOR@", anchor)
            .replace("@BOARD_ALPHA@", alpha).replace("@COLUMNS@", columns)
            .replace("@ENTRY@", entries).replace("@DROWN_DRAWING@", drawing)
            .replace("@CONFIG@", config).replace("@SETTINGS@", settings))


FIXTURE = r'''
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
@LIMITS@
void Require(bool Value, const char *Message) { if(!Value) throw std::runtime_error(Message); }
bool Near(float A, float B) { return std::fabs(A-B) < 0.001f; }
struct vec2 { float x,y; vec2(float X=0,float Y=0):x(X),y(Y){} };
struct ColorRGBA {
    float r,g,b,a; ColorRGBA(float R=1,float G=1,float B=1,float A=1):r(R),g(G),b(B),a(A){}
    ColorRGBA WithAlpha(float A)const{return {r,g,b,A};}
};
bool Same(ColorRGBA A,ColorRGBA B){return Near(A.r,B.r)&&Near(A.g,B.g)&&Near(A.b,B.b)&&Near(A.a,B.a);}
std::vector<unsigned> Codepoints(const char *Text)
{
    std::vector<unsigned> Out;
    const auto *P = reinterpret_cast<const unsigned char *>(Text);
    while(*P)
    {
        unsigned C=*P++, Min=0; int N=0;
        if(C>=0xF0) { Require(C<=0xF4,"invalid UTF8 lead"); C&=7; N=3; Min=0x10000; }
        else if(C>=0xE0) { C&=15; N=2; Min=0x800; }
        else if(C>=0xC2) { C&=31; N=1; Min=0x80; }
        else Require(C<0x80,"invalid UTF8 lead");
        for(int I=0;I<N;++I) { Require((*P&0xC0)==0x80,"split UTF8 character"); C=(C<<6)|(*P++&63); }
        Require(C>=Min && C<=0x10FFFF && !(C>=0xD800 && C<=0xDFFF),"invalid UTF8 scalar");
        Out.push_back(C);
    }
    return Out;
}
float Measure(float Size,const char *Text)
{
    float Width=0;
    for(unsigned C:Codepoints(Text)) Width += Size * (C=='W' || (C>=0x80 && C!=0x2026) ? 1.0f : 0.5f);
    return Width;
}
void str_copy(char *Dst,const char *Src,size_t N)
{
    Require(N>0,"zero buffer"); size_t L=std::min(N-1,std::strlen(Src));
    while(L && (static_cast<unsigned char>(Src[L])&0xC0)==0x80) --L;
    std::memcpy(Dst,Src,L); Dst[L]=0;
}
template<size_t N> void str_copy(char (&Dst)[N],const char *Src) { str_copy(Dst,Src,N); }
void str_append(char *Dst,const char *Src,size_t N) { size_t L=std::strlen(Dst); str_copy(Dst+L,Src,N-L); }
int str_length(const char *S) { return int(std::strlen(S)); }
int str_comp(const char *A,const char *B) { return std::strcmp(A,B); }
template<class... T> void str_format(char *Dst,size_t N,const char *F,T... Args) { std::snprintf(Dst,N,F,Args...); }
template<class T> T absolute(T V) { return V<0 ? -V : V; }
enum class ETimeFormat { MINS_CENTISECS,HOURS };
void str_time(int64_t V,ETimeFormat Format,char *Dst,size_t N)
{
    if(Format==ETimeFormat::MINS_CENTISECS) std::snprintf(Dst,N,"%lld:%02lld.%02lld",V/6000,V/100%60,V%100);
    else std::snprintf(Dst,N,"%02lld:%02lld:%02lld",V/360000,V/6000%60,V/100%60);
}
struct STextContainerIndex { int id=-1; bool Valid()const{return id>=0;} void Reset(){id=-1;} };
struct CTextCursor { vec2 pos; float m_FontSize=0; std::vector<int> m_vColorSplits; void SetPosition(vec2 P){pos=P;} };
enum class EFontPreset { DEFAULT_FONT,ICON_FONT };
struct Draw { std::string text; float x,y,w,h; bool gradient=false; ColorRGBA color,outline; EFontPreset font=EFontPreset::DEFAULT_FONT; };
struct ITextRender
{
    int creates=0,next=0; std::map<int,Draw> containers; std::vector<Draw> draws;
    ColorRGBA color={0.2f,0.3f,0.4f,0.5f},outline={0.6f,0.7f,0.8f,0.9f};
    EFontPreset font=EFontPreset::DEFAULT_FONT;
    void SetFontPreset(EFontPreset F){font=F;}
    ColorRGBA GetTextColor(){return color;} ColorRGBA GetTextOutlineColor(){return outline;}
    ColorRGBA DefaultTextColor(){return {1,1,1,1};}
    void TextColor(ColorRGBA C){color=C;} void TextColor(float R,float G,float B,float A){color={R,G,B,A};}
    void TextOutlineColor(ColorRGBA C){outline=C;} void TextOutlineColor(float R,float G,float B,float A){outline={R,G,B,A};}
    void Text(float X,float Y,float Size,const char *S,float=-1)
    {draws.push_back({S,X,Y,Measure(Size,S),Size,false,color,outline,font});}
    float TextWidth(float Size,const char *S,int=-1,float=-1) {return Measure(Size,S);}
    void RecreateTextContainer(STextContainerIndex &Index,CTextCursor *C,const char *S)
    {
        ++creates; if(!Index.Valid()) Index.id=next++;
        containers[Index.id]={S,C->pos.x,C->pos.y,Measure(C->m_FontSize,S),C->m_FontSize,false};
    }
    void RenderTextContainer(STextContainerIndex I,ColorRGBA Color,ColorRGBA Outline)
    { Require(I.Valid() && containers.count(I.id),"uninitialized text container rendered");
      Draw D=containers.at(I.id);D.color=Color;D.outline=Outline;draws.push_back(D); }
    void TextEx(CTextCursor *C,const char *S)
    { Require(!C->m_vColorSplits.empty(),"gradient splits absent"); draws.push_back({S,C->pos.x,C->pos.y,Measure(C->m_FontSize,S),C->m_FontSize,true}); }
};
@SCORE_INFO@
constexpr int TEAM_SPECTATORS=-1, GAMESTATEFLAG_GAMEOVER=1, EMOTE_NORMAL=0;
namespace protocol7 { constexpr int GAMEFLAG_RACE=2; }
namespace FinishTime { constexpr int NOT_FINISHED_MILLIS=-1, NOT_FINISHED_TIMESCORE=-9999; }
struct Config {
    bool m_TcGradientName=false,m_ClShowhudScore=true,m_ClShowhudDummyActions=false;
#define MACRO_CONFIG_INT(Name,Script,Default,Minimum,Maximum,Flags,Description) int m_##Name=Default; static constexpr int Name##Min=Minimum,Name##Max=Maximum;
@CONFIG@
#undef MACRO_CONFIG_INT
} g_Config;
struct CTClientDrownBoard {
    struct SPlayerStats {int m_Freezes=0,m_Deaths=0,m_Saves=0,m_Lasts=0,m_Aleds=0,m_Jumps=0,m_HooksLaunched=0,m_PlayerHooks=0,m_TicksAlive=0,m_TicksFrozen=0;};
};
const char *TCLocalize(const char *Text){return Text;}
struct CUIRect {void HSplitTop(float,CUIRect *,CUIRect *){}};
constexpr int TEXTALIGN_ML=0,TEXTALIGN_TL=1;
namespace TClientLiquidGlass {float Px(float X){return X;}}
struct CUi
{
    static constexpr int ms_LinearScrollbarScale=1;int change=-1,scaleCalls=0;
    void DoLabel(CUIRect *,const char *,float,int){}
    void DoScrollbarOption(int *Id,int *Value,CUIRect *,const char *Label,int Min,int Max,const int *,int,const char *Suffix)
    {
        if(std::string(Label)!="Drown board scale")return;
        ++scaleCalls;Require(Id==&g_Config.m_TcDrownBoardScale&&Value==Id,"scale slider bound to wrong config");
        Require(Min==50&&Max==200&&std::string(Suffix)=="%","scale slider limits/unit");
        if(change>=0)*Value=change;
    }
};
struct Settings
{
    CUi ui;CUi *Ui(){return &ui;}
    void DoButton_CheckBoxAutoVMarginAndSet(int *,const char *,int *,CUIRect *,float){}
    void Render(bool LiquidGlass)
    {
        CUIRect LeftView,Label,Button;constexpr float LineSize=20,MarginSmall=5,MarginBetweenSections=10,HeadlineHeight=20,HeadlineFontSize=14,EditBoxFontSize=12;
        @SETTINGS@
    }
};
struct CTeeRenderInfo { float m_Size=0; };
struct CAnimState { static const CAnimState *GetIdle(){static CAnimState A;return &A;} };
struct CNetObj_PlayerInfo { int m_ClientId=0,m_Team=0,m_Score=0; };
struct GameInfo { int m_GameStateFlags=0,m_GameFlags=0; };
struct CGameClient
{
    struct CClientData { CTeeRenderInfo m_RenderInfo; int m_FinishTimeSeconds=-1,m_FinishTimeMillis=0; std::string name; };
    struct { GameInfo *m_pGameInfoObj=nullptr; void *m_pGameDataObj=nullptr; int m_LocalClientId=-1;
        CNetObj_PlayerInfo *m_pLocalInfo=nullptr; CNetObj_PlayerInfo *m_apInfoByScore[MAX_CLIENTS]{}; } m_Snap;
    struct {bool m_TimeScore=false;} m_GameInfo;
    CClientData m_aClients[MAX_CLIENTS]; bool team=false,m_ReceivedDDNetPlayerFinishTimes=false;
    bool IsTeamPlay(){return team;}
    void StreamerName(int Id,char *Dst,size_t N){Require(Id>=0 && Id<MAX_CLIENTS,"invalid client");str_copy(Dst,m_aClients[Id].name.c_str(),N);}
};
struct ClientStub { bool sixup=false; bool IsSixup(){return sixup;} float GlobalTime(){return 1.25f;}
    bool dummy=false;int GameTickSpeed(){return 50;} bool DummyConnected(){return dummy;}
};
struct CTClientGradient
{
    static bool AppliesTo(int,CGameClient *){return true;}
    static float AnimatePhase(float T){return T;}
    static std::vector<int> BuildAnimatedTextSplits(const char *,int,CGameClient *,float){return {1};}
};
struct CRenderTools
{
    std::vector<Draw> tees;
    static void GetRenderTeeOffsetToRenderedTee(const CAnimState *,CTeeRenderInfo *,vec2 &Offset){Offset={0,0};}
    void RenderTee(const CAnimState *,CTeeRenderInfo *Info,int,vec2,vec2 P,float Alpha=1)
    {tees.push_back({"tee",P.x-Info->m_Size/2,P.y-Info->m_Size/2,Info->m_Size,Info->m_Size,false,{1,1,1,Alpha},{}});}
};
struct IGraphics
{
    struct CQuadItem {float x,y,w,h; CQuadItem(float X,float Y,float W,float H):x(X),y(Y),w(W),h(H){} };
    struct Cell { CQuadItem quad; std::array<ColorRGBA,4> colors; };
    std::vector<Cell> cells; std::array<ColorRGBA,4> colors; bool active=false,cleared=false; int begins=0,ends=0,resets=0;
    void TextureClear(){cleared=true;}
    void QuadsBegin(){Require(cleared && !active,"veil batch start");active=true;++begins;}
    void SetColor4(ColorRGBA A,ColorRGBA B,ColorRGBA C,ColorRGBA D){colors={A,B,C,D};}
    void QuadsDrawTL(const CQuadItem *Q,int N){Require(active && N==1,"veil quad batch");cells.push_back({*Q,colors});}
    void QuadsEnd(){Require(active,"veil batch end");active=false;++ends;}
    void SetColor(float R,float G,float B,float A){Require(!active,"color reset before flush");++resets;colors.fill({R,G,B,A});}
};
struct CHud
{
    float m_Width=400; int m_LastLocalClientId=-1; SScoreInfo m_aScoreInfo[2];
    ITextRender text; CGameClient game; ClientStub client; CRenderTools render; IGraphics graphics;
    ITextRender *TextRender(){return &text;} CGameClient *GameClient(){return &game;}
    ClientStub *Client(){return &client;} CRenderTools *RenderTools(){return &render;} IGraphics *Graphics(){return &graphics;}
    void RenderScoreHud();
    bool m_SpectatorCountBoxShown=false; float m_SpectatorCountBoxHeight=0;
    float Anchor() { @ANCHOR@ return RightHudTop; }
    void Drown(const std::vector<CTClientDrownBoard::SPlayerStats> &Rows)
    {
        const float RightHudTop=Anchor();
        @BOARD_ALPHA@
        @COLUMNS@
        @ENTRY@
        std::vector<SEntry> vEntries;
        for(size_t I=0;I<Rows.size();++I)vEntries.push_back({int(I),Rows[I]});
        if(vEntries.empty())return;
        @DROWN_DRAWING@
    }
};
@SCORE@
struct Scene
{
    CHud hud; GameInfo info; std::array<CNetObj_PlayerInfo,MAX_CLIENTS> players;
    Scene(){g_Config={};hud.game.m_Snap.m_pGameInfoObj=&info;
        for(int I=0;I<MAX_CLIENTS;++I){players[I]={I,0,100-I};hud.game.m_aClients[I].name="p"+std::to_string(I);}}
    void Populate(int N,int Local=-1)
    {
        std::fill(std::begin(hud.game.m_Snap.m_apInfoByScore),std::end(hud.game.m_Snap.m_apInfoByScore),nullptr);
        for(int I=0;I<N;++I) hud.game.m_Snap.m_apInfoByScore[I]=&players[I];
        hud.game.m_Snap.m_LocalClientId=Local;
        hud.game.m_Snap.m_pLocalInfo=Local>=0 ? &players[Local] : nullptr;
    }
    void Frame(){hud.text.draws.clear();hud.render.tees.clear();hud.RenderScoreHud();}
};
bool Overlap(const Draw &A,const Draw &B)
{return A.x < B.x+B.w-0.001f && B.x < A.x+A.w-0.001f && A.y < B.y+B.h-0.001f && B.y < A.y+A.h-0.001f;}
void Layout(CHud &H,int Count)
{
    Require(int(H.render.tees.size())==Count,"wrong player/tee count");
    std::vector<Draw> All=H.text.draws; All.insert(All.end(),H.render.tees.begin(),H.render.tees.end());
    int Scores=0,Names=0,Ranks=0,Tees=0;
    for(const auto &D:All)
    {
        Require(D.x>=0 && D.x+D.w<=H.m_Width+0.001f,"right HUD overflow");
        Require(D.y>=229 && D.y+D.h<=285,"restored score HUD exceeds 56 height");
        if(D.text=="tee")
        {Require(Near(D.w,18)&&Near(D.h,18)&&Near(D.y,Tees++==0?229:257),"restored tee geometry");}
        else if(Near(D.h,14))
        {Require(Near(D.y,Scores++==0?231:259)&&Near(D.x+D.w,H.m_Width-3),"restored score geometry");}
        else if(Near(D.h,10))
        {Require(Near(D.y,Ranks++==0?233:261),"restored rank geometry");}
        else
        {Require(Near(D.h,8)&&Near(D.y,Names++==0?247:275),"restored name geometry");}
    }
    Require(Scores==2 && Ranks==2 && Names==Count,"missing restored text rows");
    Require(H.graphics.cells.empty()&&H.graphics.begins==0,"score HUD frame/background returned");
    for(size_t I=0;I<All.size();++I) for(size_t J=I+1;J<All.size();++J)
        if(All[I].w>0 && All[J].w>0) Require(!Overlap(All[I],All[J]),"score/tee/rank/name overlap");
}
const Draw &Cached(CHud &H,STextContainerIndex I){Require(I.Valid(),"missing container");return H.text.containers.at(I.id);}
void Population()
{
    for(int N:{0,1,2}) for(float Width:{300.0f,400.0f,533.3333f})
    {
        Scene S; S.hud.m_Width=Width; S.Populate(N); S.Frame(); Layout(S.hud,N);
        if(N==2 && Width==400)
        {
            Require(Near(Cached(S.hud,S.hud.m_aScoreInfo[0].m_TextScoreContainerIndex).x,376),"restored Split3 score position");
            Require(Near(Cached(S.hud,S.hud.m_aScoreInfo[0].m_TextRankContainerIndex).x,344),"restored ImageSize16/PosSize16 rank position");
            Require(Near(Cached(S.hud,S.hud.m_aScoreInfo[0].m_OptionalNameTextContainerIndex).x,341),"restored name anchor");
            Require(Near(S.hud.render.tees[0].x,358),"restored tee anchor");
        }
        for(int I=0;I<2;++I)
        {
            const auto &C=S.hud.m_aScoreInfo[I];
            Require(C.m_Initialized && C.m_TextScoreContainerIndex.Valid() && C.m_TextRankContainerIndex.Valid(),"empty-score initialization failed");
            Require(C.m_OptionalNameTextContainerIndex.Valid()==(I<N),"unexpected name container");
        }
        int Creates=S.hud.text.creates; S.Frame(); Require(S.hud.text.creates==Creates,"unchanged frame rebuilds text");
        S.Populate(2); S.Frame(); Layout(S.hud,2); S.Populate(1); S.Frame(); Layout(S.hud,1);
        S.Populate(0); S.Frame(); Layout(S.hud,0); Require(S.hud.m_aScoreInfo[0].m_aPlayerNameText[0]==0,"stale absent-player name");
        S.info.m_GameStateFlags=GAMESTATEFLAG_GAMEOVER; S.Frame(); Require(S.hud.text.draws.empty(),"game-over HUD drawn");
    }
}
void Names()
{
    Scene S; S.Populate(2); S.hud.game.m_aClients[0].name=u8"天地玄黄宇";
    S.hud.game.m_aClients[1].name=std::string(15,'W'); S.Frame(); Layout(S.hud,2);
    Require(std::string(S.hud.m_aScoreInfo[0].m_aPlayerNameText)==u8"天地玄黄宇","legal CJK name changed");
    const auto &Wide=Cached(S.hud,S.hud.m_aScoreInfo[1].m_OptionalNameTextContainerIndex);
    Require(Wide.text==std::string(15,'W')&&Near(Wide.w,120)&&Near(Wide.x,279),"original untruncated name/right edge not restored");
    S.hud.game.m_aClients[0].name=u8"é界😀";S.Frame();Layout(S.hud,2);
    Require(Cached(S.hud,S.hud.m_aScoreInfo[0].m_OptionalNameTextContainerIndex).text==u8"é界😀","mixed UTF8 name changed");
}
void CacheChanges()
{
    Scene S; S.Populate(3,2); S.players[0].m_Score=S.players[1].m_Score=S.players[2].m_Score=5;
    S.Frame(); Require(std::string(S.hud.m_aScoreInfo[1].m_aRankText)=="3.","local rank selection");
    S.Populate(2,2); S.hud.game.m_Snap.m_apInfoByScore[1]=&S.players[2]; S.Frame();
    Require(Cached(S.hud,S.hud.m_aScoreInfo[1].m_TextRankContainerIndex).text=="2.","rank-only cache stale");
    std::swap(S.hud.game.m_Snap.m_apInfoByScore[0],S.hud.game.m_Snap.m_apInfoByScore[1]); S.Frame();
    Require(Cached(S.hud,S.hud.m_aScoreInfo[0].m_OptionalNameTextContainerIndex).text=="p2","reordered player name cache stale");
    S.players[2].m_Score=std::numeric_limits<int>::min(); S.Frame(); Layout(S.hud,2);
    Require(Cached(S.hud,S.hud.m_aScoreInfo[0].m_TextScoreContainerIndex).text=="-2147483648","score change cache stale");
    S.hud.game.m_GameInfo.m_TimeScore=true; S.Frame(); Layout(S.hud,2);
    S.hud.game.m_ReceivedDDNetPlayerFinishTimes=true; S.hud.game.m_aClients[2].m_FinishTimeSeconds=3661;
    S.Frame(); Require(Cached(S.hud,S.hud.m_aScoreInfo[0].m_TextScoreContainerIndex).text=="01:01:01","finish time not refreshed");
    S.hud.client.sixup=true; S.info.m_GameFlags=protocol7::GAMEFLAG_RACE; S.Frame(); Layout(S.hud,2);
    S.hud.client.sixup=false; S.hud.game.m_ReceivedDDNetPlayerFinishTimes=false;
    S.players[2].m_Score=FinishTime::NOT_FINISHED_TIMESCORE; S.Frame(); Layout(S.hud,2);
    Require(Cached(S.hud,S.hud.m_aScoreInfo[0].m_TextScoreContainerIndex).text.empty(),"unfinished time retained score");
}
void Gradients()
{
    Scene S;S.Populate(2);S.Frame();
    g_Config.m_TcGradientName=true; S.hud.game.m_aClients[0].name="new-name"; S.Frame(); Layout(S.hud,2);
    Require(S.hud.m_aScoreInfo[0].m_NameWasGradient,"gradient state not saved");
    Require(std::count_if(S.hud.text.draws.begin(),S.hud.text.draws.end(),[](const Draw &D){return D.gradient;})==2,"gradient did not replace cached name");
    g_Config.m_TcGradientName=false; S.Frame(); Layout(S.hud,2);
    Require(Cached(S.hud,S.hud.m_aScoreInfo[0].m_OptionalNameTextContainerIndex).text=="new-name","gradient-to-normal stale name");
    Require(!S.hud.m_aScoreInfo[0].m_NameWasGradient,"gradient state stuck");
    int Creates=S.hud.text.creates;S.Frame();Require(S.hud.text.creates==Creates,"gradient recovery never settles");
}
void Anchor()
{
    Scene S;Require(Near(S.hud.Anchor(),225),"restored non-team reserve must be 56");
    S.hud.game.team=true;S.hud.game.m_Snap.m_pGameDataObj=&S.info;Require(Near(S.hud.Anchor(),225),"team height changed");
    S.hud.game.m_Snap.m_pGameDataObj=nullptr;Require(Near(S.hud.Anchor(),225),"missing team data must still reserve 56");
    g_Config.m_ClShowhudScore=false;Require(Near(S.hud.Anchor(),281),"hidden-score anchor");
}
void Drown()
{
    for(int Opacity:{-30,0,25,100,150}) for(bool ShowTee:{false,true}) for(int Mask:{0,1,133,256,1024})
    {
        Scene S;auto &H=S.hud;auto &T=H.text;auto &G=H.graphics;
        g_Config.m_TcDrownBoardOpacity=Opacity;g_Config.m_TcDrownBoardShowTee=ShowTee;
        g_Config.m_TcDrownBoardColumns=Mask;g_Config.m_TcDrownBoardScale=100;g_Config.m_TcDrownBoardMaxPlayers=2;
        H.game.m_aClients[0].name=std::string(15,'W');H.game.m_aClients[1].name=u8"天地玄黄宇";
        const ColorRGBA BeforeColor=T.color,BeforeOutline=T.outline,BeforeGraphics={0.3f,0.4f,0.5f,0.6f};
        G.colors.fill(BeforeGraphics);
        std::vector<CTClientDrownBoard::SPlayerStats> Rows(3);
        Rows[0].m_Freezes=12;Rows[0].m_Saves=3;Rows[0].m_PlayerHooks=4;Rows[0].m_TicksAlive=125;
        H.Drown(Rows);
        const float Alpha=Opacity<=0?0:Opacity>=100?1:0.25f;
        Require(Same(T.color,BeforeColor)&&Same(T.outline,BeforeOutline),"drown text color/outline not restored");
        Require(T.font==EFontPreset::DEFAULT_FONT,"icon font leaked into later HUD text");
        Require(G.cells.empty()&&G.begins==0&&G.ends==0&&G.resets==0&&!G.cleared,"drown background submitted");
        for(auto C:G.colors)Require(Same(C,BeforeGraphics),"drown graphics state changed");
        if(Alpha==0){Require(T.draws.empty()&&H.render.tees.empty(),"zero opacity still draws");continue;}
        const int Columns=Mask==133?3:1;
        Require(int(T.draws.size())==4+3*Columns,"drown text/icon row count");
        std::vector<float> Edges;
        for(const auto &D:T.draws)
        {
            Require(Same(D.outline,{0,0,0,0.80f*Alpha}),"drown black outline too faint/wrong");
            Require(D.x>=0&&D.x+D.w<=H.m_Width,"drown right overflow in selected fixture");
            if(D.font==EFontPreset::ICON_FONT)
            {
                Require(Near(D.h,6.5f)&&Near(D.color.a,0.95f*Alpha),"unified icon size/opacity");
                auto Points=Codepoints(D.text.c_str());Require(Points.size()==1&&Points[0]>=0xF000&&Points[0]<=0xF8FF,"icon is not a single Font Awesome glyph");
                Edges.push_back(D.x+D.w);
            }
            else if(D.text=="Drown board"||D.text=="+1")
                Require(Near(D.h,6)&&Near(D.color.a,0.90f*Alpha),"title/more text shrunk or faded");
            else if(D.text==std::string(6,'W')+u8"…"||D.text==u8"天地玄黄宇")
                Require(Near(D.h,6.5f)&&D.w<=44&&Same(D.color,{1,1,1,Alpha}),"name size/budget/white opacity");
            else
                Require(Near(D.h,6.5f)&&Near(D.color.a,(D.text==u8"·"?0.90f:1.0f)*Alpha),"zero/nonzero value size or opacity");
        }
        Require(int(Edges.size())==Columns,"missing unified icons");
        // Actual render order is title, icons, name/cells per row, then more.
        for(int R=0;R<2;++R)
        {
            const size_t NameIndex=1+Columns+R*(1+Columns);const auto &Name=T.draws[NameIndex];
            Require(Name.text==(R==0?std::string(6,'W')+u8"…":std::string(u8"天地玄黄宇")),"name truncation or row ordering");
            for(int C=0;C<Columns;++C)
                Require(Near(T.draws[NameIndex+1+C].x+T.draws[NameIndex+1+C].w,Edges[C]),"icon/value columns not right-aligned");
        }
        Require(Near(T.draws.back().x+T.draws.back().w,Edges.back()),"more indicator not right-aligned");
        Require(int(H.render.tees.size())==(ShowTee?2:0),"show-tee selection changed");
        for(const auto &Tee:H.render.tees)Require(Near(Tee.w,8)&&Near(Tee.h,8)&&Near(Tee.color.a,Alpha),"tee size/opacity");
        if(Mask==133)
        {
            Require(Near(T.draws[0].x,306)&&Near(T.draws[0].y,181.25f),"name44/columns11/gap3.5/header9.5 layout changed");
            Require(Near(Edges[0],364)&&Near(Edges[1],378.5f)&&Near(Edges[2],393),"column minimum width/gap changed");
            Require(Near(T.draws[4].y,190.5f)&&Near(T.draws[8].y,200),"row height9.5 changed");
        }
    }
}
struct BoardReplay {std::vector<Draw> text,tees;float bottom;};
BoardReplay ReplayBoard(float Width,int Scale,int Opacity,int Count,int Mask,bool Stacked,bool Tee)
{
    Scene S;auto &H=S.hud;H.m_Width=Width;
    g_Config.m_TcDrownBoardScale=Scale;g_Config.m_TcDrownBoardOpacity=Opacity;
    g_Config.m_TcDrownBoardColumns=Mask;g_Config.m_TcDrownBoardMaxPlayers=Count;
    g_Config.m_TcDrownBoardShowTee=Tee;g_Config.m_ClShowhudDummyActions=Stacked;
    H.client.dummy=Stacked;H.m_SpectatorCountBoxShown=Stacked;H.m_SpectatorCountBoxHeight=17;
    std::vector<CTClientDrownBoard::SPlayerStats> Rows(Count+1);
    for(auto &R:Rows){R.m_Freezes=12345;R.m_Saves=765;R.m_Deaths=54;R.m_PlayerHooks=456789;R.m_TicksAlive=12345678;R.m_TicksFrozen=123456;}
    H.Drown(Rows);
    Require(g_Config.m_TcDrownBoardScale==Scale&&g_Config.m_TcDrownBoardOpacity==Opacity&&g_Config.m_TcDrownBoardColumns==Mask,"drawing rewrites saved choices");
    Require(H.graphics.cells.empty()&&H.graphics.begins==0,"scale reintroduced background");
    return {H.text.draws,H.render.tees,H.Anchor()-6-(Stacked?54.0f:0.0f)};
}
void DrownScaling()
{
    for(int Mask:{133,2047})for(int Count:{1,5,16})for(bool Tee:{false,true})
    {
        const auto Base=ReplayBoard(2000,100,70,Count,Mask,false,Tee);
        const int Columns=Mask==133?3:11;
        Require(int(Base.text.size())==2+Columns+Count*(Columns+1),"selected columns were filtered");
        const auto &BaseName=Base.text[1+Columns];
        Require(Near(BaseName.h,6.5f),"100 percent is not the clear-version reference");
        const float BaseWidth=1997-BaseName.x+3.5f+(Tee?10.0f:0.0f);
        const float BaseHeight=Base.bottom-Base.text[0].y+4.75f;
        for(int Scale:{50,70,100,200})for(float Width:{168.75f,300.0f,400.0f,533.3333f})for(bool Stacked:{false,true})
        {
            auto Got=ReplayBoard(Width,Scale,70,Count,Mask,Stacked,Tee);
            const float Effective=std::min({Scale/100.0f,(Width-6)/BaseWidth,(Got.bottom-32)/BaseHeight});
            Require(Got.text.size()==Base.text.size()&&Got.tees.size()==Base.tees.size(),"scaling hides selected rows/columns");
            for(int Kind=0;Kind<2;++Kind)
            {
                const auto &Actual=Kind?Got.tees:Got.text;const auto &Original=Kind?Base.tees:Base.text;
                for(size_t I=0;I<Actual.size();++I)
                {
                    const auto &D=Actual[I];const auto &B=Original[I];
                    Require(D.text==B.text&&Near(D.w,B.w*Effective)&&Near(D.h,B.h*Effective),"font/icon/tee not uniformly scaled");
                    Require(Near(Width-3-D.x,(1997-B.x)*Effective)&&Near(Got.bottom-D.y,(Base.bottom-B.y)*Effective),"padding/gaps/anchors not uniformly scaled");
                    Require(D.x>=3-0.002f&&D.x+D.w<=Width-3+0.002f&&D.y>=32-0.002f&&D.y+D.h<=Got.bottom+0.002f,"scaled board violates viewport/stack bounds");
                    Require(Same(D.color,B.color)&&Same(D.outline,B.outline),"geometry scale incorrectly changes opacity");
                }
            }
        }
    }
    // Independently vary opacity with fixed requested geometry.
    const auto Low=ReplayBoard(400,70,25,5,133,false,true);
    const auto High=ReplayBoard(400,70,100,5,133,false,true);
    Require(Low.text.size()==High.text.size(),"opacity alters layout");
    for(size_t I=0;I<Low.text.size();++I)
    {
        const auto &A=Low.text[I];const auto &B=High.text[I];
        Require(A.text==B.text&&Near(A.x,B.x)&&Near(A.y,B.y)&&Near(A.w,B.w)&&Near(A.h,B.h),"opacity changes geometry");
        Require(Near(A.color.a,B.color.a*0.25f)&&Near(A.outline.a,B.outline.a*0.25f),"opacity not independent of scale");
    }
}
void SettingsChoices()
{
    g_Config={};Require(g_Config.m_TcDrownBoardScale==70&&g_Config.m_TcDrownBoardOpacity==70,"scale/opacity defaults must independently be 70");
    Require(Config::TcDrownBoardScaleMin==50&&Config::TcDrownBoardScaleMax==200&&Config::TcDrownBoardOpacityMin==0&&Config::TcDrownBoardOpacityMax==100,"config ranges changed");
    for(bool Glass:{false,true})for(int Mask:{0,1,133,2047})for(int Reset:{0,1})for(int Change:{-1,50,70,100,200})
    {
        g_Config={};g_Config.m_TcDrownBoardColumns=Mask;g_Config.m_TcDrownBoardResetOnWipe=Reset;
        g_Config.m_TcDrownBoardOpacity=37;g_Config.m_TcDrownBoardMaxPlayers=11;g_Config.m_TcDrownBoardShowTee=0;
        g_Config.m_TcDrownBoardIncludeTeam0=0;g_Config.m_TcDrownBoardScale=125;
        Settings S;S.ui.change=Change;S.Render(Glass);
        Require(S.ui.scaleCalls==1,"scale slider absent/duplicated");
        Require(g_Config.m_TcDrownBoardScale==(Change<0?125:Change),"scale slider does not apply requested percentage");
        Require(g_Config.m_TcDrownBoardColumns==Mask&&g_Config.m_TcDrownBoardResetOnWipe==Reset,"opening settings/scale slider overwrites column/reset preference");
        Require(g_Config.m_TcDrownBoardOpacity==37&&g_Config.m_TcDrownBoardMaxPlayers==11&&g_Config.m_TcDrownBoardShowTee==0&&g_Config.m_TcDrownBoardIncludeTeam0==0,"scale slider changes unrelated settings");
    }
}
int main(int Argc,char **Argv)
{
    try
    {
        Require(Argc==2,"select fixture case");const std::string Case=Argv[1];
        if(Case=="population")Population();else if(Case=="names")Names();else if(Case=="cache")CacheChanges();
        else if(Case=="gradients")Gradients();else if(Case=="anchor")Anchor();else if(Case=="drown")Drown();
        else if(Case=="scale")DrownScaling();else if(Case=="settings")SettingsChoices();
        else throw std::runtime_error("unknown fixture case");
        std::printf("PASS %s\n",Argv[1]);return 0;
    }
    catch(const std::exception &E){std::fprintf(stderr,"%s\n",E.what());return 1;}
}
'''


class HudRenderLayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Reuse the existing hidden /MP1 fixture tool, not its UI test cases.
        with patch.object(_tools, "fixture_source", fixture_source):
            _tools.PlayerStatusUiTest.setUpClass.__func__(cls)

    check_case = _tools.PlayerStatusUiTest.check_case

    def test_zero_one_two_players_and_initialization(self):
        self.check_case("population")

    def test_original_names_not_compact_truncated(self):
        self.check_case("names")

    def test_rank_reorder_score_time_cache_changes(self):
        self.check_case("cache")

    def test_gradient_switch_restores_current_cached_name(self):
        self.check_case("gradients")

    def test_score_height_and_right_hud_anchor(self):
        self.check_case("anchor")

    def test_plain_drown_typography_alpha_alignment_and_state(self):
        self.check_case("drown")

    def test_uniform_scale_narrow_aspects_all_columns_and_stack_bounds(self):
        self.check_case("scale")

    def test_settings_scale_defaults_and_preserved_choices(self):
        self.check_case("settings")
        for locale in ("simplified_chinese", "traditional_chinese"):
            with self.subTest(locale=locale):
                lines = (ROOT / f"data/tclient/languages/{locale}.txt").read_text(encoding="utf-8-sig").splitlines()
                self.assertEqual(lines.count("Drown board scale"), 1)
                self.assertEqual(lines[lines.index("Drown board scale") + 1], "== 落水榜大小比例")


if __name__ == "__main__":
    unittest.main()
