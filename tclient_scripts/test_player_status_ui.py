#!/usr/bin/env python3
"""Run extracted blacklist rendering / ESC friend controls; no DDNet or real settings.

Windows: python -X utf8 -I -B tclient_scripts/test_player_status_ui.py -v
Only the temporary source fixture is compiled (MSVC /MP1, hidden/BelowNormal).
The renderer/UI are recording substitutes: this does not validate GPU glyph bounds.
"""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def extract_block(source, marker):
    """Same balanced-body seam as the existing source-fixture tests."""
    start = source.index(marker)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
        end += 1
    return source[start:end]


def fixture_source():
    status = (ROOT / "src/game/client/components/tclient/player_status.cpp").read_text(encoding="utf-8")
    menus = (ROOT / "src/game/client/components/menus_ingame.cpp").read_text(encoding="utf-8")
    players = extract_block(menus, "void CMenus::RenderPlayers(")
    columns = players[players.index("struct SColSpec"):players.index("CUIRect ColStrip = HeaderCols;")]
    rows = players[players.index("const bool FriendFilterForced ="):players.index("if(DoPlayerSwitch(&s_aGlassPlayerIds[Index][4]")]
    return (FIXTURE.replace("@SKULL_METHOD@", extract_block(status, "void CPlayerStatus::RenderBlacklistSkulls()"))
            .replace("@COLUMNS@", columns).replace("@FRIEND_ROW@", rows))


