#!/usr/bin/env python3
"""提取当前终点进度生产函数，生成不启动客户端的生命周期夹具。"""
import argparse
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
FUNCTIONS = (
    "OnUpdate", "OnStateChange", "OnMapLoad", "IsGoresGameMode",
    "IsMapProgressEnabled", "FailMapProgressForMap", "ResetMapProgress",
    "ResolveMapProgressViewSlot", "ResolveMapProgressClientId",
    "MapProgressRaceTimeStarted", "MapProgressSlot", "MapProgressClientId",
    "MapProgressEstimate", "HasMapProgress", "ScanMapProgressVisualLayers",
    "UpdateMapProgress",
)


def extract_function(source: str, owner: str, name: str) -> str:
    pattern = re.compile(r"(?:bool|int|void|TClientMapProgress::SEstimate) " +
                         re.escape(owner + "::" + name) + r"\([^\n]*\n\{")
    match = pattern.search(source)
    if not match:
        raise ValueError(f"找不到生产函数：{owner}::{name}")
    opening = source.index("{", match.start())
    depth = 1
    end = opening + 1
    while depth and end < len(source):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
        end += 1
    if depth:
        raise ValueError(f"生产函数花括号不匹配：{owner}::{name}")
    return source[match.start():end]


def generate_fixture(output: Path) -> None:
    source = (ROOT / "src/game/client/components/tclient/tclient.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/game/client/components/tclient/tclient.h").read_text(encoding="utf-8")
    game = (ROOT / "src/game/client/gameclient.cpp").read_text(encoding="utf-8")
    bodies = [extract_function(source, "CTClient", name) for name in FUNCTIONS]
    declarations = [body[:body.index("\n{")].replace("CTClient::", "") + ";" for body in bodies]
    fields = header[header.index("\tclass CMapProgressTarget"):header.index("\tvoid FailMapProgressForMap(")]
    slots = re.findall(r"\tstatic int MapProgress(?:View|Freeview)Slot\(\)[^\n]*", header)
    if len(slots) != 2:
        raise ValueError("找不到两个生产终点视角槽位")
    client_header = (ROOT / "src/engine/client.h").read_text(encoding="utf-8")
    state_start = client_header.index("enum EClientState")
    states = client_header[state_start:client_header.index("};", state_start) + 2]
    template = (ROOT / "tclient_scripts/map_progress_pipeline_fixture.cpp.in").read_text(encoding="utf-8")
    replacements = {
        "@CLIENT_STATES@": states,
        "@PROGRESS_FIELDS@": fields,
        "@PROGRESS_SLOTS@": "\n".join(slots),
        "@METHOD_DECLARATIONS@": "\n".join(declarations),
        "@METHOD_BODIES@": "\n".join(bodies),
        "@GAME_STATE_DISPATCH@": extract_function(game, "CGameClient", "OnStateChange"),
    }
    for key, value in replacements.items():
        template = template.replace(key, value)
    if re.search(r"@[A-Z_]+@", template):
        raise ValueError("夹具模板占位符未全部替换")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(template, encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate", type=Path, required=True)
    generate_fixture(parser.parse_args().generate)
