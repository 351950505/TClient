#!/usr/bin/env python3
"""Run the real session logger and extracted disconnect-error call sites, without a client."""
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
from verify_tclient import read_cache, run_command, test_environment

BASE_SOURCES = ("log", "aio", "dbg", "fs", "io", "mem", "secure", "sphore", "str",
                "thread", "time", "unicode/tolower", "unicode/tolower_data", "windows")
LIMITATIONS = (
    "Actual base logging/AIO/filesystem sources and extracted production console output, "
    "network-error branches and intentional-disconnect logging. Network/client state, "
    "localization and popup delivery are doubles. Files are synthetic temporary fixtures; "
    "no DDNet, real configuration, network, GUI, crash injection or disk-failure simulation."
)


def extract_block(source, anchor):
    if source.count(anchor) != 1:
        raise ValueError("expected one production anchor: " + anchor)
    # Preserve offsets while ignoring braces in comments and literals.
    masked = re.sub(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                    lambda match: " " * len(match.group()), source)
    start = source.index(anchor)
    opening = masked.index("{", start)
    depth = 1
    end = opening + 1
    while depth and end < len(masked):
        depth += (masked[end] == "{") - (masked[end] == "}")
        end += 1
    if depth:
        raise ValueError("unbalanced production block: " + anchor)
    return source[start:end]