FIXTURE = r'''
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

constexpr int MAX_CLIENTS = 8;
struct vec2
{
    float x = 0, y = 0;
    vec2() = default;
    vec2(float X, float Y) : x(X), y(Y) {}
    vec2 operator+(vec2 V) const { return {x + V.x, y + V.y}; }
};
struct ColorRGBA
{
    float r, g, b, a;
    ColorRGBA(float R = 1, float G = 1, float B = 1, float A = 1) : r(R), g(G), b(B), a(A) {}
    ColorRGBA WithAlpha(float A) const { return {r, g, b, A}; }
};
bool Near(float A, float B) { return std::abs(A - B) < 0.02f; }
bool Same(vec2 A, vec2 B) { return Near(A.x, B.x) && Near(A.y, B.y); }
bool Same(ColorRGBA A, ColorRGBA B) { return Near(A.r, B.r) && Near(A.g, B.g) && Near(A.b, B.b) && Near(A.a, B.a); }
void Require(bool Value, const char *pMessage) { if(!Value) throw std::runtime_error(pMessage); }
struct CScreenRect
{
    vec2 m_TopLeft, m_BottomRight;
    CScreenRect(float X = 0, float Y = 0, float R = 800, float B = 600) : m_TopLeft(X, Y), m_BottomRight(R, B) {}
    float Width() const { return m_BottomRight.x - m_TopLeft.x; }
    float Height() const { return m_BottomRight.y - m_TopLeft.y; }
    bool Inside(vec2 P) const { return P.x >= m_TopLeft.x && P.x <= m_BottomRight.x && P.y >= m_TopLeft.y && P.y <= m_BottomRight.y; }
};
bool Same(CScreenRect A, CScreenRect B) { return Same(A.m_TopLeft, B.m_TopLeft) && Same(A.m_BottomRight, B.m_BottomRight); }
struct GraphicsStub
{
    CScreenRect screen;
    ColorRGBA color;
    int maps = 0, width = 1920, height = 1080;
    bool drawing = false;
    std::vector<vec2> circles;
    CScreenRect GetScreen() const { return screen; }
    int ScreenWidth() const { return width; }
    int ScreenHeight() const { return height; }
    float ScreenAspect() const { return float(width) / height; }
    CScreenRect MapScreenToWorld(float X, float Y, float, float, float, int, int, float Aspect, float Zoom)
    {
        const float H = 600.0f * Zoom;
        return {X - H * Aspect / 2, Y - H / 2, X + H * Aspect / 2, Y + H / 2};
    }
    vec2 Project(vec2 P) const { return {(P.x - screen.m_TopLeft.x) * width / screen.Width(), (P.y - screen.m_TopLeft.y) * height / screen.Height()}; }
    void MapScreen(CScreenRect R) { Require(!drawing, "projection changed inside quad batch"); screen = R; ++maps; }
    void TextureClear() {}
    void QuadsBegin() { Require(!drawing, "nested quad batch"); drawing = true; color = {}; }
    void QuadsEnd() { Require(drawing, "unbalanced quad batch"); drawing = false; }
    void SetColor(float R, float G, float B, float A) { color = {R, G, B, A}; }
    void SetColor(ColorRGBA C) { color = C; }
    void DrawCircle(float X, float Y, float, int) { Require(drawing, "circle outside batch"); circles.push_back(Project({X, Y})); }
};
enum class EFontPreset { DEFAULT_FONT, ICON_FONT };
namespace ETextRenderFlags
{
    constexpr unsigned TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH = 1, TEXT_RENDER_FLAG_NO_X_BEARING = 2,
        TEXT_RENDER_FLAG_NO_Y_BEARING = 4, TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT = 8, TEXT_RENDER_FLAG_NO_OVERSIZE = 16;
}
namespace FontIcon
{
    constexpr const char *SKULL = "skull", *HEART = "heart", *VOLUME_XMARK = "mute", *COMMENT_SLASH = "emote";
}
struct TextStub
{
    GraphicsStub *graphics;
    EFontPreset font = EFontPreset::DEFAULT_FONT;
    ColorRGBA color, outline{0, 0, 0, 0.3f};
    unsigned flags = 0;
    int widths = 0;
    std::vector<vec2> skulls;
    explicit TextStub(GraphicsStub *pGraphics) : graphics(pGraphics) {}
    void SetFontPreset(EFontPreset F) { font = F; }
    void TextColor(ColorRGBA C) { color = C; }
    ColorRGBA GetTextColor() const { return color; }
    ColorRGBA DefaultTextColor() const { return {}; }
    void SetRenderFlags(unsigned F) { flags = F; }
    unsigned GetRenderFlags() const { return flags; }
    float TextWidth(float Size, const char *, int = -1, float = -1) { ++widths; return Size * 0.75f; }
    void Text(float X, float Y, float Size, const char *pText, float)
    {
        Require(font == EFontPreset::ICON_FONT && std::string(pText) == FontIcon::SKULL, "wrong skull font/glyph");
        skulls.push_back(graphics->Project({X + Size * 0.75f / 2, Y + Size / 2}));
    }
};
struct CUIRect { float x = 0, y = 0, w = 68, h = 38; };
constexpr int TEXTALIGN_MC = 0, BUTTONFLAG_LEFT = 1;
namespace TClientLiquidGlass { float Px(float V) { return V; } }
struct UiStub
{
    TextStub *text;
    bool pressed = false, hot = false, click = false;
    const void *friendId = nullptr;
    int calls = 0;
    std::string icon;
    ColorRGBA tint;
    explicit UiStub(TextStub *pText) : text(pText) {}
    bool CheckActiveItem(const void *pId) const { return pressed && pId == friendId; }
    const void *HotItem() const { return hot ? friendId : nullptr; }
    void DoLabel(const CUIRect *, const char *pText, float, int)
    {
        Require(text->font == EFontPreset::ICON_FONT, "heart must use icon font");
        icon = pText; tint = text->color;
    }
    int DoButtonLogic(const void *pId, int, const CUIRect *pRect, int Flags)
    {
        Require(pId == friendId && Flags == BUTTONFLAG_LEFT && pRect->w >= 28 && pRect->h >= 28, "friend hit target/identity changed");
        ++calls;
        return click;
    }
};
struct Config { int m_ClNamePlates = 1, m_ClNamePlatesOffset = 0, m_TcShowSettingsGear = 1, m_ClShowChatFriends = 0, m_TcFontSize = 100; } g_Config;
struct CNetObj_PlayerInfo { bool m_Local = false; };
struct FriendList
{
    int count = 1, adds = 0, removes = 0;
    std::string name, clan;
    int NumFriends() const { return count; }
    void AddFriend(const char *pName, const char *pClan) { ++adds; name = pName; clan = pClan; }
    void RemoveFriend(const char *pName, const char *pClan) { ++removes; name = pName; clan = pClan; }
};
struct GameStub
{
    struct Console { bool active = false; bool IsActive() const { return active; } } m_GameConsole, m_Menus;
    struct Camera { vec2 m_Center; float m_Zoom = 1; } m_Camera;
    struct Snap
    {
        CNetObj_PlayerInfo *m_apPlayerInfos[MAX_CLIENTS] = {};
        struct Character { bool m_Active = false; } m_aCharacters[MAX_CLIENTS];
    } m_Snap;
    struct ClientData
    {
        bool m_Foe = false, m_Friend = false;
        int m_ChatIgnore = 0, m_EmoticonIgnore = 0;
        vec2 m_RenderPos;
        char m_aName[16] = "player", m_aClan[16] = "clan";
    } m_aClients[MAX_CLIENTS];
    struct NamePlates
    {
        float height = 0;
        int calls = 0;
        float GetNamePlateHeight(int) { ++calls; return height; }
    } m_NamePlates;
    struct Tooltips
    {
        std::string label;
        void DoToolTip(const void *, const CUIRect *, const char *pLabel) { label = pLabel; }
    } m_Tooltips;
    FriendList foes, friends;
    int refreshes = 0;
    FriendList *Foes() { return &foes; }
    FriendList *Friends() { return &friends; }
    GameStub *Client() { return this; }
    void ServerBrowserUpdate() { ++refreshes; }
};
struct CPlayerStatus
{
    GraphicsStub graphics;
    TextStub text{&graphics};
    GameStub game;
    CNetObj_PlayerInfo info[MAX_CLIENTS];
    bool settings = false;
    mutable int settingsCalls = 0;
    GraphicsStub *Graphics() { return &graphics; }
    TextStub *TextRender() { return &text; }
    GameStub *GameClient() { return &game; }
    bool SettingsOpen(int) const { ++settingsCalls; return settings; }
    void Activate(int Id = 1)
    {
        game.m_Snap.m_apPlayerInfos[Id] = &info[Id];
        game.m_Snap.m_aCharacters[Id].m_Active = true;
        game.m_aClients[Id].m_Foe = true;
        game.m_aClients[Id].m_RenderPos = game.m_Camera.m_Center + vec2(20 * Id, 90);
    }
    CScreenRect World()
    {
        return graphics.MapScreenToWorld(game.m_Camera.m_Center.x, game.m_Camera.m_Center.y, 100, 100, 100, 0, 0, graphics.ScreenAspect(), game.m_Camera.m_Zoom);
    }
    vec2 ExpectedCenter()
    {
        const auto W = World();
        const auto P = game.m_aClients[1].m_RenderPos + vec2(0, -74);
        return {(P.x - W.m_TopLeft.x) * graphics.width / W.Width(), (P.y - W.m_TopLeft.y) * graphics.height / W.Height()};
    }
    void RenderBlacklistSkulls();
};
@SKULL_METHOD@
const char *Localize(const char *pText) { return std::string(pText) == "Friends" ? "localized-friends" : pText; }
const char *TCLocalize(const char *pText) { return Localize(pText); }
struct MenuFixture
{
    GraphicsStub graphics;
    TextStub text{&graphics};
    UiStub ui{&text};
    GameStub game;
    char s_aGlassPlayerIds[MAX_CLIENTS][5] = {};
    std::string headerIcon, headerLabel;
    ColorRGBA headerTint;
    bool friendSwitch = false;
    TextStub *TextRender() { return &text; }
    UiStub *Ui() { return &ui; }
    GameStub *GameClient() { return &game; }
    void Header()
    {
        @COLUMNS@
        headerIcon = aCols[2].m_pIcon; headerLabel = aCols[2].m_pLabel; headerTint = aCols[2].m_Tint;
    }
    void Row()
    {
        using TClientLiquidGlass::Px;
        constexpr int Index = 1;
        ui.friendId = &s_aGlassPlayerIds[Index][2];
        auto &CurrentClient = game.m_aClients[Index];
        CUIRect aSwitchCells[4];
        auto DoPlayerSwitch = [&](const void *pId, const CUIRect &, bool, bool, const ColorRGBA &, const char *) {
            if(pId == ui.friendId) { friendSwitch = true; return ui.click; }
            return false;
        };
        @FRIEND_ROW@
    }
};
void Projection()
{
    for(const auto Center : {vec2(0, 0), vec2(1400, -900), vec2(-4000, 2200)})
        for(const float Zoom : {0.5f, 0.75f, 1.0f, 1.8f, 3.0f})
            for(const int Width : {1280, 1920, 2560})
            {
                CPlayerStatus S;
                S.graphics.width = Width;
                S.game.m_Camera = {Center, Zoom};
                S.Activate();
                S.RenderBlacklistSkulls();
                Require(S.graphics.circles.size() == 2 && S.text.skulls.size() == 1, "expected one skull and two concentric discs");
                Require(Same(S.graphics.circles[0], S.text.skulls[0]) && Same(S.graphics.circles[1], S.text.skulls[0]), "circle/glyph centers diverge under camera/zoom projection");
            }
}
void Anchor()
{
    for(const int Names : {0, 1})
        for(const int Offset : {0, 40, 120})
            for(const float Height : {0.0f, 12.0f, 80.0f})
                for(const bool Settings : {false, true})
                    for(const int Gear : {0, 1})
                    {
                        CPlayerStatus S;
                        g_Config.m_ClNamePlates = Names; g_Config.m_ClNamePlatesOffset = Offset; g_Config.m_TcShowSettingsGear = Gear;
                        S.settings = Settings; S.game.m_NamePlates.height = Height;
                        S.Activate(); S.RenderBlacklistSkulls();
                        Require(S.text.skulls.size() == 1 && Same(S.text.skulls[0], S.ExpectedCenter()), "skull does not keep fixed -74 world-unit head offset");
                        Require(S.game.m_NamePlates.calls == 0 && S.settingsCalls == 0, "skull still queries dynamic nameplate/settings state");
                    }
}
void Restore()
{
    CPlayerStatus S;
    S.graphics.screen = {30, 20, 430, 320};
    S.text.color = {0.2f, 0.4f, 0.7f, 0.6f};
    S.text.flags = 9;
    const auto Rect = S.graphics.screen;
    const auto Color = S.text.color;
    const auto Outline = S.text.outline;
    S.Activate(); S.RenderBlacklistSkulls();
    Require(Same(Rect, S.graphics.screen), "screen projection leaked");
    Require(Same(Color, S.text.color), "incoming text color was not restored");
    Require(S.text.font == EFontPreset::DEFAULT_FONT && S.text.flags == 9 && Same(Outline, S.text.outline), "font/flags/outline leaked");
    Require(Same(S.graphics.color, ColorRGBA()) && !S.graphics.drawing, "quad tint/batch leaked");
}
void FastPaths()
{
    for(int Mode = 0; Mode < 6; ++Mode)
    {
        CPlayerStatus S;
        S.Activate();
        if(Mode == 0) S.game.m_GameConsole.active = true;
        if(Mode == 1) S.game.foes.count = 0;
        if(Mode == 2) S.info[1].m_Local = true;
        if(Mode == 3) S.game.m_Snap.m_aCharacters[1].m_Active = false;
        if(Mode == 4) S.game.m_aClients[1].m_Foe = false;
        if(Mode == 5) S.game.m_Snap.m_apPlayerInfos[1] = nullptr;
        S.RenderBlacklistSkulls();
        Require(S.graphics.maps == 0 && S.text.skulls.empty() && S.graphics.circles.empty(), "empty/local/inactive fast path emits rendering work");
    }
}
void Batching()
{
    CPlayerStatus S;
    S.Activate(); S.Activate(2); S.Activate(3);
    S.game.m_aClients[3].m_RenderPos = {99999, 99999};
    S.RenderBlacklistSkulls();
    Require(S.text.skulls.size() == 2 && S.graphics.circles.size() == 4, "offscreen skull not culled");
    Require(S.graphics.maps == 3 && S.text.widths <= 1, "visible skulls need one world/pixel/restore sequence and at most one width measurement");
}
void Header()
{
    MenuFixture M; M.Header();
    Require(M.headerIcon == FontIcon::HEART, "friend header lost heart");
    Require(M.headerLabel == "localized-friends", "friend header uses untranslated singular Friend key");
    Require(M.headerTint.r > 0.9f && M.headerTint.g < 0.4f && M.headerTint.b < 0.4f, "friend header is not red");
}
void FriendRow()
{
    for(const bool Friend : {false, true})
        for(const bool Click : {false, true})
            for(const bool Hot : {false, true})
                for(const bool Pressed : {false, true})
                {
                    MenuFixture M;
                    auto &C = M.game.m_aClients[1];
                    C.m_Friend = Friend;
                    M.ui.click = Click; M.ui.hot = Hot; M.ui.pressed = Pressed;
                    M.Row();
                    Require(!M.friendSwitch && M.ui.icon == FontIcon::HEART, "friend control is a switch, not a heart button");
                    const auto Tint = M.ui.tint;
                    Require(Friend ? Tint.r > 0.9f && Tint.g < 0.4f && Tint.b < 0.4f : Near(Tint.r, Tint.g) && Near(Tint.g, Tint.b), "friend heart must be red when selected, grey otherwise");
                    Require(M.ui.calls == 1 && C.m_Friend == (Friend != Click), "friend toggle event/state changed");
                    Require(M.game.friends.adds == int(Click && !Friend) && M.game.friends.removes == int(Click && Friend), "friend add/remove direction changed");
                    Require(M.game.refreshes == int(Click), "server browser refresh changed");
                    if(Click) Require(M.game.friends.name == "player" && M.game.friends.clan == "clan", "friend identity changed");
                    Require(M.game.foes.adds == 0 && M.game.foes.removes == 0 && C.m_ChatIgnore == 0 && C.m_EmoticonIgnore == 0, "unrelated player state changed");
                    Require(M.game.m_Tooltips.label == (Friend ? "Remove friend" : "Add friend"), "heart tooltip missing/wrong");
                    Require(M.text.font == EFontPreset::DEFAULT_FONT && M.text.flags == 0 && Same(M.text.color, M.text.DefaultTextColor()), "friend icon rendering state leaked");
                }
}
int main(int argc, char **argv)
{
    try
    {
        Require(argc == 2, "select one fixture case");
        const std::string Case = argv[1];
        if(Case == "projection") Projection();
        else if(Case == "anchor") Anchor();
        else if(Case == "restore") Restore();
        else if(Case == "fastpaths") FastPaths();
        else if(Case == "batching") Batching();
        else if(Case == "header") Header();
        else if(Case == "friend") FriendRow();
        else throw std::runtime_error("unknown case");
        std::printf("PASS %s\n", argv[1]);
        return 0;
    }
    catch(const std::exception &E) { std::fprintf(stderr, "%s\n", E.what()); return 1; }
}
'''


class PlayerStatusUiTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.name != "nt":
            raise RuntimeError("This fixture requires the existing Windows MSVC toolchain")
        tools = Path("C:/VS2026/BuildTools/VC/Tools/MSVC")
        version = lambda p: tuple(map(int, p.name.split(".")))
        msvc = max(tools.iterdir(), key=version)
        kits = Path("C:/Program Files (x86)/Windows Kits/10")
        sdk = max((kits / "Include").glob("10.*"), key=version).name
        compiler = msvc / "bin/Hostx64/x64/cl.exe"
        env = os.environ.copy()
        env["INCLUDE"] = os.pathsep.join(map(str, [msvc / "include", kits / "Include" / sdk / "ucrt", kits / "Include" / sdk / "shared", kits / "Include" / sdk / "um"]))
        env["LIB"] = os.pathsep.join(map(str, [msvc / "lib/x64", kits / "Lib" / sdk / "ucrt/x64", kits / "Lib" / sdk / "um/x64"]))
        env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
        cls.flags = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
        cls.temp = tempfile.TemporaryDirectory(prefix="tclient-player-status-ui-")
        cls.addClassCleanup(cls.temp.cleanup)
        cls.work = Path(cls.temp.name)
        cpp = cls.work / "fixture.cpp"
        cls.exe = cls.work / "fixture.exe"
        cpp.write_text(fixture_source(), encoding="utf-8")
        result = subprocess.run([str(compiler), "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/Od", "/MP1", str(cpp), "/Fe:" + str(cls.exe)], cwd=cls.work, env=env,
                                capture_output=True, text=True, errors="replace", creationflags=cls.flags, timeout=60)
        if result.returncode:
            raise RuntimeError("Fixture compilation failed:\n" + result.stdout + result.stderr)

    def check_case(self, case):
        result = subprocess.run([str(self.exe), case], cwd=self.work, capture_output=True, text=True, errors="replace", creationflags=self.flags, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("PASS " + case, result.stdout)

    def test_camera_zoom_projection(self):
        self.check_case("projection")

    def test_fixed_anchor(self):
        self.check_case("anchor")

    def test_render_state_restored(self):
        self.check_case("restore")

    def test_empty_and_ineligible_fast_paths(self):
        self.check_case("fastpaths")

    def test_visible_skulls_share_projection_and_width(self):
        self.check_case("batching")

    def test_localized_red_friend_header(self):
        self.check_case("header")
        for locale in ("simplified_chinese", "traditional_chinese"):
            with self.subTest(locale=locale):
                lines = (ROOT / f"data/languages/{locale}.txt").read_text(encoding="utf-8-sig").splitlines()
                self.assertEqual(lines[lines.index("Friends") + 1], "== 好友")

    def test_friend_heart_states_and_clicks(self):
        self.check_case("friend")


if __name__ == "__main__":
    unittest.main()
