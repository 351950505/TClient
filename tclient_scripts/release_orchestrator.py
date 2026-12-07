"""TClient one-command release orchestrator (two-phase).

Default phase performs the complete LOCAL release: preflight, mirror probe, build,
test, stage, Authenticode evidence, packaging, Ed25519 manifest signature and full
byte verification — exactly the flow used for v1.7.8.55-v1.7.8.59, but driven
from one spec file instead of hand-derived per-version scripts.

With ``--publish`` it additionally creates a DRAFT GitHub release, uploads the
six Windows assets, re-downloads and hashes every asset, publishes the release
only after all assets match, syncs the signed master manifest pair via the Git
Data API, and re-verifies the raw URLs.

Usage:
    python release_orchestrator.py run --spec <spec.json> [--publish] [--dry-run] [--resume]

Secrets never live in the spec or the state file: the Ed25519 key path comes
from the spec, the GitHub token is obtained via ``git credential fill`` at the
publish phase only.

Exit codes: 0 success, 1 failed requirement, 2 failed requirement during a
resumed phase.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
from urllib.parse import quote

DEFAULT_REPO = Path("D:/TaterClient-src")
DEFAULT_WORK_ROOT = Path("D:/kehuduan")
DEFAULT_PRIVATE_KEY = Path("D:/kehuduan/tclient-update-ed25519-private.pem")
DEFAULT_RELEASE_BUILD_DIR = DEFAULT_WORK_ROOT / "release-build-cache" / "tclient-vs2026"
GH_EXE = Path(shutil.which("gh.exe") or shutil.which("gh") or (Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "GitHub CLI" / "gh.exe"))
HELPER_LOCK = Path(__file__).resolve().parent.parent / "other" / "island_media_monitor" / "helper-lock.json"
GITHUB_REPO = "351950505/TClient"
RAW_MANIFEST_URL = "https://raw.githubusercontent.com/" + GITHUB_REPO + "/master/update/TClient-update-win64.json"
REQUIRED_SPEC_KEYS = ("version", "target_commit", "parent_commit", "changed_files", "notes_path")
OPTIONAL_SPEC_DEFAULTS = {
    "repo": str(DEFAULT_REPO),
    "work_root": str(DEFAULT_WORK_ROOT),
    "build_dir": str(DEFAULT_RELEASE_BUILD_DIR),
    "private_key": str(DEFAULT_PRIVATE_KEY),
    "monitor_path": str(DEFAULT_WORK_ROOT / "release-17856" / "island_media_monitor.exe"),
    "watcher_path": str(DEFAULT_WORK_ROOT / "tools" / "netease-watcher" / "netease-watcher.exe"),
    "hook_dll_path": str(DEFAULT_WORK_ROOT / "tools" / "netease-watcher" / "wndhok.dll"),
    "resources_dir": "",  # required: previous version stage directory
    "signed_expected": False,
    # RFC 3161 timestamp authority used by the Authenticode Sign phase.
    "timestamp_url": "https://timestamp.digicert.com",
    "publish": False,
    "expected_master": "",  # optional: assert master at this SHA before the sync push
    "mirror_probe_nodes": [],  # additional regional probes (e.g. [{'region': 'cn-guangzhou', 'host': 'aliyun'}])
}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def git(repo, *args):
    return subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True, timeout=120).stdout.decode().strip()


def previous_version(version):
    """Return the previous version, rolling a zero suffix back to .99."""
    parts = version.split(".")
    require(len(parts) >= 2 and all(part.isdigit() for part in parts), "cannot derive the previous version from " + version)
    for index in range(len(parts) - 1, 0, -1):
        if int(parts[index]) == 0:
            continue
        parts[index] = str(int(parts[index]) - 1)
        for suffix in range(index + 1, len(parts)):
            parts[suffix] = "99"
        return ".".join(parts)
    raise RuntimeError("cannot derive the previous version from " + version)


def full_zip_name(version):
    return f"TClient-v{version}-full-win64.zip"


def release_asset_names(version):
    """The exact public Windows asset contract, shared by packaging and publish."""
    return (
        "DDNet.exe",
        "TClient-update-win64.zip",
        full_zip_name(version),
        "TClient-update-win64.json",
        "TClient-update-win64.json.sig",
        "TClientUpdater.exe",
    )


def check_helper_lock(spec):
    lock = json.loads(HELPER_LOCK.read_text(encoding="utf-8-sig"))
    for name, record in lock["files"].items():
        path = Path(spec["watcher_path"] if name == "netease-watcher.exe" else spec["hook_dll_path"])
        require(path.is_file(), f"helper missing: {path}")
        require(path.stat().st_size == record["size"], f"helper size differs from lock: {name}")
        digest = sha256_of(path)
        require(digest == record["sha256"], f"helper sha256 differs from lock: {name} ({digest})")


def phase_preflight(spec, paths, state):
    repo = Path(spec["repo"])
    cmake = Path("C:/VS2026/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe")
    require(cmake.is_file(), "VS2026 cmake not found")
    validate_release_build_cache(repo, Path(spec["build_dir"]), cmake)
    require(git(repo, "rev-parse", "HEAD") == spec["target_commit"], "HEAD differs from the target commit")
    require(not git(repo, "status", "--porcelain=v1", "--untracked-files=all"), "source worktree is not clean")
    require(
        subprocess.run(["git", "-C", str(repo), "merge-base", "--is-ancestor", spec["parent_commit"], spec["target_commit"]], capture_output=True, timeout=60).returncode == 0,
        "parent_commit is not an ancestor of the target commit",
    )
    changed = set(git(repo, "diff", "--name-only", spec["parent_commit"], spec["target_commit"]).splitlines())
    require(changed == set(spec["changed_files"]), "changed-file set differs from the spec (cumulative diff " + spec["parent_commit"][:12] + ".." + spec["target_commit"][:12] + ")")
    version_h = (repo / "src/game/version.h").read_text(encoding="utf-8")
    require(f'#define TCLIENT_APP_VERSION "{spec["version"]}"' in version_h, "version.h does not declare the spec version")
    # 审计修复（2026-11-20 P2）：data_version.txt 与内嵌版本不一致时客户端运行
    # 时弹 mismatch 弹窗，链上必须提前拦下
    data_version_txt = (repo / "data/tclient/data_version.txt").read_text(encoding="utf-8-sig").strip()
    require(data_version_txt == f'TClient {spec["version"]}', f"data_version.txt says '{data_version_txt}', expected 'TClient {spec['version']}'")
    probe_nodes = spec.get("mirror_probe_nodes", [])
    require(isinstance(probe_nodes, list) and len(probe_nodes) <= 4, "release spec supports at most 4 regional mirror probes")
    probe_regions = set()
    for node in probe_nodes:
        require(isinstance(node, dict), "regional mirror probe must be an object")
        region, host = node.get("region", ""), node.get("host", "")
        require(re.fullmatch(r"[a-z0-9][a-z0-9-]{0,31}", region) and re.fullmatch(r"[A-Za-z0-9_.-]+", host), "invalid regional mirror probe region/SSH alias")
        require(region not in probe_regions, "duplicate regional mirror probe: " + region)
        probe_regions.add(region)
    required_probe_nodes = set(spec.get("required_mirror_probe_regions", []))
    require(required_probe_nodes.issubset(probe_regions), "release spec is missing required regional mirror probes")
    check_helper_lock(spec)
    if "full_binding" not in state:
        translation_gate = Path(__file__).resolve().parent / "check_translations.py"
        require(translation_gate.is_file(), f"translation gate missing: {translation_gate}")
        gate = subprocess.run(
            [sys.executable, "-I", "-B", str(translation_gate), "--repo", str(repo)],
            capture_output=True, text=True, encoding="utf-8", timeout=300,
        )
        require(gate.returncode == 0, "translation gate failed:\n" + gate.stdout[-2000:] + gate.stderr[-2000:])
    build_options_test = Path(__file__).resolve().parent / "test_release_build_options.py"
    require(build_options_test.is_file(), f"release build options test missing: {build_options_test}")
    build_options = subprocess.run(
        [sys.executable, "-I", "-B", str(build_options_test)],
        capture_output=True, text=True, encoding="utf-8", timeout=60,
    )
    require(build_options.returncode == 0, "release build options test failed:\n" + build_options.stdout[-2000:] + build_options.stderr[-2000:])
    notes = Path(spec["notes_path"])
    require(notes.is_file() and notes.read_text(encoding="utf-8").strip(), "release notes missing or empty")
    require(Path(spec["monitor_path"]).is_file(), "monitor exe missing")
    for key in ("watcher_path", "hook_dll_path"):
        require(Path(spec[key]).is_file(), f"{key} missing")
    return {"tree": git(repo, "rev-parse", f'{spec["target_commit"]}^{{tree}}')}


def mirror_files(spec, paths):
    return paths["root"] / "update-mirrors.json", Path(spec["build_dir"]) / "src/generated/tclient_update_mirrors.h"


def verify_mirror_inputs(spec, paths, state, client=None, fresh=False):
    report_path, header = mirror_files(spec, paths)
    require(report_path.is_file() and header.is_file(), "release mirror evidence is missing; run mirror_probe before building")
    report = json.loads(report_path.read_text(encoding="utf-8"))
    require(report.get("schema") == 1 and report.get("catalog_url") == "https://github.akams.cn/", "mirror report has an unexpected source or schema")
    require(report.get("release_version") == spec["version"] and report.get("source_commit") == spec["target_commit"], "mirror report belongs to a different release or commit")
    required_regions = {"local", *(node["region"] for node in spec["mirror_probe_nodes"])}
    measured_regions = set(report.get("probe_regions", []))
    require(required_regions.issubset(measured_regions), "mirror report lacks required regional measurements")
    require(report.get("header_sha256") == sha256_of(header), "mirror header differs from its tested report; rebuild from a fresh probe")
    selected = report.get("selected", [])
    probe = load_module("probe_update_mirrors", Path(__file__).with_name("probe_update_mirrors.py"))
    require(isinstance(selected, list) and len(selected) == probe.REQUIRED_MIRRORS,
            f"release requires exactly {probe.REQUIRED_MIRRORS} verified mirrors")
    for item in selected:
        require(item.get("package_ok") is True, "selected mirror lacks complete local package/resume verification")
        regional = item.get("regional_results", {})
        require(all(regional.get(region, {}).get("package_ok") is True for region in required_regions - {"local"}),
                "selected mirror lacks complete package/resume verification in a required region")
    prefixes = [item["prefix"] for item in selected]
    require(len(set(prefixes)) == len(prefixes) and all(re.fullmatch(r"https://[a-z0-9.-]+/", prefix) for prefix in prefixes), "invalid or repeated mirror prefix")
    excluded_prefixes = {"https://" + domain + "/" for domain in probe.EXCLUDED_DOMAINS}
    require(not excluded_prefixes.intersection(prefixes), "excluded update mirror selected")
    require(header.read_bytes() == probe.make_header(prefixes).encode("utf-8"), "mirror header does not match selected mirrors")
    record = {"report": str(report_path), "report_sha256": sha256_of(report_path), "header_sha256": sha256_of(header), "selected": prefixes, "reference": report["reference"]}
    frozen = state.get("phases", {}).get("mirror_probe")
    if frozen:
        require(record == frozen, "mirror inputs changed after the probe phase; start a new release build")
    if fresh:
        checked = datetime.fromisoformat(report["fetched_at"].replace("Z", "+00:00"))
        require(checked.tzinfo is not None, "mirror report timestamp lacks a timezone")
        age = (datetime.now(timezone.utc) - checked).total_seconds()
        require(0 <= age <= 24 * 60 * 60, "mirror probe is older than 24 hours; run a new probe and rebuild")
    if client is not None:
        for prefix in prefixes:
            url = prefix + "https://github.com/" + GITHUB_REPO + "/releases/latest/download/TClient-update-win64.json"
            require(url.encode("ascii") in client, "client lacks a tested update mirror: " + prefix)
        for prefix in sorted(excluded_prefixes):
            require(prefix.encode("ascii") not in client, "client contains an excluded update mirror: " + prefix)
    return record


def release_mirror_probe_command(python, script, repo, report, header, spec):
    probe = load_module("probe_update_mirrors", Path(__file__).with_name("probe_update_mirrors.py"))
    command = [
        str(python), "-I", str(script), "--repo", str(repo),
        "--output", str(report), "--header", str(header),
        "--release-version", spec["version"], "--source-commit", spec["target_commit"],
        "--max-selected", str(probe.REQUIRED_MIRRORS),
    ]
    for node in spec["mirror_probe_nodes"]:
        command += ["--probe-node", f'{node["region"]}={node["host"]}']
    return command


def phase_mirror_probe(spec, paths, state):
    script = Path(spec["repo"]) / "tclient_scripts/probe_update_mirrors.py"
    require(script.is_file(), f"mirror probe missing: {script}")
    report, header = mirror_files(spec, paths)
    subprocess.run(release_mirror_probe_command(sys.executable, script, spec["repo"], report, header, spec),
                   check=True, timeout=5400)
    record = verify_mirror_inputs(spec, paths, state, fresh=True)
    shutil.copyfile(header, paths["root"] / "update-mirrors.h")
    return record


def release_cmake_configure_command(cmake, repo, build_dir):
    return [
        str(cmake), "-S", str(repo), "-B", str(build_dir),
        "-G", RELEASE_CMAKE_GENERATOR, "-A", "x64",
        "-DCMAKE_GENERATOR_INSTANCE=" + str(RELEASE_CMAKE_INSTANCE),
        "-DTCLIENT_RELEASE_MIRRORS=ON", "-DVULKAN=ON", "-DSERVER=ON",
        "-DTEST_MYSQL=OFF", "-DDOWNLOAD_GTEST=ON", "-DCMAKE_DISABLE_FIND_PACKAGE_GTest=ON",
    ]


RELEASE_CMAKE_GENERATOR = "Visual Studio 18 2026"
RELEASE_CMAKE_INSTANCE = Path("C:/VS2026/BuildTools")
RELEASE_GTEST_REVISION = "e5443e5c65f23bfd2a9d56a30bb5b1de91a48ff9"
RELEASE_CMAKE_OPTIONS = {
    "DOWNLOAD_GTEST": "ON",
    "SERVER": "ON",
    "TEST_MYSQL": "OFF",
    "TCLIENT_RELEASE_MIRRORS": "ON",
    "VULKAN": "ON",
}


def read_cmake_cache(build_dir):
    cache_path = Path(build_dir) / "CMakeCache.txt"
    if not cache_path.is_file():
        return None
    cache = {}
    for line in cache_path.read_text(encoding="utf-8-sig").splitlines():
        match = re.match(r"([^:#]+):[^=]*=(.*)", line)
        if match:
            cache[match.group(1)] = match.group(2)
    return cache


def normalized_path(value):
    return os.path.normcase(str(Path(value).resolve())).replace("\\", "/").rstrip("/")


def validate_release_build_cache(repo, build_dir, cmake):
    """Validate a reusable release cache without deleting or silently reconfiguring it."""
    repo = Path(repo)
    build_dir = Path(build_dir)
    cmake_lists = repo / "CMakeLists.txt"
    require(cmake_lists.is_file(), "release source tree lacks CMakeLists.txt")
    source = cmake_lists.read_text(encoding="utf-8")
    match = re.search(r"(?m)^\s*set\(DDNET_GTEST_VERSION ([0-9a-f]{40})\)", source)
    require(match is not None and match.group(1) == RELEASE_GTEST_REVISION,
            "release GTest revision changed; update cache policy or choose a new build_dir")
    cache = read_cmake_cache(build_dir)
    if cache is None:
        if build_dir.exists():
            allowed = {"src/generated/tclient_update_mirrors.h"}
            files = {path.relative_to(build_dir).as_posix() for path in build_dir.rglob("*") if path.is_file()}
            require(files.issubset(allowed),
                    "release build directory has files but no CMakeCache; choose a new build_dir instead of reusing a partial cache")
        return False

    expected = {
        "CMAKE_HOME_DIRECTORY": normalized_path(repo),
        "CMAKE_GENERATOR": RELEASE_CMAKE_GENERATOR,
        "CMAKE_GENERATOR_INSTANCE": normalized_path(RELEASE_CMAKE_INSTANCE),
        "CMAKE_GENERATOR_PLATFORM": "x64",
        "CMAKE_GENERATOR_TOOLSET": "",
        "CMAKE_COMMAND": normalized_path(cmake),
        "CMAKE_DISABLE_FIND_PACKAGE_GTest": "ON",
    }
    mismatches = [f"{key}={cache.get(key)!r} (expected {value!r})" for key, value in expected.items()
                  if (normalized_path(cache[key]) if key in ("CMAKE_HOME_DIRECTORY", "CMAKE_GENERATOR_INSTANCE", "CMAKE_COMMAND") and cache.get(key) else cache.get(key, "")) != value]
    configurations = set(cache.get("CMAKE_CONFIGURATION_TYPES", "").split(";"))
    if "Release" not in configurations:
        mismatches.append("CMAKE_CONFIGURATION_TYPES must include Release")
    for key, value in RELEASE_CMAKE_OPTIONS.items():
        if cache.get(key, "").upper() != value:
            mismatches.append(f"{key}={cache.get(key)!r} (expected {value!r})")
    require(not mismatches,
            "release CMake cache is incompatible; use the same source/toolchain/options or choose a new build_dir: " + "; ".join(mismatches))
    return True


def validate_pinned_gtest_source(source_dir):
    source_dir = Path(source_dir)
    result = subprocess.run(["git", "-C", str(source_dir), "rev-parse", "HEAD"],
                            capture_output=True, timeout=60)
    require(result.returncode == 0 and result.stdout.decode().strip() == RELEASE_GTEST_REVISION,
            "testrunner did not use the pinned vendored GTest revision")
    return RELEASE_GTEST_REVISION


def safe_phase_error_message(error):
    message = str(error)
    message = re.sub(r"(?i)(authorization\s*:\s*bearer\s+|bearer\s+)[A-Za-z0-9._~+/=-]+", r"\1<REDACTED>", message)
    message = re.sub(r"(?i)\b(gh[pousr]_[A-Za-z0-9_]+|github_pat_[A-Za-z0-9_]+)\b", "<REDACTED>", message)
    message = re.sub(r"(?i)\b(token|password|secret|private[_ -]?key)\b(\s*[=:]\s*)[^\s,;]+", r"\1\2<REDACTED>", message)
    return message[:500]


def make_phase_attempt(started_utc, finished_utc, elapsed_seconds, status, error_type=None, error_message=None):
    attempt = {
        "started_utc": started_utc.isoformat(timespec="milliseconds").replace("+00:00", "Z"),
        "finished_utc": finished_utc.isoformat(timespec="milliseconds").replace("+00:00", "Z"),
        "elapsed_seconds": round(max(0.0, float(elapsed_seconds)), 3),
        "status": status,
    }
    if error_type:
        attempt["error_type"] = error_type
    if error_message:
        attempt["error_message"] = safe_phase_error_message(error_message)
    return attempt


def record_phase_attempt(state, phase, started_utc, finished_utc, elapsed_seconds, status, error_type=None, error_message=None):
    attempt = make_phase_attempt(started_utc, finished_utc, elapsed_seconds, status, error_type, error_message)
    state.setdefault("phase_attempts", {}).setdefault(phase, []).append(attempt)
    return attempt


def save_state(state_path, state):
    state_path = Path(state_path)
    temporary = state_path.with_name(state_path.name + ".tmp")
    temporary.write_text(json.dumps(state, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    os.replace(temporary, state_path)


def full_release_binding(spec, build_dir):
    repo = normalized_path(spec["repo"])
    local_build = normalized_path(build_dir)
    release_build = normalized_path(spec["build_dir"])
    require(local_build != release_build, "full must use a separate local build directory")
    cache = read_cmake_cache(build_dir)
    require(cache and cache.get("CMAKE_HOME_DIRECTORY")
            and normalized_path(cache["CMAKE_HOME_DIRECTORY"]) == repo
            and cache.get("TCLIENT_RELEASE_MIRRORS", "").upper() == "OFF",
            "full requires an existing TCLIENT_RELEASE_MIRRORS=OFF cache for this source tree")
    return {"version": spec["version"], "target_commit": spec["target_commit"], "repo": repo,
            "full_build_dir": local_build, "release_build_dir": release_build}


def full_report_evidence(spec, report_path):
    require(report_path.is_file(), "saved full verification evidence is missing or changed")
    data = report_path.read_bytes()
    report = json.loads(data)
    identity = report["identity"]
    catalog = load_module("release_verification_catalog", Path(__file__).with_name("verification_catalog.py"))
    ids = {suite["id"] for suite in catalog.SUITES}
    results = report["results"]
    require(report.get("schema_version") == 1 and report.get("mode") == "full"
            and report.get("automatic_status") == "PASS" and report.get("complete") is True
            and len(report["required_ids"]) == len(results) == len(ids) and set(report["required_ids"]) == ids
            and {item["id"] for item in results if item["status"] == "PASS"} == ids,
            "full did not pass every required test group")
    require(normalized_path(identity["repo"]) == normalized_path(spec["repo"])
            and identity["head"] == spec["target_commit"] and identity["dirty"] is False,
            "full report belongs to a different or dirty source candidate")
    return {"report": str(report_path), "report_sha256": hashlib.sha256(data).hexdigest(),
            "input_fingerprint": identity["fingerprint"]}


def phase_full(spec, paths, build_dir):
    repo = Path(spec["repo"]).resolve()
    script = repo / "tclient_scripts/verify_tclient.py"
    attempt_dir = Path(tempfile.mkdtemp(prefix="full-", dir=paths["root"]))
    output = attempt_dir / "verification"
    verifier = load_module("release_verifier", script)
    command = [sys.executable, "-X", "utf8", "-I", "-B", str(script), "full", "--repo", str(repo),
               "--build-dir", str(build_dir), "--output-dir", str(output)]
    execution = verifier.run_command(command, repo, attempt_dir / "full.log", timeout=5400)
    require(execution["status"] == "PASS", f"full verification failed; see {attempt_dir}")
    return full_report_evidence(spec, output / "report.json")


def release_cmake_build_command(cmake, build_dir):
    return [str(cmake), "--build", str(build_dir), "--config", "Release", "--target", "game-client", "TClientUpdater",
            "testrunner", "--parallel", "2", "--", "/nr:false", "/p:CL_MPCount=1"]


def phase_build(spec, paths, state):
    cmake = Path("C:/VS2026/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe")
    require(cmake.is_file(), "VS2026 cmake not found")
    verify_mirror_inputs(spec, paths, state, fresh=True)
    build_dir = Path(spec["build_dir"])
    cache_reused = validate_release_build_cache(spec["repo"], build_dir, cmake)
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)
    env = dict(os.environ, MSBUILDDISABLENODEREUSE="1", DOTNET_CLI_USE_MSBUILD_SERVER="0",
               CMAKE_BUILD_PARALLEL_LEVEL="2", CL_MPCount="1")
    subprocess.run(release_cmake_configure_command(cmake, spec["repo"], build_dir),
                   check=True, timeout=600, env=env, creationflags=flags)
    require(validate_release_build_cache(spec["repo"], build_dir, cmake), "configure did not produce a release CMake cache")
    gtest_revision = validate_pinned_gtest_source(build_dir / "googletest-src")
    subprocess.run(release_cmake_build_command(cmake, build_dir),
                   check=True, timeout=3600, env=env, creationflags=flags)
    repo = Path(spec["repo"])
    libs = repo / "ddnet-libs"
    env = {key: value for key, value in env.items() if not key.upper().startswith(("GTEST_", "TESTBRIDGE_"))}
    for sub in ("sqlite3", "curl", "freetype", "opus", "opusfile", "png", "sdl", "zlib"):
        env["PATH"] = str(libs / sub / "windows" / "lib64") + os.pathsep + env["PATH"]
    env["PATH"] = str(build_dir) + os.pathsep + str(build_dir / "Release") + os.pathsep + env["PATH"]
    result = subprocess.run([str(build_dir / "Release" / "testrunner.exe")],
                            capture_output=True, timeout=1800, env=env, cwd=str(repo), creationflags=flags)
    if result.returncode != 0:
        tail = (result.stdout or b"")[-1500:].decode(errors="replace")
        err = (result.stderr or b"")[-1500:].decode(errors="replace")
        raise RuntimeError(f"testrunner failed: {result.returncode}\nSTDOUT:{tail}\nSTDERR:{err}")
    client = build_dir / "Release" / "DDNet.exe"
    data = client.read_bytes()
    verify_mirror_inputs(spec, paths, state, client=data)
    require(f'{spec["version"]}\0'.encode() in data, "client does not embed the release version")
    short = git(repo, "rev-parse", "--short", spec["target_commit"])
    require(short.encode() in data, "client does not embed the release commit")
    return {
        "client_sha256": sha256_of(client),
        "client_size": client.stat().st_size,
        "testrunner": "pass",
        "build_cache_path": str(build_dir),
        "build_cache_reused": cache_reused,
        "gtest_revision": gtest_revision,
    }


def verify_client_phase(state, phase, client_path):
    expected = state.get("phases", {}).get(phase, {}).get("client_sha256")
    require(expected and sha256_of(client_path) == expected, f"client differs from the frozen {phase} phase; rebuild the release")


def phase_stage(spec, paths, state):
    client_path = Path(spec["build_dir"]) / "Release/DDNet.exe"
    verify_client_phase(state, "build", client_path)
    verify_mirror_inputs(spec, paths, state, client=client_path.read_bytes(), fresh=True)
    stage = paths["stage"]
    require(not stage.exists(), f"stage directory already exists: {stage}")
    script = Path(spec["repo"]) / "tclient_scripts" / "prepare_release_stage.py"
    command = [
        sys.executable, "-I", str(script),
        "--build-dir", str(Path(spec["build_dir"]) / "Release"),
        "--runtime-dir", str(Path(spec["build_dir"])),
        "--runtime-dir", str(Path(spec["build_dir"]).parent / "ddnet-libs" / "discord" / "windows" / "lib64"),
        "--runtime-dir", str(Path(spec["build_dir"]).parent / "ddnet-libs" / "vulkan" / "windows" / "lib64"),
        "--output", str(stage),
        "--report", str(paths["stage_inventory"]),
        "--monitor", str(Path(spec["monitor_path"])),
        "--watcher", str(Path(spec["watcher_path"])),
        "--hook-dll", str(Path(spec["hook_dll_path"])),
    ]
    if spec.get("resources_dir"):
        command += ["--resources", str(Path(spec["resources_dir"]))]
    if Path(spec["repo"]).joinpath("data").is_dir():
        command += ["--data-dir", str(Path(spec["repo"]) / "data")]
    subprocess.run(command, check=True, timeout=1800)
    # 递归计数必须是「每个 rglob 命中是否普通文件」；旧写法用 Path(_).name 拼回
    # stage 根目录，嵌套文件全部被判为不存在，1031 个文件会报成 31。
    staged_client = stage / "DDNet.exe"
    verify_client_phase(state, "build", staged_client)
    return {"stage_files": sum(1 for path in stage.rglob("*") if path.is_file()), "client_sha256": sha256_of(staged_client)}


def verify_release_archives_once(assets, update_path, update_files, full_path, full_archive_files):
    """Perform one complete safety/content pass for each output archive."""
    assets.verify_zip_contents(update_path, update_files)
    assets.verify_zip_contents(full_path, full_archive_files)


def phase_package(spec, paths, state):
    receipt = paths["root"] / "local-assets.json"
    destinations = (paths["assets"], paths["full_zip"], receipt)
    require(not any(os.path.lexists(path) for path in destinations), "asset destination already exists")
    with tempfile.TemporaryDirectory(prefix="package-", dir=paths["root"]) as directory:
        pending = tuple(Path(directory) / path.name for path in destinations)
        output, full, pending_receipt = pending
        record = build_package(spec, paths, state, output, full)
        for item in record["assets"]:
            name = item["name"]
            item["path"] = str(paths["full_zip"] if name == full.name else paths["assets"] / name)
        pending_receipt.write_text(json.dumps(record, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

        # Publish the local receipt last; roll back only outputs moved by this attempt.
        moved = []
        try:
            for source, target in zip(pending, destinations):
                require(not os.path.lexists(target), f"asset destination already exists: {target}")
                source.rename(target)
                moved.append((source, target))
        except BaseException:
            for source, target in reversed(moved):
                target.rename(source)
            raise
    return {"assets": record["assets"]}


def build_package(spec, paths, state, output, full):
    repo = Path(spec["repo"])
    version = spec["version"]
    stage = paths["stage"]
    assets = load_module("release_assets", repo / "tclient_scripts" / "make_release_assets.py")
    helper = load_module("release_stage", repo / "tclient_scripts" / "prepare_release_stage.py")
    inventory = helper.validate_stage(stage, paths["stage_inventory"])
    require(Path(inventory["roots"]["monitor"]) == Path(spec["monitor_path"]), "stage monitor origin differs from the spec")
    full_files = assets.collect_files(stage, None)
    full_archive_files = assets.prefix_files(full_files, version)
    update_files = assets.collect_files(stage, assets.UPDATE_DATA_SUBDIRS)
    require({name for name, _ in full_files} == {entry["path"] for entry in inventory["files"]}, "full inventory differs from stage")
    require({name for name, _ in update_files}.issubset({name for name, _ in full_files}), "update package is not a subset")

    for entry in inventory["files"]:
        if entry["path"] in helper.FIRST_PARTY_FILES:
            origin = Path(entry["origin"])
            require(origin.is_file() and assets.sha256_of(origin) == entry["sha256"], "first-party build origin differs: " + entry["path"])

    client_path = stage / "DDNet.exe"
    verify_client_phase(state, "stage", client_path)
    client = client_path.read_bytes()
    mirrors = verify_mirror_inputs(spec, paths, state, client=client, fresh=True)
	# 版本串绑定：previous 从 version 自身推导；末段归零时回退到前段的 .99。
    previous = previous_version(version)
    require(f"{version}\0".encode() in client and f"{previous}\0".encode() not in client, "stage client version is wrong")
    require(git(repo, "rev-parse", "--short", spec["target_commit"]).encode() in client, "stage client lacks the release commit")

    before = signatures(repo, stage, "unsigned")
    after = before
    if spec.get("signed_expected"):
        thumbprint = os.environ.get("TCLIENT_CERT_THUMBPRINT", "")
        require(thumbprint, "TCLIENT_CERT_THUMBPRINT required for signed releases")
        sign = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-File", str(repo / "tclient_scripts" / "windows_sign_release.ps1"), "-Directory", str(stage), "-Mode", "Sign", "-CertificateThumbprint", thumbprint, "-CertificateStoreLocation", "CurrentUser", "-TimestampUrl", spec["timestamp_url"]], capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
        require(sign.returncode == 0, "Authenticode signing failed: " + sign.stderr)
        after = signatures(repo, stage, "signed")

    private_key = assets.load_signing_key(Path(spec["private_key"]))
    metadata = {"product": "TClient", "channel": "stable", "version": version, "platform": "win64"}
    output.mkdir()
    assets.write_zip(update_files, output / assets.ASSET_NAME)
    assets.write_zip(full_archive_files, full)
    for name in ("DDNet.exe", assets.HELPER_NAME):
        shutil.copyfile(stage / name, output / name)
    notes = Path(spec["notes_path"]).read_text(encoding="utf-8").strip()
    manifest = {
        **metadata,
        "asset": assets.ASSET_NAME,
        "size": (output / assets.ASSET_NAME).stat().st_size,
        "sha256": assets.sha256_of(output / assets.ASSET_NAME),
        "notes": notes,
        "helper": {"name": assets.HELPER_NAME, "size": (output / assets.HELPER_NAME).stat().st_size, "sha256": assets.sha256_of(output / assets.HELPER_NAME)},
    }
    manifest_bytes = (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    signature = private_key.sign(manifest_bytes)
    del private_key
    assets.validate_manifest(manifest_bytes, signature, metadata)
    assets.write_manifest_pair(output, (manifest_bytes, signature))
    assets.write_manifest_pair(output / "update", (manifest_bytes, signature))
    pair = assets.verify_release_assets(output, metadata)
    require(pair == (manifest_bytes, signature), "manifest pair mismatch")
    verify_release_archives_once(assets, output / assets.ASSET_NAME, update_files, full, full_archive_files)
    # 签名版 stage 的一方 EXE 字节已被 Authenticode 改写；只在该阶段放行 first-party
    # 差异（build origin 校验已在 package 开头完成）。
    helper.validate_stage(stage, paths["stage_inventory"], allow_first_party_changes=bool(spec.get("signed_expected")))
    record = {
        "version": version,
        "source_commit": spec["target_commit"],
        "source_tree": git(Path(spec["repo"]), "rev-parse", spec["target_commit"] + "^{tree}"),
        "parent": spec["parent_commit"],
        "update_mirrors": mirrors,
        "helper_lock": "passed",
        "assets": [
            {"name": path.name, "path": str(path), "size": path.stat().st_size, "sha256": sha256_of(path)}
            for path in (output / assets.ASSET_NAME, full, output / assets.MANIFEST_NAME, output / assets.MANIFEST_SIG_NAME, output / "DDNet.exe", output / assets.HELPER_NAME)
        ],
        "authenticode_before": before,
        "authenticode_after": after,
    }
    return record


def signatures(root, directory, expected="unsigned"):
    script = Path(root) / "tclient_scripts" / "check_signatures.ps1"  # root here = repo
    require(script.is_file(), f"missing {script}")
    result = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-File", str(script), "-Directory", str(directory), "-Expected", expected], capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)
    require(result.returncode == 0, "Authenticode evidence failed: " + result.stderr)
    return json.loads(result.stdout)


def github_token(repo):
    result = subprocess.run(["git", "-C", str(repo), "credential", "fill"], input=b"protocol=https\nhost=github.com\n\n", capture_output=True, timeout=60)
    require(result.returncode == 0, "git credential fill failed")
    values = dict(line.split(b"=", 1) for line in result.stdout.splitlines() if b"=" in line)
    require(bool(values.get(b"password")), "no GitHub credential available")
    return values[b"password"].decode()


def gh(repo, *args, token, input_text=None):
    require(GH_EXE.is_file(), f"gh.exe not found: {GH_EXE}")
    env = dict(os.environ, GH_HOST="github.com", GH_TOKEN=token, GH_PROMPT_DISABLED="1")
    # gh api 没有 --repo（endpoint 写成 repos/owner/repo/...）；--repo 只对 release 等子命令合法
    cmd = [str(GH_EXE), *args]
    if args[0] != "api":
        cmd += ["--repo", GITHUB_REPO]
    # 必须显式指定 UTF-8。Windows 上 text=True 走 locale（cp936/GBK），中文 payload
    # 会被 GBK 编码后交给 gh，gh 按 UTF-8 解析就报 "Problems parsing JSON"；
    # 读取响应时 GBK 解码同样会在中文字节上抛 UnicodeDecodeError。
    result = subprocess.run(cmd, env=env, capture_output=True, text=True, encoding="utf-8",
                            input=input_text, timeout=300)
    require(result.returncode == 0, "gh failed: " + (result.stderr or result.stdout))
    return result.stdout


def release_body(repo, notes_path):
    """Release 正文的原始文本。

    v1.7.8.61/62 的正文在 GitHub 上是一串 ``\\u2014`` 字面量，根因是旧代码用
    ``json.dumps()``（默认 ensure_ascii=True）拼 ``-F body=...``：中文被转义成
    ``\\uXXXX``，换行被转义成字面 ``\\n``，还多出一层引号，gh 把整串当纯字符串提交。
    现在改为把整个 payload 以 UTF-8 JSON 从 stdin 交给 ``gh api --input -``，
    shell 与参数层都不再参与转义。
    """
    text = Path(notes_path).read_text(encoding="utf-8").strip()
    require(bool(text), "release notes are empty")
    return text


def gh_api_json(repo, endpoint, token, method, payload):
    """以 JSON body 调用 GitHub API，返回解析后的响应。

    正文按原字节提交：``json.dumps(ensure_ascii=False)`` 保证中文与换行保持
    可见字符，``--input -`` 保证不经 shell/argv 二次转义。
    """
    body = json.dumps(payload, ensure_ascii=False)
    out = gh(repo, "api", endpoint, "-X", method, "--input", "-", token=token, input_text=body)
    return json.loads(out) if out.strip() else {}


def gh_api_pages(root, endpoint, token):
    items = []
    page = 1
    while True:
        batch = json.loads(gh(root, "api", f"{endpoint}?per_page=100&page={page}", token=token))
        require(isinstance(batch, list), "unexpected GitHub list response: " + endpoint)
        items.extend(batch)
        if len(batch) < 100:
            return items
        page += 1


def remote_tag_commit(root, tag, token):
    base = f"repos/{GITHUB_REPO}/git/"
    refs = gh_api_pages(root, base + "matching-refs/tags/" + quote(tag, safe=""), token)
    matches = [ref for ref in refs if ref.get("ref") == "refs/tags/" + tag]
    require(len(matches) <= 1, "multiple refs for tag " + tag)
    if not matches:
        return None
    obj = matches[0]["object"]
    seen = set()
    while obj.get("type") == "tag":
        sha = obj["sha"]
        require(sha not in seen and len(seen) < 32, "invalid annotated tag chain: " + tag)
        seen.add(sha)
        obj = json.loads(gh(root, "api", base + "tags/" + sha, token=token))["object"]
    require(obj.get("type") == "commit", "tag does not resolve to a commit: " + tag)
    return obj["sha"]


def verify_release_target(spec, root, release, token, tag_required=False):
    tag = f'v{spec["version"]}'
    require(release.get("tag_name") == tag, "release tag differs from the spec")
    commit = remote_tag_commit(root, tag, token)
    if commit is not None:
        require(commit == spec["target_commit"], "tag commit differs from the frozen target: " + tag)
    else:
        require(not tag_required, "release tag is missing: " + tag)
        target = quote(release.get("target_commitish", ""), safe="")
        require(bool(target), "draft release target is missing")
        resolved = json.loads(gh(root, "api", f"repos/{GITHUB_REPO}/commits/{target}", token=token))
        require(resolved.get("sha") == spec["target_commit"], "draft target differs from the frozen target")


def verify_published_release(root, release, token):
    require(release.get("draft") is False, "release is not published")
    require(release.get("prerelease") is False, "release is a prerelease")
    latest = json.loads(gh(root, "api", f"repos/{GITHUB_REPO}/releases/latest", token=token))
    require(
        latest.get("tag_name") == release.get("tag_name") and latest.get("id") == release.get("id"),
        "release is not /releases/latest",
    )


def verify_remote_assets(root, release_id, frozen, token, complete):
    endpoint = f"repos/{GITHUB_REPO}/releases/{release_id}/assets"
    assets = gh_api_pages(root, endpoint, token)
    names = [asset["name"] for asset in assets]
    require(len(names) == len(set(names)), "duplicate remote asset names")
    require(set(names).issubset(frozen), "unexpected remote assets: " + ", ".join(sorted(set(names) - frozen.keys())))
    if complete:
        require(set(names) == set(frozen), "remote asset set differs from the frozen package")
    for asset in assets:
        record = frozen[asset["name"]]
        require(asset["size"] == record["size"], "remote asset size differs: " + asset["name"])
        digest = asset.get("digest")
        if not digest:
            # Older GitHub assets may lack digest metadata; hash the bytes instead.
            result = subprocess.run([str(GH_EXE), "api", f'repos/{GITHUB_REPO}/releases/assets/{asset["id"]}', "-H", "Accept: application/octet-stream"], env=dict(os.environ, GH_TOKEN=token, GH_HOST="github.com"), capture_output=True, timeout=1800)
            require(result.returncode == 0, "remote asset download failed: " + asset["name"])
            require(len(result.stdout) == record["size"], "remote asset download size differs: " + asset["name"])
            digest = "sha256:" + hashlib.sha256(result.stdout).hexdigest()
        require(digest == "sha256:" + record["sha256"], "remote asset digest differs: " + asset["name"])
    return set(names)


def phase_publish(spec, paths, state):
    root = paths["root"]
    assets_record = json.loads((root / "local-assets.json").read_text(encoding="utf-8-sig"))
    require(assets_record.get("version") == spec["version"] and assets_record.get("source_commit") == spec["target_commit"], "frozen package belongs to a different release or commit")
    records = assets_record["assets"]
    frozen = {record["name"]: record for record in records}
    require(bool(frozen) and len(frozen) == len(records), "empty or duplicate frozen asset names")
    expected_assets = set(release_asset_names(spec["version"]))
    require(set(frozen) == expected_assets, "frozen asset names differ from the six-asset release contract")
    asset_paths = {name: Path(record["path"]) for name, record in frozen.items()}
    require("DDNet.exe" in asset_paths, "frozen package lacks DDNet.exe")
    for name, path in asset_paths.items():
        require(path.name == name and path.is_file(), "packaged asset path differs or is missing: " + name)
        require(path.stat().st_size == frozen[name]["size"] and sha256_of(path) == frozen[name]["sha256"], "packaged asset differs from the frozen package record: " + name)
    mirrors = verify_mirror_inputs(spec, paths, state, client=asset_paths["DDNet.exe"].read_bytes(), fresh=False)
    require(assets_record.get("update_mirrors") == mirrors, "packaged assets do not match the frozen mirror probe")
    token = github_token(Path(spec["repo"]))
    tag = f'v{spec["version"]}'
    endpoint = f"repos/{GITHUB_REPO}/releases"
    existing = [release for release in gh_api_pages(root, endpoint, token) if release.get("tag_name") == tag]
    require(len(existing) <= 1, "multiple releases for tag " + tag)
    release = existing[0] if existing else {"tag_name": tag, "target_commitish": spec["target_commit"], "draft": True, "prerelease": False}
    if existing and release.get("draft") is False:
        # Refuse stale, prerelease, or otherwise non-latest releases before any publish/sync step.
        verify_published_release(root, release, token)
    else:
        require(release.get("draft") is True, "existing release has no explicit draft status")
        require(release.get("prerelease") is False, "release is a prerelease")
    verify_release_target(spec, root, release, token, tag_required=not release.get("draft"))
    if release.get("draft"):
        verify_mirror_inputs(spec, paths, state, fresh=True)
    if not existing:
        release = gh_api_json(root, endpoint, token, "POST", {
            "tag_name": tag,
            "target_commitish": spec["target_commit"],
            "name": f'TClient-v{spec["version"]}',
            "draft": True,
            "prerelease": False,
            "body": release_body(root, spec["notes_path"]),
        })
        require(release.get("draft") is True, "new release was not created as a draft")
        require(release.get("prerelease") is False, "release is a prerelease")
        verify_release_target(spec, root, release, token)
    release_id = release["id"]
    present = verify_remote_assets(root, release_id, frozen, token, complete=not release["draft"])
    if release["draft"]:
        for name, path in asset_paths.items():
            if name in present:
                continue
            require(path.stat().st_size == frozen[name]["size"] and sha256_of(path) == frozen[name]["sha256"], "packaged asset changed before upload: " + name)
            upload = subprocess.run([str(GH_EXE), "release", "upload", tag, "--repo", GITHUB_REPO, str(path)], env=dict(os.environ, GH_TOKEN=token, GH_HOST="github.com"), capture_output=True, text=True, encoding="utf-8", timeout=1800)
            require(upload.returncode == 0, f"asset upload failed: {name}: " + upload.stderr)
        verify_release_target(spec, root, release, token)
        verify_remote_assets(root, release_id, frozen, token, complete=True)
        publish = subprocess.run([str(GH_EXE), "release", "edit", tag, "--repo", GITHUB_REPO, "--draft=false", "--latest"], env=dict(os.environ, GH_TOKEN=token, GH_HOST="github.com"), capture_output=True, text=True, encoding="utf-8", timeout=300)
        require(publish.returncode == 0, "publishing the release failed: " + publish.stderr)
        published = json.loads(gh(root, "api", f"repos/{GITHUB_REPO}/releases/tags/{tag}", token=token))
        verify_published_release(root, published, token)
    state["remote_digests"] = {name: record["sha256"] for name, record in frozen.items()}
    return {"release_id": release_id, "published": True}


def phase_master_sync(spec, paths, state):
    # 用仓库内参数化的脚本；脚本自身幂等：master 已带同一对清单/签名时只回读
    # 并写记录，不会二次推送。
    # 审计修复（2026-11-20 P3）：删掉 work_root 下克隆的首选分支——将来出现
    # 旧克隆会静默用错版本的 sync 脚本。
    script_path = Path(spec["repo"]) / "tclient_scripts" / "sync_master_manifest.py"
    require(script_path.is_file(), f"missing {script_path}")
    command = [
        sys.executable, "-I", str(script_path),
        "--root", str(paths["root"]),
        "--assets", str(paths["assets"]),
        "--tag", f'v{spec["version"]}',
        "--version", spec["version"],
        "--target", spec["target_commit"],
        "--parent", spec["parent_commit"],
        "--repo", str(spec["repo"]),
    ]
    if spec.get("expected_master"):
        command += ["--expected-master", spec["expected_master"]]
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", timeout=900)
    require(result.returncode == 0, "master manifest sync failed: " + result.stdout[-2000:] + result.stderr[-2000:])
    return json.loads(result.stdout) if result.stdout.strip().startswith("{") else {"synced": True}


LOCAL_PHASES = ("preflight", "mirror_probe", "build", "stage", "package")
PUBLISH_PHASES = ("publish", "master_sync")
PHASES = LOCAL_PHASES + PUBLISH_PHASES


def validate_resume_state(state):
    completed = state.get("completed", [])
    require(completed == list(PHASES[:len(completed)]), "release state uses an incompatible phase order; start a new build with mirror_probe")
    require(all(phase in state.get("phases", {}) for phase in completed), "release state is missing completed phase evidence")


def measure_phase(action):
    started = datetime.now(timezone.utc)
    tick = time.monotonic()
    try:
        result, error = action(), None
    except Exception as exc:
        result, error = None, exc
    return result, error, make_phase_attempt(started, datetime.now(timezone.utc), time.monotonic() - tick,
                                             "FAIL" if error else "PASS",
                                             type(error).__name__ if error else None, str(error) if error else None)


def finish_phase(phase, outcome, state, state_path):
    result, error, attempt = outcome
    state.setdefault("phase_attempts", {}).setdefault(phase, []).append(attempt)
    if error is None:
        state.setdefault("phases", {})[phase] = result
        if phase != "full":
            state.setdefault("completed", []).append(phase)
    save_state(state_path, state)
    elapsed = attempt["elapsed_seconds"]
    if error is not None:
        print(f"[failed] {phase} {elapsed:.3f}s ({attempt['error_type']})", flush=True)
        raise error
    print(f"[done] {phase} {elapsed:.3f}s", flush=True)


def run_release_phases(spec, paths, plan, state, state_path, full_build_dir):
    completed = set(state.get("completed", []))
    need_full = full_build_dir is not None and "full" not in state.get("phases", {})
    for phase in plan:
        if need_full and phase not in ("preflight", "mirror_probe"):
            print("[phase] full", flush=True)
            finish_phase("full", measure_phase(lambda: phase_full(spec, paths, full_build_dir)), state, state_path)
            need_full = False
        if phase in completed:
            print(f"[skip] {phase}")
            continue
        print(f"[phase] {phase}", flush=True)
        action = lambda: globals()[f"phase_{phase}"](spec, paths, state)
        if phase == "mirror_probe" and need_full:
            with ThreadPoolExecutor(max_workers=1) as executor:
                mirror = executor.submit(measure_phase, action)
                try:
                    print("[phase] full", flush=True)
                    finish_phase("full", measure_phase(lambda: phase_full(spec, paths, full_build_dir)), state, state_path)
                    need_full = False
                finally:
                    finish_phase("mirror_probe", mirror.result(), state, state_path)
        else:
            if phase == "build" and full_build_dir is not None:
                require(git(Path(spec["repo"]), "rev-parse", "HEAD") == spec["target_commit"]
                        and not git(Path(spec["repo"]), "status", "--porcelain=v1", "--untracked-files=all"),
                        "source candidate changed before release build")
            finish_phase(phase, measure_phase(action), state, state_path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("run",))
    parser.add_argument("--spec", required=True)
    parser.add_argument("--publish", action="store_true", help="create and publish the GitHub release after local verification")
    parser.add_argument("--dry-run", action="store_true", help="preflight only; no build, no secrets, no writes")
    parser.add_argument("--resume", action="store_true", help="reuse an existing state file and skip completed phases")
    parser.add_argument("--full-build-dir", type=Path,
                        help="run the complete verifier using this separate OFF cache while probing mirrors")
    args = parser.parse_args()

    spec_path = Path(args.spec)
    spec_bytes = spec_path.read_bytes()
    spec = json.loads(spec_bytes.decode("utf-8-sig"))
    for key in REQUIRED_SPEC_KEYS:
        require(key in spec, f"spec missing key: {key}")
    for key, default in OPTIONAL_SPEC_DEFAULTS.items():
        spec.setdefault(key, default)
    publish = args.publish or spec.get("publish")

    version_suffix = spec["version"].replace(".", "")  # 1.7.8.60 -> 17860（沿用 v17859-stage 命名惯例）
    root = Path(spec["work_root"]) / f"release-{version_suffix}"
    paths = {
        "root": root,
        "stage": Path(spec["work_root"]) / f"v{version_suffix}-stage",
        "assets": Path(spec["work_root"]) / f"v{version_suffix}-assets",
        "full_zip": Path(spec["work_root"]) / full_zip_name(spec["version"]),
        "stage_inventory": root / "stage-inventory.json",
    }
    plan = list(LOCAL_PHASES) + (list(PUBLISH_PHASES) if publish else [])

    if args.dry_run:
        phase_preflight(spec, paths, {})
        print(json.dumps({"dry_run": True, "phases_planned": plan}, indent=2))
        return 0

    state_path = root / "orchestrator-state.json"
    existing = state_path.is_file()
    require(not existing or args.resume, "existing release evidence; use --resume with the original arguments")
    full_build_dir = args.full_build_dir.resolve() if args.full_build_dir else None
    binding = None
    if full_build_dir is not None:
        repo = Path(spec["repo"]).resolve()
        require(not root.resolve().is_relative_to(repo), "release reports must be outside the source repository")
        binding = full_release_binding(spec, full_build_dir)
        binding["spec_sha256"] = hashlib.sha256(spec_bytes).hexdigest()
        require(not publish, "the full release workflow stages assets locally; publish them through the Release MCP")
    state = json.loads(state_path.read_text(encoding="utf-8-sig")) if args.resume and existing else {}
    if args.resume:
        validate_resume_state(state)
        if existing:
            require(state.get("full_binding") == binding, "resume requires the original spec and full build directory")
        if binding is not None and existing:
            require(git(repo, "rev-parse", "HEAD") == spec["target_commit"]
                    and not git(repo, "status", "--porcelain=v1", "--untracked-files=all"),
                    "cannot resume with a different or dirty source candidate")
            evidence = state.get("phases", {}).get("full")
            if evidence is not None:
                report_path = Path(evidence["report"]).resolve()
                require(report_path.is_relative_to(root.resolve()) and full_report_evidence(spec, report_path) == evidence,
                        "saved full verification evidence is missing or changed")
            else:
                require("build" not in state.get("completed", []), "release state lacks required full verification evidence")
        if "mirror_probe" in state.get("completed", []):
            verify_mirror_inputs(spec, paths, state, fresh=False)

    root.mkdir(parents=True, exist_ok=True)
    if binding is not None:
        state["full_binding"] = binding
    run_release_phases(spec, paths, plan, state, state_path, full_build_dir)

    timings = {}
    for phase in (*PHASES, "full"):
        attempts = state.get("phase_attempts", {}).get(phase, [])
        if attempts:
            timings[phase] = {
                "attempts": len(attempts),
                "total_elapsed_seconds": round(sum(item.get("elapsed_seconds", 0.0) for item in attempts), 3),
                "latest_elapsed_seconds": attempts[-1].get("elapsed_seconds"),
                "latest_status": attempts[-1].get("status"),
            }
    print(json.dumps({"phases": state.get("phases", {}), "phase_timings": timings}, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except RuntimeError as error:
        print("RELEASE FAILED:", error, file=sys.stderr)
        sys.exit(1)