def fixture():
    client = (ROOT / "src/engine/client/client.cpp").read_text(encoding="utf-8")
    console = (ROOT / "src/engine/shared/console.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/engine/client.h").read_text(encoding="utf-8")
    network = (ROOT / "src/engine/shared/network.h").read_text(encoding="utf-8")
    error_branch = extract_block(client, "if(State() != IClient::STATE_OFFLINE && State() < IClient::STATE_QUITTING)")
    disconnect = extract_block(client, "void CClient::DisconnectWithReason(const char *pReason)")
    normal_output = disconnect[disconnect.index("char aBuf[512];"):disconnect.index("// stop demo playback and recorder")]
    printing = extract_block(console, "void CConsole::Print(int Level, const char *pFrom, const char *pStr, ColorRGBA PrintColor) const")
    printing = printing.replace("CConsole::Print", "FixtureConsole::Print", 1)
    colors = "\n".join(re.findall(r"^static constexpr ColorRGBA CLIENT_NETWORK_PRINT(?:_ERROR)?_COLOR = .*;$", client, re.MULTILINE))
    if len(colors.splitlines()) != 2:
        raise ValueError("expected normal and error network print colors")
    net_start = network.rfind("enum", 0, network.index("NETSTATE_OFFLINE"))
    net_states = network[net_start:network.index("};", net_start) + 2]
    fragments = {
        "@CLIENT_STATES@": extract_block(header, "enum EClientState") + ";",
        "@NET_STATES@": net_states,
        "@COLORS@": colors,
        "@MAPPING@": extract_block(console, "LEVEL IConsole::ToLogLevel(int Level)"),
        "@FILTERING@": extract_block(console, "int IConsole::ToLogLevelFilter(int Level)"),
        "@PRINTING@": printing,
        "@NORMAL_OUTPUT@": normal_output,
        "@ERROR_BRANCH@": error_branch,
    }
    code = r'''
#include <base/dbg.h>
#include <base/fs.h>
#include <base/io.h>
#include <base/logger.h>
#include <base/log_color.h>
#include <base/str.h>
#include <engine/console.h>
#include <engine/client/auto_session_log.h>
#include <cstdio>
#include <cstdlib>
#include <string>
class { public: int m_ConsoleEnableColors = 1; } g_Config;
@COLORS@
@MAPPING@
@FILTERING@
class FixtureConsole { public: void Print(int, const char *, const char *, ColorRGBA) const; };
@PRINTING@
class IClient { public: @CLIENT_STATES@ };
@NET_STATES@
class NetClient {
public:
    int m_State = NETSTATE_ONLINE;
    int State() const { return m_State; }
    const char *ErrorString() const { return "synthetic Timeout"; }
};
const char *Localize(const char *pText) { return pText; }
class Client {
public:
    enum { CONN_MAIN, CONN_DUMMY };
    NetClient m_aNetClient[2];
    int m_State = IClient::STATE_ONLINE;
    bool m_DummyConnecting = false;
    bool m_DummyConnected = false;
    FixtureConsole Console;
    FixtureConsole *m_pConsole = &Console;
    int State() const { return m_State; }
    bool DummyConnecting() const { return m_DummyConnecting; }
    bool DummyConnected() const { return m_DummyConnected; }
    void Disconnect() {
        const char *pReason = nullptr;
        @NORMAL_OUTPUT@
        m_State = IClient::STATE_OFFLINE;
    }
    void DummyDisconnect(const char *) { m_DummyConnecting = m_DummyConnected = false; }
    Client *GameClient() { return this; }
    void Echo(const char *) {}
    void CheckErrors() { @ERROR_BRANCH@ }
};
int main(int argc, char **argv) {
    if(argc != 3) return 2;
    const std::string Mode = argv[1], Base = argv[2];
    const std::string InstallDir = Base + "/install/data/log", StorageDir = Base + "/storage/logs";
    fs_makedir_rec_for(InstallDir.c_str()); fs_makedir(InstallDir.c_str());
    fs_makedir_rec_for(StorageDir.c_str()); fs_makedir(StorageDir.c_str());
    const std::string Install = InstallDir + "/ddnet-log-2026-12-08_00-00-00-1234.log";
    const std::string Storage = StorageDir + "/ddnet-log-2026-12-08_00-00-00-1234.log";
    const bool Fallback = Mode == "fallback-clean" || Mode == "fallback-error";
    if(Fallback || Mode == "both-fail") fs_makedir(Install.c_str());
    if(Mode == "both-fail") fs_makedir(Storage.c_str());
    const auto Open = TClientAutoSessionLog::OpenFile(Install.c_str(), Storage.c_str(), IOFLAG_WRITE);
    if(!Open.m_File) {
        std::printf("{\"open\":false,\"checks_ok\":%s}\n", Mode == "both-fail" ? "true" : "false");
        return Mode == "both-fail" ? 0 : 1;
    }
    const bool InInstall = Open.m_Location == TClientAutoSessionLog::EOpenLocation::INSTALL;
    const std::string Actual = InInstall ? Install : Storage;
    auto Logger = log_logger_file_limited(Open.m_File, 10ULL * 1024 * 1024, InInstall ? Install.c_str() : "");
    const int ConfigLevel = Mode == "disabled" ? -3 : (Mode.find("error-only") != std::string::npos ? -2 : 0);
    Logger->SetFilter(CLogFilter{IConsole::ToLogLevelFilter(ConfigLevel)});
    CFutureLogger Future;
    if(Mode != "startup") Future.Set(std::move(Logger));
    CMemoryLogger Capture;
    Capture.SetParent(&Future);
    const bool Before = fs_is_file(Actual.c_str());
    const bool Main = Mode == "main" || Mode == "main-error-only";
    const bool Dummy = Mode == "dummy" || Mode == "dummy-error-only" || Mode == "dummy-connecting";
    const bool Error = Main || Dummy || Mode == "error" || Mode == "startup" || Mode == "disabled" || Mode == "fallback-error";
    {
        CLogScope Scope(&Capture);
        Client Client;
        if(Main) Client.m_aNetClient[Client::CONN_MAIN].m_State = NETSTATE_OFFLINE;
        if(Dummy) {
            Client.m_aNetClient[Client::CONN_DUMMY].m_State = NETSTATE_OFFLINE;
            Client.m_DummyConnecting = Mode == "dummy-connecting";
            Client.m_DummyConnected = !Client.m_DummyConnecting;
        }
        if(Mode == "intentional") {
            Client.Disconnect();
            Client.m_aNetClient[Client::CONN_MAIN].m_State = NETSTATE_OFFLINE;
        }
        if(Mode == "error" || Mode == "startup" || Mode == "disabled" || Mode == "fallback-error")
            log_error("probe", "SYNTHETIC_ERROR_MARKER");
        else if(Mode == "warning") log_warn("probe", "synthetic warning");
        else if(!Main && !Dummy) log_info("probe", "synthetic normal session");
        Client.CheckErrors();
    }
    if(Mode == "startup") Future.Set(std::move(Logger));
    Future.GlobalFinish();
    Future.GlobalFinish();
    const bool Exists = fs_is_file(Actual.c_str());
    bool Signal = false;
    long long Bytes = 0;
    if(Exists) {
        IOHANDLE Read = io_open(Actual.c_str(), IOFLAG_READ);
        if(!Read) return 2;
        Bytes = io_length(Read);
        char *pText = io_read_all_str(Read);
        io_close(Read);
        if(pText) Signal = str_find(pText, "SYNTHETIC_ERROR_MARKER") || str_find(pText, "synthetic Timeout");
        std::free(pText);
    }
    bool ErrorOutput = !Main && !Dummy;
    for(const CLogMessage &Message : Capture.Lines()) {
        if((Main || Dummy) && Message.m_Level == LEVEL_ERROR) {
            const auto ExpectedColor = color_cast<LOG_COLOR>(CLIENT_NETWORK_PRINT_ERROR_COLOR);
            const char *pExpected = Main ? "offline error='synthetic Timeout'" : "offline dummy error='synthetic Timeout'";
            ErrorOutput = Message.m_HaveColor && Message.m_Color.r == ExpectedColor.r &&
                Message.m_Color.g == ExpectedColor.g && Message.m_Color.b == ExpectedColor.b &&
                str_comp(Message.Message(), pExpected) == 0;
        }
    }
    const bool Ok = Before && InInstall == !Fallback && Exists == (Error || Fallback) &&
        log_session_had_error() == Error && Signal == (Error && Mode != "disabled") && ErrorOutput &&
        (Mode != "disabled" || Bytes == 0);
    std::printf("{\"open\":true,\"install\":%s,\"before_finish\":%s,\"file_exists\":%s,\"had_error\":%s,\"signal\":%s,\"error_color_reason\":%s,\"bytes\":%lld,\"checks_ok\":%s}\n",
        InInstall ? "true" : "false", Before ? "true" : "false", Exists ? "true" : "false",
        log_session_had_error() ? "true" : "false", Signal ? "true" : "false", ErrorOutput ? "true" : "false", Bytes, Ok ? "true" : "false");
    return Ok ? 0 : 1;
}
'''
    for marker, fragment in fragments.items():
        if code.count(marker) != 1:
            raise ValueError("unexpected fixture placeholder: " + marker)
        code = code.replace(marker, fragment)
    return code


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
        raise RuntimeError("expected one configured compiler")
    compiler = Path(re.search(r'set\(CMAKE_CXX_COMPILER "([^"]+)"\)', metadata[0].read_text(encoding="utf-8")).group(1))
    if compiler.name.lower() != "cl.exe":
        raise RuntimeError("this fixture requires the configured Windows MSVC compiler")
    work = args.output_dir or Path(tempfile.mkdtemp(prefix="tclient-log-retention-"))
    if args.output_dir:
        work.mkdir(parents=True, exist_ok=False)
    sources = [ROOT / ("src/base/" + name + ".cpp") for name in BASE_SOURCES]
    inputs = [*sources, ROOT / "src/engine/client/client.cpp", ROOT / "src/engine/client.h",
              ROOT / "src/engine/shared/console.cpp", ROOT / "src/engine/shared/network.h",
              ROOT / "src/engine/client/auto_session_log.h", Path(__file__)]
    hashes = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
    cpp, exe = work / "log_retention_fixture.cpp", work / "log_retention_fixture.exe"
    cpp.write_text(fixture(), encoding="utf-8")
    msvc = compiler.parents[3]
    kits = Path("C:/Program Files (x86)/Windows Kits/10")
    sdk = max((kits / "Include").glob("10.*"), key=lambda p: tuple(map(int, p.name.split(".")))).name
    env = test_environment(str(work), os.environ, 1)
    env.pop("CL", None)
    env.pop("_CL_", None)
    env["INCLUDE"] = os.pathsep.join(map(str, [msvc / "include", kits / "Include" / sdk / "ucrt", kits / "Include" / sdk / "shared", kits / "Include" / sdk / "um"]))
    env["LIB"] = os.pathsep.join(map(str, [msvc / "lib/x64", kits / "Lib" / sdk / "ucrt/x64", kits / "Lib" / sdk / "um/x64"]))
    env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
    command = [compiler, "/nologo", "/std:c++20", "/MT", "/EHsc", "/O2", "/Gy", "/MP1", "/utf-8",
               "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DUNICODE", "/D_UNICODE", "/I" + str(ROOT / "src"),
               cpp, *sources, "/Fe:" + str(exe), "/link", "/OPT:REF", "shlwapi.lib", "shell32.lib", "ole32.lib",
               "user32.lib", "advapi32.lib", "bcrypt.lib", "userenv.lib"]
    built = run_command(command, work, work / "compile.log", 120, env, allow_msvc_vctip=True)
    report = {"source_tree": str(ROOT), "source_sha256": hashes, "compile": built, "cases": [], "limitations": LIMITATIONS}
    print("evidence=" + str(work), flush=True)
    if built["status"] == "PASS":
        for mode in ("error", "main", "dummy", "dummy-connecting", "main-error-only", "dummy-error-only",
                     "clean", "warning", "intentional", "fallback-clean", "fallback-error", "both-fail", "startup", "disabled"):
            case_dir = work / mode
            case_dir.mkdir()
            result = run_command([exe, mode, case_dir], work, work / (mode + ".log"), 15, env)
            observation = json.loads((work / (mode + ".log")).read_text(encoding="utf-8"))
            report["cases"].append({"case": mode, "run": result, "observation": observation})
            print(mode + ": " + result["status"] + " " + json.dumps(observation), flush=True)
    report["inputs_unchanged"] = all(hashlib.sha256(p.read_bytes()).hexdigest() == hashes[str(p.relative_to(ROOT))] for p in inputs)
    failures = sum(case["run"]["status"] != "PASS" or not case["observation"].get("checks_ok") for case in report["cases"])
    report["status"] = "BLOCKED" if built["status"] != "PASS" or not report["inputs_unchanged"] else ("FAIL" if failures else "PASS")
    (work / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("LIMIT: " + LIMITATIONS)
    print("cases=" + str(len(report["cases"])) + " failures=" + str(failures if report["status"] != "BLOCKED" else 1))
    return 0 if report["status"] == "PASS" else (2 if report["status"] == "BLOCKED" else 1)


if __name__ == "__main__":
    raise SystemExit(main())
