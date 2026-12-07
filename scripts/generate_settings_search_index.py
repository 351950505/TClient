#!/usr/bin/env python3
"""Generate the searchable settings label index from page control labels."""
import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "src/game/client/components/tclient/settings_search_index.h"
PAGE_FILES = {
    0: ["src/game/client/components/menus_settings_language.cpp"],
    1: ["src/game/client/components/menus_settings_general.cpp"],
    2: ["src/game/client/components/menus_settings_player.cpp"],
    3: ["src/game/client/components/menus_settings_tee.cpp", "src/game/client/components/menus_settings_tee7.cpp"],
    4: ["src/game/client/components/menus_settings_appearance.cpp"],
    5: ["src/game/client/components/menus_settings_controls.cpp"],
    6: ["src/game/client/components/menus_settings_graphics.cpp"],
    7: ["src/game/client/components/menus_settings_sound.cpp"],
    8: ["src/game/client/components/menus_settings_ddnet.cpp"],
    9: ["src/game/client/components/menus_settings_assets.cpp"],
    14: ["src/game/client/components/menus_settings_credits.cpp"],
}
TC_SUBTABS = {
    "RenderSettingsTClientSettings": (10, 0),
    "RenderSettingsTClientBindWheel": (10, 1),
    "RenderSettingsTClientWarList": (10, 2),
    "RenderSettingsTClientChatBinds": (10, 3),
    "RenderSettingsTClientPing": (10, 4),
    "RenderSettingsTClientInfo": (10, 5),
    "RenderSettingsTClientStatusBar": (10, 6),
    "RenderSettingsTClientAssets": (10, 7),
    "RenderSettingsTClientGradient": (10, 8),
    "RenderSettingsTClientModern": (13, 1),
    "RenderSettingsTClientGetAssets": (13, 2),
    "RenderSettingsMe": (13, 0),
}
TC_SIMPLE_PAGES = {
    "RenderSettingsTClientProfiles": 11,
    "RenderSettingsTClientConfigs": 12,
}
SUBTAB_LABELS = {
    (2, 0): "Player", (2, 1): "Dummy",
    (3, 0): "Player", (3, 1): "Dummy",
    (10, 0): "Settings", (10, 1): "Bind Wheel", (10, 2): "War List", (10, 3): "Chat Binds", (10, 4): "Ping", (10, 5): "Info", (10, 6): "Statusbar", (10, 7): "Assets", (10, 8): "Gradient",
    (13, 0): "Settings", (13, 1): "Visuals", (13, 2): "Get assets",
}
CALL = re.compile(r'\b(Localize|TCLocalize|Localizable|TCLocalizable)\(\s*"((?:[^"\\]|\\.)*)"\s*(?:,\s*"((?:[^"\\]|\\.)*)"\s*)?\)')
FUNC = re.compile(r"^void CMenus::(RenderSettings\w+)\(", re.M)
CONTROL_LABEL_ARGUMENT = {
    "DoButton_CheckBox": 2,
    "DoButton_CheckBox_Common": 2,
    "DoButton_CheckBox_Number": 2,
    "DoButton_CheckBoxAutoVMarginAndSet": 2,
    "DoLine_KeyReader": 4,
    "DoLine_RadioMenu": 2,
    "DoButton_Menu": 2,
    "DoSliderFloat": 4,
    "DoLine_ColorPicker": 6,
    "DoLabel": 2,
    "DoLabel_AutoLineSize": 1,
    "DoSliderWithScaledValue": 4,
    "DoSliderWithTenthsValue": 4,
    "DoSliderWithDividedValue": 4,
    "DoScrollbarOption": 4,
    "DoEditBoxWithLabel": 3,
}


def _skip_string(text, pos):
    quote = text[pos]
    pos += 1
    while pos < len(text):
        if text[pos] == "\\":
            pos += 2
        elif text[pos] == quote:
            return pos + 1
        else:
            pos += 1
    return pos


def _matching_paren(text, open_pos):
    depth = 1
    pos = open_pos + 1
    while pos < len(text) and depth:
        if text.startswith("//", pos):
            end = text.find("\n", pos)
            pos = len(text) if end < 0 else end + 1
        elif text.startswith("/*", pos):
            end = text.find("*/", pos + 2)
            pos = len(text) if end < 0 else end + 2
        elif text[pos] in ('"', "'"):
            pos = _skip_string(text, pos)
        elif text[pos] == "(":
            depth += 1
            pos += 1
        elif text[pos] == ")":
            depth -= 1
            pos += 1
        else:
            pos += 1
    return pos - 1 if depth == 0 else -1


