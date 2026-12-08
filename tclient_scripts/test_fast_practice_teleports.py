#!/usr/bin/env python3
"""Execute extracted production character teleport/tile methods, not a complete world."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tclient_scripts"))
from test_fast_practice_runtime import compiler_environment, extract_function
from verify_tclient import run_command

SOURCE = ROOT / "src/game/client/prediction/entities/character.cpp"
WORLD_SOURCE = ROOT / "src/game/client/prediction/gameworld.cpp"
WORLD_HEADER = ROOT / "src/game/client/prediction/gameworld.h"
TEMPLATE = ROOT / "tclient_scripts/fast_practice_teleports_fixture.cpp.in"
LIMITATIONS = (
    "Actual DDRacePostCoreTick, HandleTiles, ReleaseHook, ResetHook, ResetPickups (when present), "
    "CGameWorld::ReleaseHooked and world-config declaration extracted verbatim; "
    "production CWorldCore::RandomOr0 from gamecore.h, with a controlled PRNG source. "
    "Fixture-only character core, one-row map sweep, map lookup, team/switch state, "
    "skippable-tile callback and world entity traversal. "
    "Not a complete physics world, collision-scope/RAII proof, snapshot integration, "
    "spawn-controller fallback, protocol, renderer or client test."
)


def generate_fixture(output: Path) -> dict:
    inputs = {path: path.read_bytes() for path in (SOURCE, WORLD_SOURCE, WORLD_HEADER, TEMPLATE)}
    source = inputs[SOURCE].decode("utf-8")
    methods = {name: extract_function(source, "CCharacter::" + name, member=False)
               for name in ("DDRacePostCoreTick", "HandleTiles", "ReleaseHook", "ResetHook")}
    # The baseline predates ResetPickups. Nothing substitutes its behavior in RED.
    if re.search(r"void\s+CCharacter::ResetPickups\s*\(", source):
        methods["ResetPickups"] = extract_function(source, "CCharacter::ResetPickups", member=False)
    methods["ReleaseHooked"] = extract_function(inputs[WORLD_SOURCE].decode("utf-8"),
                                               "CGameWorld::ReleaseHooked", member=False)
    config_match = re.search(r"// for client side prediction\s*(struct\s*\{[^{}]*\}\s*m_WorldConfig;)",
                             inputs[WORLD_HEADER].decode("utf-8"))
    if not config_match:
        raise ValueError("expected production world-config declaration")
    template = inputs[TEMPLATE].decode("utf-8")
    handle_tiles_declaration = methods["HandleTiles"].split("{", 1)[0].strip().replace("CCharacter::", "", 1) + ";"
    for token, value in (("@WORLD_CONFIG@", config_match.group(1)),
                         ("@HANDLE_TILES_DECLARATION@", handle_tiles_declaration),
                         ("@PRODUCTION_METHODS@", "\n\n".join(methods.values()))):
        if template.count(token) != 1:
            raise ValueError("expected one fixture placeholder: " + token)
        template = template.replace(token, value)
    with output.open("x", encoding="utf-8") as stream:
        stream.write(template)
    return {"sources": {str(path): hashlib.sha256(data).hexdigest() for path, data in inputs.items()},
            "methods": {name: hashlib.sha256(body.encode("utf-8")).hexdigest()
                        for name, body in methods.items()},
            "fixture_sha256": hashlib.sha256(output.read_bytes()).hexdigest()}


def run_fixture(build_dir: Path, work: Path, case: str = "all") -> int:
    report = {"status": "BLOCKED", "case": case, "tests": 0, "assertions": 0, "failures": None,
              "limitations": LIMITATIONS, "build_dir": str(build_dir), "evidence": str(work),
              "execution": "run_command: CREATE_NO_WINDOW, BelowNormal, WindowsJob; /MP1"}
    print("evidence=" + str(work), flush=True)
    try:
        if not (sys.flags.isolated and sys.flags.dont_write_bytecode and sys.flags.utf8_mode):
            raise RuntimeError("launch with python -I -B -X utf8")
        compiler, env = compiler_environment(build_dir)
        cpp, exe = work / "teleports_fixture.cpp", work / "teleports_fixture.exe"
        report["extraction"] = generate_fixture(cpp)
        command = [str(compiler), "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/MP1", "/Od",
                   "/I" + str(ROOT / "src"), "/I" + str(build_dir / "src"), str(cpp), "/Fe:" + str(exe)]
        report["compile_command"] = command
        built = run_command(command, work, work / "compile.log", timeout=90, env=env, allow_msvc_vctip=True)
        report["compile"] = built
        report["status"] = built["status"]
        if built["status"] != "PASS":
            print((work / "compile.log").read_text(encoding="utf-8", errors="replace"))
            return 2
        report["executable_sha256"] = hashlib.sha256(exe.read_bytes()).hexdigest()
        report["runtime"] = run_command([str(exe), case], work, work / "runtime.log", timeout=30, env=env)
        output = (work / "runtime.log").read_text(encoding="utf-8", errors="replace")
        print(output, end="")
        counts = re.search(r"^tests=(\d+) assertions=(\d+) failures=(\d+)$", output, re.MULTILINE)
        if counts:
            report.update(zip(("tests", "assertions", "failures"), map(int, counts.groups())))
        report["status"] = report["runtime"]["status"]
        if not counts or not report["tests"] or not report["assertions"] or report["failures"]:
            report["status"] = "FAIL"
            report["reason"] = "missing, empty or failing runtime assertions"
        changed = [path for path, digest in report["extraction"]["sources"].items()
                   if hashlib.sha256(Path(path).read_bytes()).hexdigest() != digest]
        report["changed_during_run"] = changed
        if changed:
            report.update(status="BLOCKED", reason="fixture input changed during run")
        return 0 if report["status"] == "PASS" else 1
    except (OSError, RuntimeError, ValueError) as error:
        report.update(status="BLOCKED", reason=str(error))
        print("BLOCKED: " + str(error))
        return 2
    finally:
        with (work / "report.json").open("x", encoding="utf-8") as stream:
            json.dump(report, stream, ensure_ascii=False, indent=2)
            stream.write("\n")
        print("LIMIT: " + LIMITATIONS)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    parser.add_argument("--case", choices=("all", "normal", "evil", "checkpoint", "compat", "gates", "sweep"), default="all")
    args = parser.parse_args()
    work = args.output_dir or Path(tempfile.mkdtemp(prefix="tclient-practice-teleports-"))
    if args.output_dir:
        work.mkdir(parents=True, exist_ok=False)
    return run_fixture(args.build_dir.resolve(), work.resolve(), args.case)


if __name__ == "__main__":
    sys.exit(main())
