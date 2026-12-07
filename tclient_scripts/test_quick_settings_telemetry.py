#!/usr/bin/env python3
"""Execute the production quick-settings rows with recorded toggle clicks.

Reuses test_player_status_ui's hidden, BelowNormal, /MP1 compiler/runner.
Only an isolated source fixture is compiled; no client or real config is opened.
The seam returns clicks at DoQuickToggleRow; it does not test mouse/GPU behavior.
"""
import importlib.util
from pathlib import Path
import re
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location(
    "quick_settings_fixture_tools", Path(__file__).with_name("test_player_status_ui.py"))
_tools = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_tools)


def fixture_source():
    menus = (ROOT / "src/game/client/components/menus_settings.cpp").read_text(encoding="utf-8")
    rows = _tools.extract_block(menus, "if(s_IngameQuickSubTab == 0)")
    fields = sorted(set(re.findall(r"g_Config\.m_(\w+)", rows)))
    target_fields = {"ClShowhudPlayerPosition", "ClShowhudPlayerSpeed"}
    config = (ROOT / "src/engine/shared/config_variables.h").read_text(encoding="utf-8")
    defaults = [line for line in config.splitlines()
                if any(line.startswith("MACRO_CONFIG_INT(" + name + ",") for name in target_fields)]
    if len(defaults) != 2:
        raise ValueError("Expected the two existing position/speed configuration declarations")
    others = [name for name in fields if name not in target_fields]
    return (FIXTURE.replace("@DEFAULT_DECLARATIONS@", "\n".join(defaults))
            .replace("@OTHER_FIELDS@", "\n".join("int m_" + name + " = 0;" for name in others))
            .replace("@UNRELATED_CHECKS@", "\n".join(
                'Require(g_Config.m_' + name + ' == Before.m_' + name + ', "unrelated setting changed: ' + name + '");'
                for name in others))
            .replace("@QUICK_ROWS@", rows))