def _split_arguments(text):
    args, start, depth, pos = [], 0, 0, 0
    while pos < len(text):
        if text.startswith("//", pos):
            end = text.find("\n", pos)
            pos = len(text) if end < 0 else end + 1
        elif text.startswith("/*", pos):
            end = text.find("*/", pos + 2)
            pos = len(text) if end < 0 else end + 2
        elif text[pos] in ('"', "'"):
            pos = _skip_string(text, pos)
        elif text[pos] in "([{":
            depth += 1
            pos += 1
        elif text[pos] in ")]}":
            depth -= 1
            pos += 1
        elif text[pos] == "," and depth == 0:
            args.append(text[start:pos])
            start = pos + 1
            pos += 1
        else:
            pos += 1
    args.append(text[start:])
    return args


def _calls(text):
    pos = 0
    while pos < len(text):
        if text.startswith("//", pos):
            end = text.find("\n", pos)
            pos = len(text) if end < 0 else end + 1
            continue
        if text.startswith("/*", pos):
            end = text.find("*/", pos + 2)
            pos = len(text) if end < 0 else end + 2
            continue
        if text[pos] in ('"', "'"):
            pos = _skip_string(text, pos)
            continue
        if not (text[pos].isalpha() or text[pos] == "_"):
            pos += 1
            continue

        name_start = pos
        pos += 1
        while pos < len(text) and (text[pos].isalnum() or text[pos] == "_"):
            pos += 1
        name = text[name_start:pos]
        while pos < len(text) and text[pos].isspace():
            pos += 1
        if pos >= len(text) or text[pos] != "(":
            continue

        open_pos = pos
        close_pos = _matching_paren(text, open_pos)
        if close_pos < 0:
            return
        yield name, _split_arguments(text[open_pos + 1:close_pos])
        # Continue inside arguments so nested Localize calls are also indexed.
        pos = open_pos + 1


def _add_literal_keys(entries, page, subtab, fragment):
    for match in CALL.finditer(fragment):
        entries.add((page, subtab, match.group(2), match.group(3) or ""))


def _add_control_keys(entries, page, subtab, fragment):
    formatted_labels = {}
    for name, args in _calls(fragment):
        if name == "str_format" and len(args) >= 4:
            # Resolve only buffers subsequently used as a visible control label.
            formatted_labels[args[0].strip()] = ", ".join(args[3:])
        elif page == 5 and name in ("Localizable", "TCLocalizable"):
            # Controls stores action labels in SBindOption records, not char* arrays.
            _add_literal_keys(entries, page, subtab, name + "(" + ", ".join(args) + ")")
        else:
            label_arg = CONTROL_LABEL_ARGUMENT.get(name)
            if label_arg and label_arg <= len(args):
                label = args[label_arg - 1].strip()
                _add_literal_keys(entries, page, subtab, formatted_labels.get(label, label))


LABEL_ARRAY = re.compile(r"(?:const|static)\s+char\s*\*\s*((?:ap|s_a)\w*)\s*\[[^]]*\]\s*=\s*\{(.*?)\};", re.S)


def page_entries(page, text):
    entries = set()

    def controls(fragment, subtab):
        _add_control_keys(entries, page, subtab, fragment)
        for array in LABEL_ARRAY.finditer(fragment):
            if page in (4, 9) and array[1] == "apTabNames":
                for tab, label in enumerate(CALL.finditer(array[2])):
                    entries.add((page, tab, label[2], label[3] or ""))
            else:
                _add_literal_keys(entries, page, subtab, array[2])

    if page == 4:
        tabs = dict(re.findall(r"\b(APPEARANCE_TAB_\w+)\s*=\s*(\d+)", text))
        # Each top-level branch renders one tab; nested blocks are indented further.
        branches = re.compile(r"^(?P<indent>[ \t]+)(?:else )?if\(m_SettingsAppearanceSubTab == (APPEARANCE_TAB_\w+)\)\s*\{(.*?)^(?P=indent)\}", re.M | re.S)
        start = 0
        for branch in branches.finditer(text):
            controls(text[start:branch.start()], -1)
            controls(branch[3], int(tabs[branch[2]]))
            start = branch.end()
        controls(text[start:], -1)
    else:
        controls(text, -1)
    return entries


