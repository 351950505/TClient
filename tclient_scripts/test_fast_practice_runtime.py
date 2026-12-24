#!/usr/bin/env python3
"""编译当前快速练习输入/生命周期生产方法夹具；不启动客户端、不联网、不修改配置。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tclient_scripts"))
from verify_tclient import read_cache, run_command


FUNCTIONS = (
    "CanEnable",
    "CurrentLocalPracticeId",
    "ResolvePracticeRoles",
    "OnNewSnapshot",
    "SyncFromPrediction",
    "Toggle",
    "Enable",
    "EnterLocalSpectate",
    "ExitLocalSpectate",
    "ExecutePracticeMetaCommand",
    "ExecutePracticeSpectateCommand",
    "ExecutePracticeCommand",
    "ExecutePracticeTeleportCommand",
    "ParseCoordinateToken",
    "FindClientByName",
    "ConsumeKillCommand",
    "ConsumeSwitchTeam",
    "ConsumeSpectate",
    "ConsumeSpectateExit",
    "PrepareInputForSend",
    "StoreInput",
    "GetStoredInput",
    "BuildLiveInput",
    "BuildNeutralInput",
    "ParseCommandArgs",
    "ConsumePracticeChatCommand",
    "OnReset",
    "OnMapLoad",
    "OnStateChange",
    "Disable",
    "IsPracticeParticipant",
    "SeedPredictionHistory",
    "StorePredictionState",
    "GetPredictionPosition",
    "CachePredictedCore",
    "CacheRegularPredictedCore",
    "RepublishCachedCores",
    "ReleaseBufferedInputState",
    "UpdateInputReleaseGate",
    "ApplyInputReleaseGate",
    "ResetStoredInputs",
    "CaptureServerLockedTargets",
    "SyncPracticeWorldConfig",
    "RefreshSnapshotWorld",
)
SOURCE = ROOT / "src/game/client/components/tclient/fast_practice.cpp"
GAMECLIENT_SOURCE = ROOT / "src/game/client/gameclient.cpp"
HELPERS = ROOT / "src/game/client/components/tclient/fast_practice_helpers.h"
GAMECORE = ROOT / "src/game/gamecore.h"
TEAMSCORE = ROOT / "src/game/teamscore.cpp"
CHAT_SOURCE = ROOT / "src/game/client/components/chat.cpp"
STRING_SOURCE = ROOT / "src/base/str.cpp"
LIMITATIONS = (
    "Actual extracted production methods with private position/tick arrays, compiled against "
    "fixture-only client/world/core doubles. Seed, Store, GetPredictionPosition, cache writes and "
    "RepublishCachedCores execute real method bodies; normal-history overwrites simulate the external "
    "OnPredict writer, not the full OnPredict/TickPracticeWorld/trails path. "
    "ReleaseBufferedInputState, ResetStoredInputs, CaptureServerLockedTargets and gamecore CountInput "
    "are real bodies; precise last-sent input caches are exercised without engine networking. "
    "Toggle, Enable, meta/command/teleport dispatch, coordinate parsing, name lookup and CChat::SendChat are real bodies; "
    "str_tofloat is extracted from production. ApplyPracticeTeleport records the requested target only. "
    "CurrentLocalPracticeId, ResolvePracticeRoles, OnNewSnapshot, SyncFromPrediction, SyncPracticeWorldConfig "
    "and RefreshSnapshotWorld are real bodies. The Rebuild double refreshes snapshot characters through production "
    "CTeamsCore::CanCollide. World doubles model character retention and weapon/tile gates, not entity constructors or physics. "
        "The production OnPredict and TickPracticeWorld input-selection blocks, mode-buffer routing, transition suppression and release-gate block are extracted and executed; the fixture compares the same input history across normal and practice selection, while the rest of both prediction physics loops remains outside the fixture. "
    "Active uses the enabled-and-ready contract; Rebuild/anchors, ResetPracticeState, TickPracticeWorld physics, "
    "ghost/freeze updates, command-state reset, safe-position tracking, core publication, frozen-target capture, non-teleport executors, "
    "map bounds/teleporter lookup, camera, render filling and door-grid scope are fixture boundaries. "
    "Chat dispatch forwards to the real consumer; packet sends are counted doubles (both protocol branches), "
    "with ASCII-only whitespace handling. No full physics, collision/RAII proof, engine network send, "
    "renderer, client, server or GPU."
)


def extract_function(source: str, name: str, *, member: bool = True, owner: str = "CFastPractice") -> str:
    # Mask comments/literals without moving offsets: braces inside a command string
    # must not terminate the method. Accept pointer returns, const and multiline args.
    literals = re.compile(
        r'//[^\n]*|/\*[\s\S]*?\*/|R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})'
        r'\([\s\S]*?\)(?P=delimiter)"|"(?:\\[\s\S]|[^"\\])*"|'
        r"'(?:\\[\s\S]|[^'\\])*'"
    )
    masked = literals.sub(lambda match: "".join("\n" if char == "\n" else " "
                                               for char in match.group()), source)
    qualified = f"{owner}::{name}" if member else name
    pattern = re.compile(
        r"(?m)^[ \t]*(?:inline\s+)?(?:const\s+)?(?:bool|void|int|CNetObj_PlayerInput|CInputCount|std::string)"
        r"\s*(?:[*&]\s*)?" + re.escape(qualified) +
        r"\s*\([^;{}]*\)\s*(?:const\s*)?\{"
    )
    matches = list(pattern.finditer(masked))
    if len(matches) != 1:
        raise ValueError(f"expected exactly one production definition: {qualified}, found {len(matches)}")
    match = matches[0]
    opening = masked.index("{", match.start())
    depth = 1
    end = opening + 1
    while depth and end < len(masked):
        if masked[end] == "{":
            depth += 1
        elif masked[end] == "}":
            depth -= 1
        end += 1
    if depth:
        raise ValueError(f"unbalanced production function: {qualified}")
    return source[match.start():end].strip()


def generate_fixture(output: Path) -> dict:
    source_bytes = SOURCE.read_bytes()
    source = source_bytes.decode("utf-8")
    template_path = ROOT / "tclient_scripts/fast_practice_fixture.cpp.in"
    template_bytes = template_path.read_bytes()
    template = template_bytes.decode("utf-8")
    bodies = [extract_function(source, name) for name in FUNCTIONS]
    helper = extract_function(source, "LowercaseCopy", member=False)
    gamecore_bytes = GAMECORE.read_bytes()
    count_input = extract_function(gamecore_bytes.decode("utf-8"), "CountInput", member=False)
    can_collide = extract_function(TEAMSCORE.read_text(encoding="utf-8"), "CTeamsCore::CanCollide", member=False)
    chat_bytes = CHAT_SOURCE.read_bytes()
    send_chat = extract_function(chat_bytes.decode("utf-8"), "CChat::SendChat", member=False)
    string_bytes = STRING_SOURCE.read_bytes()
    to_float = extract_function(string_bytes.decode("utf-8"), "str_tofloat", member=False)
    tick_body = extract_function(source, "TickPracticeWorld")
    input_start = tick_body.index("\t\tconst CNetObj_PlayerInput *pInputData = GetStoredInput(Tick, LocalInputDummy);")
    input_end = tick_body.index("\n\t\tif(pDummyChar && g_Config.m_ClDummyHammer)", input_start)
    tick_inputs = tick_body[input_start:input_end]
    practice_tee_start = tick_body.index("const bool LocalInputDummy = GameClient()->IsDummySwapping();")
    practice_tee_end = tick_body.index("\n\tconst int BaseGameTick", practice_tee_start)
    practice_tees = tick_body[practice_tee_start:practice_tee_end]
    gameclient_bytes = GAMECLIENT_SOURCE.read_bytes()
    gameclient_source = gameclient_bytes.decode("utf-8")
    predict_body = extract_function(gameclient_source, "OnPredict", owner="CGameClient")
    normal_input_start = predict_body.index("CNetObj_PlayerInput *pInputData = (CNetObj_PlayerInput *)Client()->GetInput(Tick, m_IsDummySwapping);")
    normal_input_end = predict_body.index("\n\t\tif(PracticeEnabled)", normal_input_start)
    normal_tick_inputs = predict_body[normal_input_start:normal_input_end]
    normal_tee_start = predict_body.index("int LocalTee = g_Config.m_ClDummy ^ m_IsDummySwapping;")
    normal_tee_end = predict_body.index("\n\tfor(int Tick", normal_tee_start)
    normal_tees = predict_body[normal_tee_start:normal_tee_end]
    declarations = [body[:body.index("{")].strip().replace("CFastPractice::", "", 1) + ";"
                    for body in bodies]
    declarations = [declaration.replace("bool RestoreServerCounters)", "bool RestoreServerCounters = false)")
                    if "ReleaseBufferedInputState(" in declaration else declaration for declaration in declarations]
    for token, value in (("@METHOD_DECLARATIONS@", "\n".join(declarations)),
                         ("@PRACTICE_TICK_TEE_SELECTION@", practice_tees),
                         ("@TICK_INPUT_SELECTION@", tick_inputs),
                         ("@NORMAL_TICK_TEE_SELECTION@", normal_tees),
                         ("@NORMAL_INPUT_SELECTION@", normal_tick_inputs),
                         ("@METHOD_BODIES@", "\n\n".join((helper, count_input, can_collide, to_float, *bodies, send_chat)))):
        if template.count(token) != 1:
            raise ValueError(f"expected one fixture placeholder: {token}")
        template = template.replace(token, value)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(template, encoding="utf-8")
    return {"source": str(SOURCE), "source_sha256": hashlib.sha256(source_bytes).hexdigest(),
            "helpers_sha256": hashlib.sha256(HELPERS.read_bytes()).hexdigest(),
            "gamecore_sha256": hashlib.sha256(gamecore_bytes).hexdigest(),
            "chat_sha256": hashlib.sha256(chat_bytes).hexdigest(),
            "string_sha256": hashlib.sha256(string_bytes).hexdigest(),
            "template_sha256": hashlib.sha256(template_bytes).hexdigest(),
            "gameclient_sha256": hashlib.sha256(gameclient_bytes).hexdigest(),
            "tick_input_selection_sha256": hashlib.sha256(tick_inputs.encode("utf-8")).hexdigest(),
            "practice_tee_selection_sha256": hashlib.sha256(practice_tees.encode("utf-8")).hexdigest(),
            "normal_input_selection_sha256": hashlib.sha256(normal_tick_inputs.encode("utf-8")).hexdigest(),
            "normal_tee_selection_sha256": hashlib.sha256(normal_tees.encode("utf-8")).hexdigest(),
            "fixture_sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
            "method_sha256": {name: hashlib.sha256(body.encode("utf-8")).hexdigest()
                              for name, body in zip((*FUNCTIONS, "LowercaseCopy", "CountInput", "CTeamsCore::CanCollide", "str_tofloat", "CChat::SendChat"),
                                                    (*bodies, helper, count_input, can_collide, to_float, send_chat))}}


def compiler_environment(build_dir: Path):
    cache = read_cache(build_dir)
    if Path(cache.get("CMAKE_HOME_DIRECTORY", "")).resolve() != ROOT.resolve():
        raise RuntimeError("build directory does not belong to this source tree")
    metadata = list((build_dir / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"))
    if len(metadata) != 1:
        raise RuntimeError("expected one configured compiler in the existing build")
    match = re.search(r'set\(CMAKE_CXX_COMPILER "([^"]+)"\)', metadata[0].read_text(encoding="utf-8"))
    if not match:
        raise RuntimeError("configured compiler is missing")
    compiler = Path(match.group(1))
    msvc = compiler.parents[3]
    kits = Path("C:/Program Files (x86)/Windows Kits/10")
    sdk = max((kits / "Include").glob("10.*"), key=lambda path: tuple(map(int, path.name.split(".")))).name
    env = os.environ.copy()
    env.pop("CL", None)
    env.pop("_CL_", None)
    env["INCLUDE"] = os.pathsep.join(map(str, [msvc / "include", kits / "Include" / sdk / "ucrt",
                                                   kits / "Include" / sdk / "shared", kits / "Include" / sdk / "um"]))
    env["LIB"] = os.pathsep.join(map(str, [msvc / "lib/x64", kits / "Lib" / sdk / "ucrt/x64",
                                               kits / "Lib" / sdk / "um/x64"]))
    env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
    return compiler, env


def run_fixture(build_dir: Path, work: Path) -> int:
    build_dir, work = build_dir.resolve(), work.resolve()
    report = {"status": "BLOCKED", "build_dir": str(build_dir), "evidence": str(work),
              "limitations": LIMITATIONS, "tests": 0, "assertions": 0, "failures": None,
              "execution": "run_command: CREATE_NO_WINDOW, BelowNormal, WindowsJob; /MP1",
              "python_flags": {"isolated": bool(sys.flags.isolated),
                               "dont_write_bytecode": bool(sys.dont_write_bytecode),
                               "utf8_mode": bool(sys.flags.utf8_mode)}}
    print("evidence=" + str(work), flush=True)
    try:
        if not all(report["python_flags"].values()):
            raise RuntimeError("launch with python -I -B -X utf8")
        compiler, env = compiler_environment(build_dir)
        cpp = work / "fast_practice_fixture.cpp"
        exe = work / "fast_practice_fixture.exe"
        report["extraction"] = generate_fixture(cpp)
        command = [str(compiler), "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/MP1", "/Od",
                   "/I" + str(ROOT / "src"), "/I" + str(build_dir / "src"), str(cpp), "/Fe:" + str(exe),
                   "/link", "/STACK:16777216"]  # local fixture mirrors contain per-client histories
        report["compile_command"] = command
        built = run_command(command, work, work / "compile.log", timeout=90, env=env, allow_msvc_vctip=True)
        report["compile"] = built
        report["status"] = built["status"]
        if built["status"] != "PASS":
            print((work / "compile.log").read_text(encoding="utf-8", errors="replace"))
            return 2
        report["executable_sha256"] = hashlib.sha256(exe.read_bytes()).hexdigest()
        result = run_command([str(exe)], work, work / "runtime.log", timeout=30, env=env)
        report["runtime"] = result
        report["status"] = result["status"]
        output = (work / "runtime.log").read_text(encoding="utf-8", errors="replace")
        print(output, end="")
        counts = re.search(r"^tests=(\d+) assertions=(\d+) failures=(\d+)$", output, re.MULTILINE)
        if counts:
            report.update(zip(("tests", "assertions", "failures"), map(int, counts.groups())))
        if not counts or not report["tests"] or not report["assertions"] or report["failures"]:
            report["status"] = "FAIL"
            report["reason"] = "missing, empty or failing runtime assertions"
        return 0 if report["status"] == "PASS" else 1
    except (OSError, ValueError, RuntimeError) as error:
        report.update(status="BLOCKED", reason=str(error))
        print("BLOCKED: " + str(error))
        return 2
    finally:
        if "extraction" in report:
            report["source_changed_during_run"] = (hashlib.sha256(SOURCE.read_bytes()).hexdigest() !=
                                                  report["extraction"]["source_sha256"])
            report["helpers_changed_during_run"] = (hashlib.sha256(HELPERS.read_bytes()).hexdigest() !=
                                                   report["extraction"]["helpers_sha256"])
        (work / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print("LIMIT: " + LIMITATIONS)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    work = args.output_dir or Path(tempfile.mkdtemp(prefix="tclient-fast-practice-"))
    if args.output_dir:
        work.mkdir(parents=True, exist_ok=False)
    return run_fixture(args.build_dir, work)


if __name__ == "__main__":
    raise SystemExit(main())