FIXTURE = r'''
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

void Require(bool Value, const char *pMessage) { if(!Value) throw std::runtime_error(pMessage); }
struct Config
{
#define MACRO_CONFIG_INT(Name, Script, Default, Min, Max, Flags, Description) int m_##Name = Default;
    @DEFAULT_DECLARATIONS@
#undef MACRO_CONFIG_INT
    @OTHER_FIELDS@
} g_Config;
void UnrelatedUnchanged(const Config &Before)
{
    @UNRELATED_CHECKS@
}
struct CButtonContainer {};
struct CUIRect { int group = -1; float remaining = 0; };
const char *Localize(const char *pText) { return pText; }
const char *TCLocalize(const char *pText) { return pText; }
constexpr const char *POSITION = "Show player position", *SPEED = "Show player speed";
struct Row { int group; const void *id; std::string title; int state; bool separator; };
struct Fixture
{
    std::string click;
    std::vector<Row> rows;
    float rightHeight = 0;
    void Render()
    {
        rows.clear();
        constexpr int s_IngameQuickSubTab = 0;
        constexpr float ToggleRowH = 43;
        CUIRect LeftCol{0}, RightCol{1};
        auto BeginQuickGroup = [&](CUIRect &Col, const char *, float Height, CUIRect &Card) {
            Card = {Col.group, Height};
            if(Col.group == 1) rightHeight = Height;
        };
        auto DoQuickToggleRow = [&](CUIRect &Card, const void *pId, const char *pTitle, const char *, int State, bool Separator) {
            Card.remaining -= ToggleRowH;
            Require(Card.remaining >= 0, "quick rows overflow allocated card height");
            rows.push_back({Card.group, pId, pTitle, State, Separator});
            // The old combined row responds to either telemetry intent. This
            // reaches its actual two-variable assignment during the red run.
            return click == pTitle || (!click.empty() && std::string(pTitle) == "Position & speed");
        };
        @QUICK_ROWS@
    }
    const Row &Find(const char *pTitle) const
    {
        for(const auto &R : rows) if(R.title == pTitle) return R;
        throw std::runtime_error(std::string("independent quick-setting row missing: ") + pTitle);
    }
};
void SetChoices(int Position, int Speed)
{
    g_Config = {};
    g_Config.m_ClShowhudPlayerPosition = Position;
    g_Config.m_ClShowhudPlayerSpeed = Speed;
}
void Defaults()
{
    Config Default;
    Require(Default.m_ClShowhudPlayerPosition == 0 && Default.m_ClShowhudPlayerSpeed == 0,
        "existing defaults must stay off");
}
void Passive()
{
    for(int P = 0; P <= 1; ++P)
        for(int S = 0; S <= 1; ++S)
        {
            SetChoices(P, S);
            const Config Before = g_Config;
            Fixture F;
            for(int Frame = 0; Frame < 3; ++Frame) F.Render();
            Require(g_Config.m_ClShowhudPlayerPosition == P && g_Config.m_ClShowhudPlayerSpeed == S,
                "opening/rendering quick settings rewrites saved choices");
            UnrelatedUnchanged(Before);
        }
}
void Click(const char *pTarget)
{
    const bool IsPosition = std::string(pTarget) == POSITION;
    for(int P = 0; P <= 1; ++P)
        for(int S = 0; S <= 1; ++S)
        {
            SetChoices(P, S);
            const Config Before = g_Config;
            Fixture F; F.click = pTarget;
            F.Render();
            Require(g_Config.m_ClShowhudPlayerPosition == (IsPosition ? !P : P),
                IsPosition ? "position click did not toggle position" : "speed click changed position");
            Require(g_Config.m_ClShowhudPlayerSpeed == (IsPosition ? S : !S),
                IsPosition ? "position click changed speed" : "speed click did not toggle speed");
            UnrelatedUnchanged(Before);
            F.click.clear(); F.Render();
            Require(F.Find(POSITION).state == g_Config.m_ClShowhudPlayerPosition &&
                    F.Find(SPEED).state == g_Config.m_ClShowhudPlayerSpeed, "displayed states do not follow independent values");
            F.click = pTarget; F.Render();
            Require(g_Config.m_ClShowhudPlayerPosition == P && g_Config.m_ClShowhudPlayerSpeed == S,
                "second click does not restore only the selected choice");
            UnrelatedUnchanged(Before);
        }
}
void IndependentRows()
{
    for(int P = 0; P <= 1; ++P)
        for(int S = 0; S <= 1; ++S)
        {
            SetChoices(P, S);
            Fixture F; F.Render();
            Require(F.Find(POSITION).state == P && F.Find(SPEED).state == S, "independent row state is incorrect");
            std::set<const void *> Ids;
            for(const auto &R : F.rows) Require(Ids.insert(R.id).second, "quick-setting button ID collision");
            const auto PositionId = F.Find(POSITION).id, SpeedId = F.Find(SPEED).id;
            F.Render();
            Require(PositionId == F.Find(POSITION).id && SpeedId == F.Find(SPEED).id, "button IDs are not stable across frames");
        }
}
void Layout()
{
    Fixture F; F.Render();
    int RightRows = 0;
    for(const auto &R : F.rows) if(R.group == 1) ++RightRows;
    Require(RightRows == 10 && F.rightHeight == RightRows * 43.0f, "right card must allocate ten independent rows");
    Require(F.rows.back().title == "Score display" && !F.rows.back().separator, "last row/separator changed");
}
int main(int argc, char **argv)
{
    try
    {
        Require(argc == 2, "select one fixture case");
        const std::string Case = argv[1];
        if(Case == "defaults") Defaults();
        else if(Case == "passive") Passive();
        else if(Case == "position") Click(POSITION);
        else if(Case == "speed") Click(SPEED);
        else if(Case == "rows") IndependentRows();
        else if(Case == "layout") Layout();
        else throw std::runtime_error("unknown case");
        std::printf("PASS %s\n", argv[1]);
        return 0;
    }
    catch(const std::exception &E) { std::fprintf(stderr, "%s\n", E.what()); return 1; }
}
'''


class QuickSettingsTelemetryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with patch.object(_tools, "fixture_source", fixture_source):
            _tools.PlayerStatusUiTest.setUpClass.__func__(cls)

    check_case = _tools.PlayerStatusUiTest.check_case

    def test_existing_defaults_stay_off(self):
        self.check_case("defaults")

    def test_opening_preserves_all_four_saved_choices(self):
        self.check_case("passive")

    def test_position_click_only_changes_position(self):
        self.check_case("position")

    def test_speed_click_only_changes_speed(self):
        self.check_case("speed")

    def test_independent_state_labels_and_stable_button_ids(self):
        self.check_case("rows")
        for locale in ("simplified_chinese", "traditional_chinese"):
            lines = (ROOT / f"data/languages/{locale}.txt").read_text(encoding="utf-8-sig").splitlines()
            for label in ("Show player position", "Show player speed"):
                with self.subTest(locale=locale, label=label):
                    self.assertGreater(len(lines[lines.index(label) + 1].removeprefix("== ").strip()), 0)

    def test_right_card_has_space_for_ten_rows(self):
        self.check_case("layout")


if __name__ == "__main__":
    unittest.main()