def collect_entries():
    entries = set()
    tee_legacy, tee_sixup = set(), {(3, 2, "Basic", ""), (3, 3, "Custom", "")}
    for page, files in PAGE_FILES.items():
        for relative in files:
            text = (ROOT / relative).read_text(encoding="utf-8")
            labels = page_entries(page, text)
            if relative.endswith("menus_settings_tee7.cpp"):
                # The footer shows Delete in Basic, Save in Custom. Custom colors is in the part editor.
                routes = {"Basic": 2, "Custom": 3, "Delete": 2, "Save": 3, "Custom colors": 3}
                tee_sixup.update((page, routes.get(key, subtab), key, ctx) for page, subtab, key, ctx in labels)
            elif page == 3:
                tee_legacy.update(labels)
            else:
                entries.update(labels)

    source = ROOT / "src/game/client/components/tclient/menus_tclient.cpp"
    text = source.read_text(encoding="utf-8")
    functions = list(FUNC.finditer(text))
    for index, match in enumerate(functions):
        name = match.group(1)
        begin = match.start()
        end = functions[index + 1].start() if index + 1 < len(functions) else len(text)
        if name in TC_SUBTABS:
            page, subtab = TC_SUBTABS[name]
        elif name == "RenderSettingsTClient":
            page, subtab = 10, -1
        elif name in TC_SIMPLE_PAGES:
            page, subtab = TC_SIMPLE_PAGES[name], -1
        else:
            continue
        fragment = text[begin:end]
        _add_control_keys(entries, page, subtab, fragment)
        for array in re.finditer(r"(?:const|static)\s+char\s*\*\s*(?:ap|s_a)\w*\s*\[[^]]*\]\s*=\s*\{(.*?)\};", fragment, re.S):
            _add_literal_keys(entries, page, subtab, array.group(1))

    assets = ROOT / "src/game/client/components/tclient/menus_tclient_assets.cpp"
    _add_control_keys(entries, 10, 7, assets.read_text(encoding="utf-8"))

    for (page, subtab), label in SUBTAB_LABELS.items():
        entries.add((page, subtab, label, ""))

    entries.update(tee_legacy | tee_sixup)
    protocols = dict.fromkeys(tee_legacy - tee_sixup, "LEGACY")
    protocols.update(dict.fromkeys(tee_sixup - tee_legacy, "SIXUP"))
    return [(*entry, protocols.get(entry, "ANY")) for entry in sorted(entries)]


def cpp_string(value):
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def render_header(entries):
    lines = [
        "#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_SETTINGS_SEARCH_INDEX_H",
        "#define GAME_CLIENT_COMPONENTS_TCLIENT_SETTINGS_SEARCH_INDEX_H",
        "",
        "#include <cstddef>",
        "",
        "namespace TClientSettingsSearch",
        "{",
        "enum class EProtocol { ANY, LEGACY, SIXUP };",
        "",
        "struct SEntry",
        "{",
        "\tint m_Page;",
        "\tint m_SubTab;",
        "\tconst char *m_pKey;",
        "\tconst char *m_pContext;",
        "\tEProtocol m_Protocol = EProtocol::ANY;",
        "};",
        "",
        "inline constexpr SEntry ENTRIES[] = {",
    ]
    for page, subtab, key, context, protocol in entries:
        scope = "" if protocol == "ANY" else f", EProtocol::{protocol}"
        lines.append(f"\t{{{page}, {subtab}, {cpp_string(key)}, {cpp_string(context)}{scope}}},")
    lines.extend(["};", "", "inline constexpr size_t NUM_ENTRIES = sizeof(ENTRIES) / sizeof(ENTRIES[0]);", "}", "", "#endif", ""])
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="fail if the checked-in index is stale")
    args = parser.parse_args()
    expected = render_header(collect_entries())
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_text(encoding="utf-8") != expected:
            raise SystemExit("settings search index is stale; regenerate it")
        print("settings search index matches settings control labels")
        return
    OUTPUT.write_text(expected, encoding="utf-8", newline="\n")
    print(f"generated {OUTPUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
