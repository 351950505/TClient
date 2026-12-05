#!/usr/bin/env python3
"""Generate a deterministic fixture from the current CGameClient function bodies."""
import argparse
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
FUNCTIONS = (
    "FastInputMode", "FastInputActive", "GetFastInputPredictionTicks",
    "GetFastInputOtherTicks", "IsFastInputLocal", "IsSnapshotInputMode",
    "SnapshotInputMaxTick", "SnapshotTryGetPredPos", "ApplyFastInputOffset",
    "ReadFastInputPos", "TcNovaPilotTickOffset", "TcNovaPilotSamplePos",
    "TcTaterPlusSamplePos", "TcCloudPlusSamplePos", "GetFastInputPos", "GetFreezePos",
    "GetSmoothPos", "TcTaterPlusUpdateDiagState", "UpdateRenderedCharacters",
)


def extract_function(source: str, name: str) -> str:
    pattern = re.compile(r"(?:bool|int|float|void|vec2) CGameClient::" + re.escape(name) + r"\([^\n]*\n\{")
    match = pattern.search(source)
    if not match:
        raise ValueError(f"找不到生产函数：{name}")
    begin = match.start()
    opening = source.index("{", begin)
    depth = 1
    end = opening + 1
    while depth and end < len(source):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
        end += 1
    if depth:
        raise ValueError(f"生产函数花括号不匹配：{name}")
    return source[begin:end]


def generate_fixture(output: Path) -> None:
    source = (ROOT / "src/game/client/gameclient.cpp").read_text(encoding="utf-8")
    bodies = [extract_function(source, name) for name in FUNCTIONS]
    fixture_template = (ROOT / "tclient_scripts/input_pipeline_fixture.cpp.in").read_text(encoding="utf-8")
    unique_fields = dict.fromkeys(re.findall(r"g_Config\.m_(\w+)", "\n".join(bodies) + "\n" + fixture_template))
    config_source = (ROOT / "src/engine/shared/config_variables_tclient.h").read_text(encoding="utf-8")
    config_types = {
        "m_" + match.group(2): "float" if match.group(1) == "FLOAT" else "int"
        for match in re.finditer(r"MACRO_CONFIG_(INT|FLOAT)\(\s*(\w+)", config_source)
    }
    fields = "\n".join(f"\t{config_types.get('m_' + name, 'int')} m_{name} = 0;" for name in unique_fields)
    declarations = []
    for body in bodies:
        declaration = body[:body.index("\n{")].replace("CGameClient::", "")
        declaration = declaration.replace("int InterpolationMode) const", "int InterpolationMode = 0) const")
        declarations.append(declaration + ";")

    fixture = fixture_template.replace("@CONFIG_FIELDS@", fields)
    fixture = fixture.replace("@METHOD_DECLARATIONS@", "\n".join(declarations))
    fixture = fixture.replace("@METHOD_BODIES@", "\n".join(bodies))
    if "@CONFIG_FIELDS@" in fixture or "@METHOD_DECLARATIONS@" in fixture or "@METHOD_BODIES@" in fixture:
        raise ValueError("夹具模板占位符未全部替换")

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(fixture, encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate", type=Path, required=True)
    generate_fixture(parser.parse_args().generate)
