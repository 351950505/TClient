#!/usr/bin/env python3
"""Guard the generated settings search index against settings-label drift."""
import importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GENERATOR = ROOT / "scripts/generate_settings_search_index.py"
SPEC = importlib.util.spec_from_file_location("settings_search_index_generator", GENERATOR)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

ENTRIES = MODULE.collect_entries()
INDEX = MODULE.render_header(ENTRIES)
CHECKED_IN = MODULE.OUTPUT.read_text(encoding="utf-8") if MODULE.OUTPUT.exists() else ""
assert CHECKED_IN == INDEX, "settings search index is stale; run scripts/generate_settings_search_index.py"
assert len(ENTRIES) > 300, f"settings search index is unexpectedly small: {len(ENTRIES)}"
for subtab, label in enumerate(("Show ingame HUD", "Chat font size", "Name plates offset", "Hook collision line opacity", "Show kill messages", "Set all to Rifle")):
    routes = [entry[1] for entry in ENTRIES if entry[0] == 4 and entry[2] == label]
    assert routes == [subtab], f"{label}: expected appearance tab {subtab}, found {routes}"
assert (1, -1, "Dynamic Camera", "", "ANY") in ENTRIES
assert (10, 1, "Bind Wheel", "", "ANY") in ENTRIES
assert (13, 1, "Modern Guns", "", "ANY") in ENTRIES
assert not any(page == 4 and subtab == -1 for page, subtab, *_ in ENTRIES), "unrouted appearance label"
assert [(subtab, key) for page, subtab, key, *_ in ENTRIES if page == 9 and key in ("Other", "Extras")] == [(5, "Extras")]
for protocol, expected in (("LEGACY", {("Custom colors", -1)}), ("SIXUP", {("Basic", 2), ("Custom", 3), ("Save", 3), ("Delete", 2), ("Custom colors", 3)})):
    keys = {"Basic", "Custom", "Save", "Delete", "Custom colors"}
    assert {(key, subtab) for page, subtab, key, _, scope in ENTRIES if page == 3 and key in keys and scope in ("ANY", protocol)} == expected
for page, key in ((2, "Name"), (2, "Clan"), (5, "Jump"), (5, "Hook"), (6, "V-Sync"), (8, "Default zoom")):
    assert (page, -1, key, "", "ANY") in ENTRIES, f"visible setting missing from search: {key}"
assert not any(entry[2] == "Censor profanity" for entry in ENTRIES), "commented-out control must not be indexed"
print(f"settings search index verified ({len(ENTRIES)} entries)")
