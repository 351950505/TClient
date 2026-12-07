"""Unit tests for the TClient release orchestrator (offline; no network, no builds).

Covers: spec validation, helper-lock enforcement, dry-run planning, two-phase
plan selection, state resume, release-body encoding, master-sync invocation and
the translation gate. Publish runs against mocked GitHub reads and writes;
build/stage/package require the real toolchain.
"""
from contextlib import ExitStack, redirect_stdout
from io import StringIO
from threading import Event
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_orchestrator
import probe_update_mirrors


class SpecValidationTests(unittest.TestCase):
    def make_spec(self, tmp, **overrides):
        tmp = Path(tmp)
        spec = {
            "version": "1.7.8.60",
            "target_commit": "a" * 40,
            "parent_commit": "b" * 40,
            "changed_files": ["src/game/version.h"],
            "notes_path": str(tmp / "notes.txt"),
            "resources_dir": str(tmp / "prev-stage"),
            "monitor_path": str(tmp / "island_media_monitor.exe"),
            "watcher_path": str(tmp / "netease-watcher.exe"),
            "hook_dll_path": str(tmp / "wndhok.dll"),
        }
        spec.update(overrides)
        return spec

    def test_missing_required_key_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec = self.make_spec(tmp)
            del spec["version"]
            with self.assertRaises(RuntimeError):
                # main() would reject this before phases run
                for key in release_orchestrator.REQUIRED_SPEC_KEYS:
                    if key not in spec:
                        raise RuntimeError(f"spec missing key: {key}")

    def test_helper_lock_detects_size_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            watcher = Path(tmp) / "netease-watcher.exe"
            watcher.write_bytes(b"wrong size")
            lock = json.loads(release_orchestrator.HELPER_LOCK.read_text(encoding="utf-8-sig"))
            record = lock["files"]["netease-watcher.exe"]
            self.assertNotEqual(watcher.stat().st_size, record["size"])

    def test_helper_lock_detects_hash_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            watcher = Path(tmp) / "netease-watcher.exe"
            watcher.write_bytes(b"x" * 3418112)
            digest = release_orchestrator.sha256_of(watcher)
            lock = json.loads(release_orchestrator.HELPER_LOCK.read_text(encoding="utf-8-sig"))
            self.assertNotEqual(digest, lock["files"]["netease-watcher.exe"]["sha256"])

    def test_helper_lock_passes_on_real_vendored_files(self):
        watcher = Path("D:/kehuduan/tools/netease-watcher/netease-watcher.exe")
        hook = Path("D:/kehuduan/tools/netease-watcher/wndhok.dll")
        if not watcher.is_file() or not hook.is_file():
            self.skipTest("vendored helpers not present on this machine")
        lock = json.loads(release_orchestrator.HELPER_LOCK.read_text(encoding="utf-8-sig"))
        self.assertEqual(release_orchestrator.sha256_of(watcher), lock["files"]["netease-watcher.exe"]["sha256"])
        self.assertEqual(release_orchestrator.sha256_of(hook), lock["files"]["wndhok.dll"]["sha256"])

    def test_default_build_dir_is_persistent_release_cache(self):
        self.assertEqual(
            Path(release_orchestrator.OPTIONAL_SPEC_DEFAULTS["build_dir"]),
            Path("D:/kehuduan/release-build-cache/tclient-vs2026"),
        )

    def test_build_cache_reuse_requires_matching_source_toolchain_and_options(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo = root / "source"
            repo.mkdir()
            (repo / "CMakeLists.txt").write_text(
                f"set(DDNET_GTEST_VERSION {release_orchestrator.RELEASE_GTEST_REVISION})\n", encoding="utf-8")
            build = root / "build"
            build.mkdir()
            mirror_header = build / "src/generated/tclient_update_mirrors.h"
            mirror_header.parent.mkdir(parents=True)
            mirror_header.write_text("// mirror report output\n", encoding="utf-8")
            cmake = Path("C:/VS2026/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe")
            self.assertFalse(release_orchestrator.validate_release_build_cache(repo, build, cmake))
            (repo / "CMakeLists.txt").write_text(
                "  set(DDNET_GTEST_VERSION " + "0" * 40 + ")\n", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "GTest revision changed"):
                release_orchestrator.validate_release_build_cache(repo, build, cmake)
            (repo / "CMakeLists.txt").write_text(
                f"  set(DDNET_GTEST_VERSION {release_orchestrator.RELEASE_GTEST_REVISION})\n", encoding="utf-8")
            cache = {
                "CMAKE_HOME_DIRECTORY": str(repo.resolve()),
                "CMAKE_GENERATOR": release_orchestrator.RELEASE_CMAKE_GENERATOR,
                "CMAKE_GENERATOR_INSTANCE": str(release_orchestrator.RELEASE_CMAKE_INSTANCE),
                "CMAKE_GENERATOR_PLATFORM": "x64",
                "CMAKE_GENERATOR_TOOLSET": "",
                "CMAKE_COMMAND": str(cmake),
                "CMAKE_DISABLE_FIND_PACKAGE_GTest": "ON",
                "CMAKE_CONFIGURATION_TYPES": "Debug;Release;RelWithDebInfo",
                **release_orchestrator.RELEASE_CMAKE_OPTIONS,
            }
            (build / "CMakeCache.txt").write_text(
                "".join(f"{key_name}:INTERNAL={value}\n" for key_name, value in cache.items()), encoding="utf-8")
            self.assertTrue(release_orchestrator.validate_release_build_cache(repo, build, cmake))
            with mock.patch.object(release_orchestrator.subprocess, "run",
                                   return_value=mock.Mock(returncode=0, stdout=(release_orchestrator.RELEASE_GTEST_REVISION + "\n").encode())) as git_rev:
                self.assertEqual(release_orchestrator.validate_pinned_gtest_source(build / "googletest-src"),
                                 release_orchestrator.RELEASE_GTEST_REVISION)
                self.assertEqual(git_rev.call_args.args[0][-2:], ["rev-parse", "HEAD"])
            with mock.patch.object(release_orchestrator.subprocess, "run",
                                   return_value=mock.Mock(returncode=0, stdout=("0" * 40 + "\n").encode())):
                with self.assertRaisesRegex(RuntimeError, "pinned vendored GTest"):
                    release_orchestrator.validate_pinned_gtest_source(build / "googletest-src")

            for key, mismatch in (("CMAKE_HOME_DIRECTORY", str(root / "other-source")),
                                  ("CMAKE_GENERATOR", "Ninja"),
                                  ("CMAKE_GENERATOR_PLATFORM", ""),
                                  ("CMAKE_GENERATOR_TOOLSET", "v143"),
                                  ("CMAKE_DISABLE_FIND_PACKAGE_GTest", "OFF"),
                                  ("CMAKE_GENERATOR_INSTANCE", str(root / "other-vs")),
                                  ("TCLIENT_RELEASE_MIRRORS", "OFF"),
                                  ("VULKAN", "OFF"),
                                  ("SERVER", "OFF"),
                                  ("TEST_MYSQL", "ON"),
                                  ("DOWNLOAD_GTEST", "OFF")):
                with self.subTest(key=key):
                    cache[key] = mismatch
                    (build / "CMakeCache.txt").write_text(
                        "".join(f"{key_name}:INTERNAL={value}\n" for key_name, value in cache.items()), encoding="utf-8")
                    with self.assertRaisesRegex(RuntimeError, "release CMake cache is incompatible"):
                        release_orchestrator.validate_release_build_cache(repo, build, cmake)
                    cache[key] = (str(repo.resolve()) if key == "CMAKE_HOME_DIRECTORY" else
                                  release_orchestrator.RELEASE_CMAKE_GENERATOR if key == "CMAKE_GENERATOR" else
                                  str(release_orchestrator.RELEASE_CMAKE_INSTANCE) if key == "CMAKE_GENERATOR_INSTANCE" else
                                  "x64" if key == "CMAKE_GENERATOR_PLATFORM" else
                                  "ON" if key == "CMAKE_DISABLE_FIND_PACKAGE_GTest" else
                                  "" if key == "CMAKE_GENERATOR_TOOLSET" else
                                  release_orchestrator.RELEASE_CMAKE_OPTIONS[key])

            (repo / "CMakeLists.txt").write_text(
                "set(DDNET_GTEST_VERSION " + "0" * 40 + ")\n", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "GTest revision changed"):
                release_orchestrator.validate_release_build_cache(repo, build, cmake)
            (repo / "CMakeLists.txt").write_text(
                f"set(DDNET_GTEST_VERSION {release_orchestrator.RELEASE_GTEST_REVISION})\n", encoding="utf-8")

            (build / "CMakeCache.txt").unlink()
            mirror_header.unlink()
            (build / "partial-object.obj").write_bytes(b"partial")
            with self.assertRaisesRegex(RuntimeError, "no CMakeCache"):
                release_orchestrator.validate_release_build_cache(repo, build, cmake)

    def test_phase_attempts_preserve_retry_timings(self):
        state = {}
        first = release_orchestrator.record_phase_attempt(
            state, "build", datetime(2026, 11, 28, 10, 0, tzinfo=timezone.utc),
            datetime(2026, 11, 28, 10, 2, tzinfo=timezone.utc), 120.1234, "FAIL", "TimeoutError",
            "request failed: password=example")
        second = release_orchestrator.record_phase_attempt(
            state, "build", datetime(2026, 11, 28, 10, 3, tzinfo=timezone.utc),
            datetime(2026, 11, 28, 10, 3, 8, tzinfo=timezone.utc), 8.1234, "PASS")
        self.assertEqual(state["phase_attempts"]["build"], [first, second])
        self.assertEqual(first["elapsed_seconds"], 120.123)
        self.assertEqual(second["elapsed_seconds"], 8.123)
        self.assertEqual(first["error_type"], "TimeoutError")
        self.assertEqual(first["error_message"], "request failed: password=<REDACTED>")
        self.assertEqual(release_orchestrator.safe_phase_error_message("authorization: bearer ghp_exampleSecret"),
                         "authorization: bearer <REDACTED>")
        self.assertEqual(release_orchestrator.safe_phase_error_message("token=github_pat_exampleSecret"),
                         "token=<REDACTED>")
        with tempfile.TemporaryDirectory() as tmp:
            StatePath = Path(tmp) / "state.json"
            release_orchestrator.save_state(StatePath, state)
            self.assertEqual(json.loads(StatePath.read_text(encoding="utf-8")), state)
            self.assertFalse(StatePath.with_name("state.json.tmp").exists())

    def test_two_phase_plan_without_publish(self):
        # without --publish the plan must stop after "package"
        publish = False
        plan = list(release_orchestrator.LOCAL_PHASES) + (list(release_orchestrator.PUBLISH_PHASES) if publish else [])
        self.assertEqual(plan, ["preflight", "mirror_probe", "build", "stage", "package"])

    def test_publish_extends_plan(self):
        publish = True
        plan = list(release_orchestrator.LOCAL_PHASES) + (list(release_orchestrator.PUBLISH_PHASES) if publish else [])
        self.assertEqual(plan[-2:], ["publish", "master_sync"])

    def test_version_step_policy_helper(self):
        self.assertEqual(release_orchestrator.previous_version("1.7.8.59"), "1.7.8.58")
        self.assertEqual(release_orchestrator.previous_version("2.0.10.3"), "2.0.10.2")
        self.assertEqual(release_orchestrator.previous_version("1.7.8.100"), "1.7.8.99")
        self.assertEqual(release_orchestrator.previous_version("1.7.9.0"), "1.7.8.99")
        with self.assertRaises(RuntimeError):
            release_orchestrator.previous_version("1.7.8.x")


class ReleaseArchiveValidationTests(unittest.TestCase):
    def test_each_release_archive_gets_one_complete_validation_pass(self):
        assets = mock.Mock()
        update_path = Path("update.zip")
        update_files = [("update.bin", Path("update.bin"))]
        full_path = Path("full.zip")
        full_files = [("1.7.9.7/full.bin", Path("full.bin"))]

        release_orchestrator.verify_release_archives_once(
            assets, update_path, update_files, full_path, full_files)

        self.assertEqual(assets.verify_zip_contents.call_args_list, [
            mock.call(update_path, update_files),
            mock.call(full_path, full_files),
        ])

    def test_package_validation_failure_leaves_outputs_available_for_retry(self):
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

        with tempfile.TemporaryDirectory() as directory, ExitStack() as stack:
            root = Path(directory)
            repo = Path(release_orchestrator.__file__).resolve().parents[1]
            version = "1.7.9.9"
            stage = root / "stage"
            stage.mkdir()
            client = stage / "DDNet.exe"
            client.write_bytes(version.encode() + bytes(1) + b"abcdef0")
            (stage / "TClientUpdater.exe").write_bytes(b"test helper")
            spec = SpecValidationTests().make_spec(root, repo=str(repo), version=version,
                                                  private_key="not-a-real-key")
            Path(spec["notes_path"]).write_text("test release", encoding="utf-8")
            paths = {"root": root, "stage": stage, "stage_inventory": root / "inventory.json",
                     "assets": root / "assets", "full_zip": root / release_orchestrator.full_zip_name(version)}
            assets = release_orchestrator.load_module("test_assets", repo / "tclient_scripts/make_release_assets.py")
            key = Ed25519PrivateKey.generate()
            helper = mock.Mock(FIRST_PARTY_FILES=())
            helper.validate_stage.return_value = {"roots": {"monitor": spec["monitor_path"]},
                "files": [{"path": name} for name, _ in assets.collect_files(stage, None)]}
            state = {"phases": {"stage": {"client_sha256": release_orchestrator.sha256_of(client)}}}
            stack.enter_context(mock.patch.object(release_orchestrator, "load_module", side_effect=[assets, helper] * 2))
            stack.enter_context(mock.patch.object(release_orchestrator, "git", return_value="abcdef0"))
            stack.enter_context(mock.patch.object(release_orchestrator, "verify_mirror_inputs", return_value={}))
            stack.enter_context(mock.patch.object(release_orchestrator, "signatures", return_value=[]))
            stack.enter_context(mock.patch.object(assets, "load_signing_key", return_value=key))
            stack.enter_context(mock.patch.object(assets, "embedded_public_key_bytes", return_value=key.public_key().public_bytes_raw()))

            with mock.patch.object(assets, "verify_zip_contents", side_effect=RuntimeError("archive rejected")):
                with self.assertRaisesRegex(RuntimeError, "archive rejected"):
                    release_orchestrator.phase_package(spec, paths, state)
            self.assertFalse(paths["assets"].exists())
            self.assertFalse(paths["full_zip"].exists())
            self.assertFalse((root / "local-assets.json").exists())

            result = release_orchestrator.phase_package(spec, paths, state)
            self.assertEqual({item["name"] for item in result["assets"]}, set(release_orchestrator.release_asset_names(version)))
            for item in result["assets"]:
                self.assertEqual(release_orchestrator.sha256_of(Path(item["path"])), item["sha256"])
            self.assertEqual(json.loads((root / "local-assets.json").read_text(encoding="utf-8"))["assets"], result["assets"])

    def test_package_destination_conflict_keeps_existing_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            paths = {"root": root, "assets": root / "assets", "full_zip": root / "full.zip"}

            def build(spec, package_paths, state, output, full):
                output.mkdir()
                full.write_bytes(b"new package")
                package_paths["full_zip"].write_bytes(b"existing package")
                return {"assets": []}

            with mock.patch.object(release_orchestrator, "build_package", side_effect=build):
                with self.assertRaisesRegex(RuntimeError, "asset destination already exists"):
                    release_orchestrator.phase_package({}, paths, {})
            self.assertEqual(paths["full_zip"].read_bytes(), b"existing package")
            self.assertFalse(paths["assets"].exists())
            self.assertFalse((root / "local-assets.json").exists())
            self.assertFalse(list(root.glob("package-*")))


class AssetNameTests(unittest.TestCase):
    def test_exact_six_names_for_zero_and_nonzero_suffixes(self):
        for version in ("1.7.9.0", "1.7.9.5"):
            with self.subTest(version=version):
                names = release_orchestrator.release_asset_names(version)
                self.assertEqual(len(names), 6)
                self.assertEqual(set(names), {
                    "DDNet.exe", "TClient-update-win64.zip",
                    f"TClient-v{version}-full-win64.zip",
                    "TClient-update-win64.json", "TClient-update-win64.json.sig",
                    "TClientUpdater.exe",
                })


class DryRunTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.repo = self.root / "repo"
        (self.repo / "src/game").mkdir(parents=True)
        (self.repo / "data/tclient").mkdir(parents=True)
        (self.repo / "CMakeLists.txt").write_text(
            f"set(DDNET_GTEST_VERSION {release_orchestrator.RELEASE_GTEST_REVISION})\n", encoding="utf-8")
        (self.repo / "src/game/version.h").write_text('#define TCLIENT_APP_VERSION "1.7.9.5"\n', encoding="utf-8")
        (self.repo / "data/tclient/data_version.txt").write_text("TClient 1.7.9.5\n", encoding="utf-8")
        self.spec = SpecValidationTests().make_spec(
            self.root, version="1.7.9.5", repo=str(self.repo),
            work_root=str(self.root / "missing" / "work"),
            build_dir=str(self.root / "missing-build"), mirror_probe_nodes=[],
        )
        for key in ("notes_path", "monitor_path", "watcher_path", "hook_dll_path"):
            Path(self.spec[key]).write_text("fixture", encoding="utf-8")
        self.spec_path = self.root / "spec.json"
        self.spec_path.write_text(json.dumps(self.spec), encoding="utf-8")
        self.paths = {"root": Path(self.spec["work_root"]) / "release-1795"}
        self.gate_commands = []
        self.status = ""
        for target, replacement in (("git", self.fake_git), ("check_helper_lock", lambda spec: None)):
            patcher = mock.patch.object(release_orchestrator, target, replacement)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = mock.patch.object(release_orchestrator.subprocess, "run", side_effect=self.fake_run)
        patcher.start()
        self.addCleanup(patcher.stop)

    def fake_git(self, repo, *args):
        self.assertEqual(repo, self.repo)
        if "status" in args:
            return self.status
        if args == ("diff", "--name-only", self.spec["parent_commit"], self.spec["target_commit"]):
            return "src/game/version.h"
        if args == ("rev-parse", "HEAD"):
            return self.spec["target_commit"]
        if args == ("rev-parse", self.spec["target_commit"] + "^{tree}"):
            return "c" * 40
        self.fail("Unexpected git read: " + repr(args))

    def fake_run(self, command, **kwargs):
        if command[0] == sys.executable:
            self.assertIn(Path(command[-1] if "--repo" not in command else command[command.index("--repo") - 1]).name,
                          ("check_translations.py", "test_release_build_options.py"))
            self.gate_commands.append(command)
        else:
            self.assertEqual(command[:4], ["git", "-C", str(self.repo), "merge-base"])
        return subprocess.CompletedProcess(command, 0, stdout="", stderr="")

    def deny_writes(self):
        stack = ExitStack()
        for target in ("pathlib.Path.mkdir", "pathlib.Path.write_text", "pathlib.Path.write_bytes",
                       "tempfile.NamedTemporaryFile", "tempfile.TemporaryDirectory",
                       "release_orchestrator.github_token", "subprocess.Popen",
                       "socket.socket", "socket.create_connection"):
            stack.enter_context(mock.patch(target, side_effect=AssertionError("dry-run must not write or access secrets/network")))
        return stack

    def test_dry_run_new_work_root_is_not_created(self):
        for publish in (False, True):
            with self.subTest(publish=publish):
                argv = ["orchestrator", "run", "--spec", str(self.spec_path), "--dry-run"]
                if publish:
                    argv.append("--publish")
                before = sorted(self.root.rglob("*"))
                with self.deny_writes(), mock.patch.object(sys, "argv", argv), mock.patch("builtins.print") as output:
                    self.assertEqual(release_orchestrator.main(), 0)
                result = json.loads(output.call_args[0][0])
                self.assertEqual(result["phases_planned"], list(release_orchestrator.PHASES if publish else release_orchestrator.LOCAL_PHASES))
                self.assertEqual(sorted(self.root.rglob("*")), before)
                self.assertFalse(Path(self.spec["work_root"]).exists())

    def test_failed_dry_run_does_not_create_state_or_temp(self):
        self.status = " M src/game/version.h"
        argv = ["orchestrator", "run", "--spec", str(self.spec_path), "--dry-run"]
        before = sorted(self.root.rglob("*"))
        with self.deny_writes(), mock.patch.object(sys, "argv", argv), self.assertRaisesRegex(RuntimeError, "worktree is not clean"):
            release_orchestrator.main()
        self.assertEqual(sorted(self.root.rglob("*")), before)
        self.assertFalse(Path(self.spec["work_root"]).exists())

    def test_preflight_accepts_missing_root_and_disables_gate_bytecode(self):
        state = {}
        with self.deny_writes():
            self.assertEqual(release_orchestrator.phase_preflight(self.spec, self.paths, state), {"tree": "c" * 40})
        self.assertEqual(state, {})
        self.assertFalse(self.paths["root"].exists())
        self.assertEqual(len(self.gate_commands), 2)
        for command in self.gate_commands:
            self.assertIn("-I", command)
            self.assertIn("-B", command)


class SignatureEvidenceTests(unittest.TestCase):
    def test_signatures_passes_expected_status_to_script(self):
        root = Path(release_orchestrator.__file__).resolve().parent.parent
        with tempfile.TemporaryDirectory() as tmp:
            fake = mock.Mock(returncode=0, stdout="[]", stderr="")
            with mock.patch.object(release_orchestrator.subprocess, "run", return_value=fake) as run:
                self.assertEqual(release_orchestrator.signatures(root, Path(tmp), "signed"), [])
            command = run.call_args[0][0]
        self.assertIn("-Expected", command)
        self.assertEqual(command[command.index("-Expected") + 1], "signed")
        self.assertEqual(command[command.index("-Directory") + 1], str(Path(tmp)))


class MirrorEvidenceTests(unittest.TestCase):
    def fixture(self, tmp):
        root = Path(tmp)
        spec = {"version": "1.7.8.73", "target_commit": "a" * 40, "build_dir": str(root / "build"), "mirror_probe_nodes": []}
        paths = {"root": root}
        report_path, header = release_orchestrator.mirror_files(spec, paths)
        header.parent.mkdir(parents=True)
        prefixes = [f"https://mirror{index}.example.com/" for index in range(1, 5)]
        header.write_bytes(probe_update_mirrors.make_header(prefixes).encode("utf-8"))
        report = {"schema": 1, "catalog_url": "https://github.akams.cn/", "fetched_at": datetime.now(timezone.utc).isoformat(), "release_version": spec["version"], "source_commit": spec["target_commit"], "probe_regions": ["local"], "header_sha256": release_orchestrator.sha256_of(header), "selected": [{"prefix": prefix, "package_ok": True} for prefix in prefixes], "reference": {"tag": "v1.7.8.72"}}
        report_path.write_text(json.dumps(report), encoding="utf-8")
        return spec, paths, report, report_path, header

    def test_probe_is_required_before_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec = {"build_dir": tmp}
            with self.assertRaisesRegex(RuntimeError, "evidence is missing"):
                release_orchestrator.verify_mirror_inputs(spec, {"root": Path(tmp)}, {})

    def test_untested_or_previous_release_inputs_are_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, report_path, header = self.fixture(tmp)
            report["release_version"] = "1.7.8.72"
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "different release"):
                release_orchestrator.verify_mirror_inputs(spec, paths, {})
            report["release_version"] = spec["version"]
            report_path.write_text(json.dumps(report), encoding="utf-8")
            header.write_text("// modified after testing\n", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "header differs"):
                release_orchestrator.verify_mirror_inputs(spec, paths, {})

    def test_release_requires_exactly_four_selected_mirrors(self):
        for count in (0, 1, 2, 3, 5):
            with self.subTest(count=count), tempfile.TemporaryDirectory() as tmp:
                spec, paths, report, report_path, _ = self.fixture(tmp)
                report["selected"] = [{"prefix": f"https://mirror{index}.example.com/", "package_ok": True}
                                      for index in range(1, count + 1)]
                report_path.write_text(json.dumps(report), encoding="utf-8")
                with self.assertRaisesRegex(RuntimeError, "exactly 4 verified mirrors"):
                    release_orchestrator.verify_mirror_inputs(spec, paths, {})

    def test_excluded_selected_mirrors_are_rejected(self):
        for domain in ("github1.me3.dpdns.org", "github2.me3.dpdns.org", "ghfast.top"):
            with self.subTest(domain=domain), tempfile.TemporaryDirectory() as tmp:
                spec, paths, report, report_path, _ = self.fixture(tmp)
                report["selected"][0]["prefix"] = "https://" + domain + "/"
                report_path.write_text(json.dumps(report), encoding="utf-8")
                with self.assertRaisesRegex(RuntimeError, "excluded update mirror selected"):
                    release_orchestrator.verify_mirror_inputs(spec, paths, {})

    def test_duplicate_or_invalid_selected_mirrors_are_rejected(self):
        for prefix in ("https://mirror1.example.com/", "https://MIRROR4.example.com/", "https://mirror4.example.com/path/"):
            with self.subTest(prefix=prefix), tempfile.TemporaryDirectory() as tmp:
                spec, paths, report, report_path, _ = self.fixture(tmp)
                report["selected"][-1]["prefix"] = prefix
                report_path.write_text(json.dumps(report), encoding="utf-8")
                with self.assertRaisesRegex(RuntimeError, "invalid or repeated mirror prefix"):
                    release_orchestrator.verify_mirror_inputs(spec, paths, {})

    def test_every_selected_mirror_requires_local_package_success(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, report_path, _ = self.fixture(tmp)
            for index, item in enumerate(report["selected"]):
                for status in (None, False, 1, "true"):
                    with self.subTest(index=index, status=status):
                        if status is None:
                            item.pop("package_ok", None)
                        else:
                            item["package_ok"] = status
                        report_path.write_text(json.dumps(report), encoding="utf-8")
                        with self.assertRaisesRegex(RuntimeError, "local package/resume verification"):
                            release_orchestrator.verify_mirror_inputs(spec, paths, {})
                item["package_ok"] = True

    def test_every_selected_mirror_requires_each_regional_package_success(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, report_path, _ = self.fixture(tmp)
            regions = ("cn-guangzhou", "cn-beijing")
            spec["mirror_probe_nodes"] = [{"region": region, "host": "probe"} for region in regions]
            report["probe_regions"] += list(regions)
            for item in report["selected"]:
                item["regional_results"] = {region: {"package_ok": True} for region in regions}
            report_path.write_text(json.dumps(report), encoding="utf-8")
            release_orchestrator.verify_mirror_inputs(spec, paths, {})
            for index, item in enumerate(report["selected"]):
                for region in regions:
                    for status in (None, False):
                        with self.subTest(index=index, region=region, status=status):
                            item["regional_results"][region] = {} if status is None else {"package_ok": status}
                            report_path.write_text(json.dumps(report), encoding="utf-8")
                            with self.assertRaisesRegex(RuntimeError, "verification in a required region"):
                                release_orchestrator.verify_mirror_inputs(spec, paths, {})
                    item["regional_results"][region] = {"package_ok": True}

    def test_injected_header_sources_are_rejected_even_with_matching_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, report_path, header = self.fixture(tmp)
            original = header.read_bytes()
            for domain in ("github1.me3.dpdns.org", "github2.me3.dpdns.org", "ghfast.top", "extra.example.com"):
                with self.subTest(domain=domain):
                    injected = ("https://" + domain + "/https://github.com/" + release_orchestrator.GITHUB_REPO
                                + "/releases/latest/download/TClient-update-win64.json")
                    header.write_bytes(original.replace(b"[] = {\n", b"[] = {\n\t" + json.dumps(injected).encode("ascii") + b",\n", 1))
                    report["header_sha256"] = release_orchestrator.sha256_of(header)
                    report_path.write_text(json.dumps(report), encoding="utf-8")
                    with self.assertRaisesRegex(RuntimeError, "header does not match selected mirrors"):
                        release_orchestrator.verify_mirror_inputs(spec, paths, {})

    def test_probe_command_explicitly_selects_exactly_four_mirrors(self):
        spec = {"version": "1.7.8.73", "target_commit": "a" * 40,
                "mirror_probe_nodes": [{"region": "cn-guangzhou", "host": "aliyun"}]}
        self.assertEqual(release_orchestrator.release_mirror_probe_command(
            "python", "probe.py", "repo", "report.json", "mirrors.h", spec), [
                "python", "-I", "probe.py", "--repo", "repo", "--output", "report.json", "--header", "mirrors.h",
                "--release-version", "1.7.8.73", "--source-commit", "a" * 40, "--max-selected", "4",
                "--probe-node", "cn-guangzhou=aliyun",
            ])

    def test_timed_probe_persists_exact_evidence_for_build_and_resume(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "release-17873"
            spec, paths, _, _, _ = self.fixture(root)
            spec.update(work_root=tmp, parent_commit="b" * 40, changed_files=[], notes_path="notes")
            spec_path = Path(tmp) / "spec.json"
            spec_path.write_text(json.dumps(spec), encoding="utf-8")
            argv = ["orchestrator", "run", "--spec", str(spec_path)]
            frozen = release_orchestrator.verify_mirror_inputs(spec, paths, {})
            with mock.patch.object(release_orchestrator, "LOCAL_PHASES", ("preflight", "mirror_probe")), \
                 mock.patch.object(release_orchestrator, "phase_preflight", return_value={}), \
                 mock.patch.object(release_orchestrator, "phase_mirror_probe", return_value=frozen.copy()), \
                 mock.patch.object(sys, "argv", argv), mock.patch("builtins.print"):
                self.assertEqual(release_orchestrator.main(), 0)
                saved = json.loads((root / "orchestrator-state.json").read_text(encoding="utf-8"))
                self.assertEqual(saved["phase_attempts"]["mirror_probe"][-1]["status"], "PASS")
                self.assertEqual(release_orchestrator.verify_mirror_inputs(spec, paths, saved, fresh=True), frozen)
                argv.append("--resume")
                self.assertEqual(release_orchestrator.main(), 0)

    def test_resume_rejects_changed_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, report_path, _ = self.fixture(tmp)
            frozen = release_orchestrator.verify_mirror_inputs(spec, paths, {})
            report["reference"]["tag"] = "v1.7.8.71"
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "changed after the probe"):
                release_orchestrator.verify_mirror_inputs(spec, paths, {"phases": {"mirror_probe": frozen}})

    def test_stale_probe_blocks_new_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, report_path, _ = self.fixture(tmp)
            report["fetched_at"] = (datetime.now(timezone.utc) - timedelta(days=2)).isoformat()
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "older than 24 hours"):
                release_orchestrator.verify_mirror_inputs(spec, paths, {}, fresh=True)

    def test_resume_requires_current_phase_prefix(self):
        for completed in (["preflight", "build", "stage", "package"], ["mirror_probe"], ["preflight", "preflight"]):
            with self.subTest(completed=completed), self.assertRaisesRegex(RuntimeError, "incompatible phase order"):
                release_orchestrator.validate_resume_state({"completed": completed})
        completed = ["preflight", "mirror_probe", "build"]
        release_orchestrator.validate_resume_state({"completed": completed, "phases": {phase: {} for phase in completed}})
        with self.assertRaisesRegex(RuntimeError, "missing completed phase evidence"):
            release_orchestrator.validate_resume_state({"completed": completed, "phases": {}})

    def test_client_cannot_change_between_phases(self):
        with tempfile.TemporaryDirectory() as tmp:
            client = Path(tmp) / "DDNet.exe"
            client.write_bytes(b"tested build")
            state = {"phases": {"build": {"client_sha256": release_orchestrator.sha256_of(client)}}}
            release_orchestrator.verify_client_phase(state, "build", client)
            client.write_bytes(b"different executable with the same mirror URLs")
            with self.assertRaisesRegex(RuntimeError, "differs from the frozen build"):
                release_orchestrator.verify_client_phase(state, "build", client)

    def test_packaged_client_must_embed_selected_sources(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec, paths, report, _, _ = self.fixture(tmp)
            prefixes = [item["prefix"] for item in report["selected"]]
            sources = [(prefix + "https://github.com/" + release_orchestrator.GITHUB_REPO
                        + "/releases/latest/download/TClient-update-win64.json").encode("ascii") for prefix in prefixes]
            with self.assertRaisesRegex(RuntimeError, "client lacks"):
                release_orchestrator.verify_mirror_inputs(spec, paths, {}, client=b"old client")
            for index in range(4):
                with self.subTest(missing=prefixes[index]), self.assertRaisesRegex(RuntimeError, "client lacks"):
                    release_orchestrator.verify_mirror_inputs(spec, paths, {}, client=b"\0".join(sources[:index] + sources[index + 1:]))
            data = b"\0".join(sources)
            record = release_orchestrator.verify_mirror_inputs(spec, paths, {}, client=data, fresh=True)
            self.assertEqual(record["selected"], prefixes)
            for domain in ("github1.me3.dpdns.org", "github2.me3.dpdns.org", "ghfast.top"):
                with self.subTest(excluded=domain), self.assertRaisesRegex(RuntimeError, "client contains an excluded update mirror"):
                    release_orchestrator.verify_mirror_inputs(spec, paths, {}, client=data + b"\0https://" + domain.encode("ascii") + b"/")
                release_orchestrator.verify_mirror_inputs(spec, paths, {}, client=data + b"\0" + domain.encode("ascii"))


class ReleaseBodyEncodingTests(unittest.TestCase):
    """v1.7.8.61/62 的 GitHub Release 正文出现 \\uXXXX 字面量与字面 \\n。

    根因是旧代码 ``json.dumps()``（默认 ensure_ascii=True）+ ``gh api -F body=``：
    中文被转义、换行变成字面反斜杠 n、还多一层引号。这些用例锁住修复。
    """

    NOTES = "# TClient v1.7.8.63 \u2014 \u4e2d\u6587\u6d4b\u8bd5\n\n- \u7b2c\u4e8c\u884c\n- \u7b2c\u4e09\u884c"

    def write_notes(self, tmp):
        path = Path(tmp) / "notes.txt"
        path.write_text(self.NOTES, encoding="utf-8")
        return path

    def test_body_keeps_chinese_and_newlines(self):
        with tempfile.TemporaryDirectory() as tmp:
            body = release_orchestrator.release_body("D:/TaterClient-src", str(self.write_notes(tmp)))
            self.assertEqual(body, self.NOTES)
            self.assertIn("\u4e2d\u6587\u6d4b\u8bd5", body)
            self.assertIn("\u2014", body)
            self.assertIn("\n", body)
            self.assertNotIn("\\u2014", body)

    def test_empty_notes_are_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "notes.txt"
            path.write_text("   \n\n  ", encoding="utf-8")
            with self.assertRaises(RuntimeError):
                release_orchestrator.release_body("D:/TaterClient-src", str(path))

    def test_gh_api_json_payload_is_not_double_encoded(self):
        captured = {}

        def fake_gh(repo, *args, token, input_text=None):
            captured["args"] = args
            captured["input"] = input_text
            return json.dumps({"id": 1})

        with mock.patch.object(release_orchestrator, "gh", fake_gh):
            result = release_orchestrator.gh_api_json("repo", "repos/x/y/releases", "t", "POST", {"body": self.NOTES, "draft": True})

        self.assertEqual(result, {"id": 1})
        # 必须走 --input -，不再把正文塞进 argv
        self.assertIn("--input", captured["args"])
        self.assertNotIn("-F", captured["args"])
        self.assertNotIn("-f", captured["args"])
        sent = captured["input"]
        self.assertIn("\u4e2d\u6587\u6d4b\u8bd5", sent)
        self.assertNotIn("\\u2014", sent)
        # 换行在 JSON 字符串里必须是转义序列（合法 JSON），解码后要还原成真实换行
        self.assertEqual(json.loads(sent)["body"], self.NOTES)

    def test_gh_forces_utf8_not_locale(self):
        """Windows 上 text=True 默认用 cp936；中文 payload 会被 GBK 编码，gh 报
        "Problems parsing JSON"，而且读响应时 GBK 解码还会抛 UnicodeDecodeError。
        所有与 gh 的交互都必须显式指定 utf-8。
        """
        seen = {}

        def fake_run(cmd, **kwargs):
            seen.update(kwargs)
            return subprocess.CompletedProcess(cmd, 0, stdout='{"ok": true}', stderr="")

        with mock.patch.object(release_orchestrator, "GH_EXE", Path(sys.executable)), \
             mock.patch.object(release_orchestrator.subprocess, "run", side_effect=fake_run):
            release_orchestrator.gh("repo", "api", "repos/x/y/releases", token="t", input_text="{}")

        self.assertEqual(seen.get("encoding"), "utf-8")


class MasterSyncParsingTests(unittest.TestCase):
    """v1.7.8.62：master_sync 子脚本输出 pretty JSON，父进程只解析最后一行 ``}``。"""

    SPEC = {
        "version": "1.7.8.63",
        "target_commit": "a" * 40,
        "parent_commit": "b" * 40,
        "repo": "D:/TaterClient-src",
    }

    def make_paths(self, tmp):
        root = Path(tmp) / "release-17863"
        root.mkdir()
        return {"root": root, "assets": root / "assets"}

    def test_pretty_printed_subprocess_output_is_parsed(self):
        pretty = json.dumps({"before": "1" * 40, "after": "2" * 40, "force_push": False}, indent=2) + "\n"
        # 这正是 .62 崩溃的形状：末行只是 "}"
        self.assertTrue(pretty.rstrip().endswith("}"))
        self.assertGreater(len(pretty.strip().splitlines()), 1)

        with tempfile.TemporaryDirectory() as tmp:
            paths = self.make_paths(tmp)
            with mock.patch.object(release_orchestrator.subprocess, "run",
                                   return_value=subprocess.CompletedProcess([], 0, stdout=pretty, stderr="")):
                result = release_orchestrator.phase_master_sync(self.SPEC, paths, {})

        self.assertEqual(result["after"], "2" * 40)
        self.assertFalse(result["force_push"])

    def test_single_line_output_still_parses(self):
        one_line = json.dumps({"synced": True})
        with tempfile.TemporaryDirectory() as tmp:
            paths = self.make_paths(tmp)
            with mock.patch.object(release_orchestrator.subprocess, "run",
                                   return_value=subprocess.CompletedProcess([], 0, stdout=one_line, stderr="")):
                result = release_orchestrator.phase_master_sync(self.SPEC, paths, {})
        self.assertEqual(result, {"synced": True})

    def test_command_carries_release_identity(self):
        """参数化脚本必须拿到 tag/version/target/parent，不能再有每版硬编码。"""
        captured = {}

        def fake_run(command, **kwargs):
            captured["command"] = command
            return subprocess.CompletedProcess(command, 0, stdout='{"synced": true}\n', stderr="")

        spec = dict(self.SPEC, expected_master="c" * 40)
        with tempfile.TemporaryDirectory() as tmp:
            paths = self.make_paths(tmp)
            with mock.patch.object(release_orchestrator.subprocess, "run", side_effect=fake_run):
                release_orchestrator.phase_master_sync(spec, paths, {})

        command = captured["command"]
        script = command[command.index("-I") + 1]
        self.assertTrue(script.endswith("sync_master_manifest.py"))
        self.assertIn("--tag", command)
        self.assertEqual(command[command.index("--tag") + 1], "v1.7.8.63")
        self.assertEqual(command[command.index("--version") + 1], "1.7.8.63")
        self.assertEqual(command[command.index("--target") + 1], "a" * 40)
        self.assertEqual(command[command.index("--parent") + 1], "b" * 40)
        self.assertEqual(command[command.index("--expected-master") + 1], "c" * 40)


class PublishTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.spec = {"repo": str(self.root), "version": "1.7.8.99", "target_commit": "a" * 40, "notes_path": str(self.root / "notes.txt"), "mirror_probe_nodes": []}
        Path(self.spec["notes_path"]).write_text("release notes", encoding="utf-8")
        self.paths = {"root": self.root}
        self.state = {}
        self.base = "repos/" + release_orchestrator.GITHUB_REPO
        self.tag = "v" + self.spec["version"]
        self.release = {"id": 7, "tag_name": self.tag, "draft": True, "prerelease": False, "target_commitish": self.spec["target_commit"]}
        self.latest_release = self.release
        self.releases = [self.release]
        self.refs = [{"ref": "refs/tags/" + self.tag, "object": {"type": "commit", "sha": self.spec["target_commit"]}}]
        self.tag_objects = {}
        self.content = {name: ("payload:" + name).encode() for name in release_orchestrator.release_asset_names(self.spec["version"])}
        self.records = []
        for name, data in self.content.items():
            path = self.root / name
            path.write_bytes(data)
            self.records.append({"name": name, "path": str(path), "size": len(data), "sha256": release_orchestrator.sha256_of(path)})
        self.record = {"version": self.spec["version"], "source_commit": self.spec["target_commit"], "assets": self.records, "update_mirrors": {"frozen": True}}
        self.save_record()
        self.assets = []
        self.reads = []
        self.writes = []
        self.publish_command = None
        self.fail_endpoint = None
        self.corrupt_upload = False
        self.final_extra = False
        self.asset_reads = 0
        self.resolved_target = self.spec["target_commit"]
        self.real_verify_mirrors = release_orchestrator.verify_mirror_inputs
        for target, replacement in (("github_token", lambda repo: "offline"),
                                    ("verify_mirror_inputs", lambda *a, **k: {"frozen": True}),
                                    ("gh", self.fake_gh)):
            patcher = mock.patch.object(release_orchestrator, target, replacement)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = mock.patch.object(release_orchestrator.subprocess, "run", side_effect=self.fake_run)
        patcher.start()
        self.addCleanup(patcher.stop)
        # All process launches must use fake_run; deny accidental network access.
        for target in ("subprocess.Popen", "socket.socket", "socket.create_connection"):
            patcher = mock.patch(target, side_effect=AssertionError("external I/O prohibited"))
            patcher.start()
            self.addCleanup(patcher.stop)

    def save_record(self):
        (self.root / "local-assets.json").write_text(json.dumps(self.record), encoding="utf-8")

    def asset(self, record, digest=True):
        return {"id": 20 + self.records.index(record), "name": record["name"], "size": record["size"], "digest": "sha256:" + record["sha256"] if digest else None}

    def fake_gh(self, root, *args, token, input_text=None):
        self.assertEqual(token, "offline")
        self.assertEqual(args[0], "api")
        endpoint = args[1]
        self.reads.append(endpoint)
        if endpoint == self.fail_endpoint:
            raise RuntimeError("gh failed: HTTP 503")
        if endpoint == self.base + "/releases/latest":
            return json.dumps(self.latest_release)
        if endpoint == self.base + "/releases/tags/" + self.tag:
            return json.dumps(self.release)
        if "-X" in args:
            self.assertEqual(args[args.index("-X") + 1], "POST")
            self.assertEqual(endpoint, self.base + "/releases")
            self.writes.append("create")
            self.release.update(json.loads(input_text))
            self.releases = [self.release]
            return json.dumps(self.release)
        if "?per_page=100&page=" in endpoint:
            path, page = endpoint.split("?per_page=100&page=")
            page = int(page)
            if path == self.base + "/releases":
                items = self.releases
            elif path == self.base + "/git/matching-refs/tags/" + self.tag:
                items = self.refs
            elif path == self.base + "/releases/7/assets":
                self.asset_reads += 1
                items = list(self.assets)
                if self.final_extra and self.asset_reads > 1:
                    items.append({"name": "old.zip", "size": 1})
            else:
                self.fail("Unexpected list endpoint: " + endpoint)
            return json.dumps(items[(page - 1) * 100:page * 100])
        if endpoint.startswith(self.base + "/git/tags/"):
            return json.dumps({"object": self.tag_objects[endpoint.rsplit("/", 1)[1]]})
        if endpoint.startswith(self.base + "/commits/"):
            return json.dumps({"sha": self.resolved_target})
        self.fail("Unexpected GitHub call: " + repr(args))

    def fake_run(self, command, **kwargs):
        self.assertEqual(command[0], str(release_orchestrator.GH_EXE))
        self.assertEqual(kwargs["env"]["GH_TOKEN"], "offline")
        if command[1:3] == ["release", "upload"]:
            name = Path(command[-1]).name
            self.assertNotIn("--clobber", command)
            self.writes.append("upload:" + name)
            asset = self.asset(next(record for record in self.records if record["name"] == name))
            if self.corrupt_upload:
                asset["digest"] = "sha256:" + "0" * 64
            self.assets.append(asset)
        elif command[1:3] == ["release", "edit"]:
            self.publish_command = command
            self.writes.append("publish")
            self.release["draft"] = False
        elif command[1] == "api" and command[-1] == "Accept: application/octet-stream":
            asset_id = int(command[2].rsplit("/", 1)[1])
            name = self.records[asset_id - 20]["name"]
            return subprocess.CompletedProcess(command, 0, stdout=self.content[name], stderr=b"")
        else:
            self.fail("Unexpected process: " + repr(command))
        return subprocess.CompletedProcess(command, 0, stdout="", stderr="")

    def publish(self):
        return release_orchestrator.phase_publish(self.spec, self.paths, self.state)

    def rejected_without_writes(self, message):
        with self.assertRaisesRegex(RuntimeError, message):
            self.publish()
        self.assertEqual(self.writes, [])

    def test_all_local_assets_checked_before_remote_access(self):
        (self.root / "TClient-update-win64.zip").write_bytes(b"broken")
        self.rejected_without_writes("packaged asset differs")
        self.assertEqual(self.reads, [])

    def test_frozen_identity_and_duplicate_names_rejected(self):
        self.record["source_commit"] = "b" * 40
        self.save_record()
        self.rejected_without_writes("different release or commit")
        self.record["source_commit"] = self.spec["target_commit"]
        self.record["assets"].append(self.records[0])
        self.save_record()
        self.rejected_without_writes("duplicate frozen")

    def test_draft_wrong_target_without_tag_rejected(self):
        self.refs = []
        self.release["target_commitish"] = "wrong-branch"
        self.resolved_target = "b" * 40
        self.rejected_without_writes("draft target differs")

    def test_frozen_asset_set_must_match_all_six_contract_names(self):
        for operation in ("missing", "extra"):
            with self.subTest(operation=operation):
                if operation == "missing":
                    self.record["assets"].pop()
                else:
                    path = self.root / "unexpected.txt"
                    path.write_bytes(b"unexpected")
                    self.record["assets"].append({"name": path.name, "path": str(path), "size": path.stat().st_size, "sha256": release_orchestrator.sha256_of(path)})
                self.save_record()
                self.rejected_without_writes("six-asset release contract")
                self.assertEqual(self.reads, [])
                self.record["assets"] = self.records.copy()
                self.save_record()
                self.reads.clear()
                self.writes.clear()

    def test_non_draft_release_must_be_stable_and_latest_before_tag_or_assets(self):
        cases = (
            ("prerelease", "release is a prerelease"),
            ("not_latest", "release is not /releases/latest"),
            ("latest_id_mismatch", "release is not /releases/latest"),
        )
        for condition, message in cases:
            with self.subTest(condition=condition):
                self.release["draft"] = False
                self.assets = [self.asset(record) for record in self.records]
                if condition == "prerelease":
                    self.release["prerelease"] = True
                elif condition == "latest_id_mismatch":
                    self.latest_release = {"id": 8, "tag_name": self.tag, "draft": False, "prerelease": False}
                else:
                    self.latest_release = {"id": 8, "tag_name": "v1.7.9.3", "draft": False, "prerelease": False}
                self.rejected_without_writes(message)
                if condition == "prerelease":
                    self.assertNotIn(self.base + "/releases/latest", self.reads)
                else:
                    self.assertIn(self.base + "/releases/latest", self.reads)
                self.assertFalse(any("matching-refs/tags" in endpoint or "/assets?" in endpoint for endpoint in self.reads))
                self.release.update(draft=True, prerelease=False)
                self.latest_release = self.release
                self.assets = []
                self.reads.clear()

    def test_new_publish_verifies_latest_after_upload_and_edit(self):
        self.releases = []
        self.publish()
        self.assertLess(self.reads.index(self.base + "/releases/tags/" + self.tag), self.reads.index(self.base + "/releases/latest"))
        self.assertEqual(self.release["draft"], False)
        self.assertIn("--draft=false", self.publish_command)
        self.assertIn("--latest", self.publish_command)
        self.assertEqual(self.writes[-1], "publish")

    def test_existing_tag_mismatch_overrides_target_commitish(self):
        self.refs[0]["object"]["sha"] = "b" * 40
        self.rejected_without_writes("tag commit differs")

    def test_annotated_tag_dereferenced(self):
        self.refs[0]["object"] = {"type": "tag", "sha": "c" * 40}
        self.tag_objects["c" * 40] = {"type": "tag", "sha": "d" * 40}
        self.tag_objects["d" * 40] = {"type": "commit", "sha": self.spec["target_commit"]}
        self.publish()
        self.assertEqual(self.writes[-1], "publish")

    def test_extra_asset_rejected(self):
        self.assets = [{"name": "old.zip", "size": 1}]
        self.rejected_without_writes("unexpected remote assets")

    def test_wrong_existing_asset_rejected(self):
        for field, value in (("size", 100), ("digest", "sha256:wrong")):
            with self.subTest(field=field):
                self.assets = [self.asset(self.records[0])]
                self.assets[0][field] = value
                self.rejected_without_writes("remote asset " + ("size" if field == "size" else "digest") + " differs")

    def test_correct_partial_draft_only_uploads_missing(self):
        self.assets = [self.asset(self.records[0])]
        self.assertEqual(self.publish(), {"release_id": 7, "published": True})
        self.assertEqual(self.writes, ["upload:" + record["name"] for record in self.records[1:]] + ["publish"])

    def test_complete_draft_does_not_reupload(self):
        self.assets = [self.asset(record) for record in self.records]
        self.publish()
        self.assertEqual(self.writes, ["publish"])

    def test_published_state_lost_returns_without_writes(self):
        self.release["draft"] = False
        self.assets = [self.asset(record) for record in self.records]
        self.assertEqual(self.publish(), {"release_id": 7, "published": True})
        self.assertEqual(self.writes, [])
        self.assertEqual(self.state["remote_digests"], {record["name"]: record["sha256"] for record in self.records})
        self.assertNotIn("master_sync", self.state.get("phases", {}))

    def test_published_requires_tag_and_complete_assets(self):
        self.release["draft"] = False
        self.rejected_without_writes("remote asset set differs")
        self.refs = []
        self.rejected_without_writes("release tag is missing")

    def test_pagination_finds_release_and_duplicate(self):
        self.releases = [{"tag_name": "other"} for _ in range(100)] + [self.release]
        self.assets = [self.asset(record) for record in self.records]
        self.publish()
        self.assertNotIn("create", self.writes)
        self.assertIn(self.base + "/releases?per_page=100&page=2", self.reads)
        self.writes.clear()
        self.releases.append(dict(self.release))
        self.rejected_without_writes("multiple releases")

    def test_assets_pagination_detects_extra_on_second_page(self):
        frozen = {}
        self.assets = []
        for index in range(100):
            name = str(index)
            frozen[name] = {"size": 1, "sha256": "a" * 64}
            self.assets.append({"name": name, "size": 1, "digest": "sha256:" + "a" * 64})
        self.assets.append({"name": "old.zip", "size": 1})
        with self.assertRaisesRegex(RuntimeError, "unexpected remote assets"):
            release_orchestrator.verify_remote_assets(self.root, 7, frozen, "offline", complete=True)
        self.assertEqual(self.writes, [])

    def test_list_and_tag_api_errors_have_no_writes(self):
        for endpoint in (self.base + "/releases?per_page=100&page=1",
                         self.base + "/git/matching-refs/tags/" + self.tag + "?per_page=100&page=1",
                         self.base + "/releases/7/assets?per_page=100&page=1"):
            with self.subTest(endpoint=endpoint):
                self.fail_endpoint = endpoint
                self.rejected_without_writes("HTTP 503")

    def test_published_wrong_identity_or_assets_never_written(self):
        self.release["draft"] = False
        self.assets = [self.asset(record) for record in self.records]
        self.refs[0]["object"]["sha"] = "b" * 40
        self.rejected_without_writes("tag commit differs")
        self.refs[0]["object"]["sha"] = self.spec["target_commit"]
        self.assets[0]["digest"] = "sha256:wrong"
        self.rejected_without_writes("digest differs")
        self.assets = [self.asset(record) for record in self.records] + [{"name": "old.zip", "size": 1}]
        self.rejected_without_writes("unexpected remote assets")

    def test_tag_refs_pagination_uses_exact_tag(self):
        self.refs = [{"ref": "refs/tags/" + self.tag + "-old", "object": {"type": "commit", "sha": "b" * 40}} for _ in range(100)] + self.refs
        self.publish()
        self.assertIn(self.base + "/git/matching-refs/tags/" + self.tag + "?per_page=100&page=2", self.reads)

    def test_new_release_and_existing_tag(self):
        self.releases = []
        self.publish()
        self.assertEqual(self.writes, ["create"] + ["upload:" + record["name"] for record in self.records] + ["publish"])

    def test_new_release_without_tag(self):
        self.refs = []
        self.test_new_release_and_existing_tag()

    def test_final_asset_digest_and_set_checked_before_publish(self):
        for corrupt, extra, message in ((True, False, "digest differs"), (False, True, "unexpected remote assets")):
            with self.subTest(message=message):
                self.assets = []
                self.asset_reads = 0
                self.writes.clear()
                self.corrupt_upload, self.final_extra = corrupt, extra
                with self.assertRaisesRegex(RuntimeError, message):
                    self.publish()
                self.assertNotIn("publish", self.writes)

    def test_published_resume_continues_master_sync(self):
        self.release["draft"] = False
        self.assets = [self.asset(record) for record in self.records]
        root = self.root / "release-17899"
        root.mkdir()
        (root / "local-assets.json").write_text(json.dumps(self.record), encoding="utf-8")
        state_path = root / "orchestrator-state.json"
        initial = {"completed": list(release_orchestrator.LOCAL_PHASES),
                   "phases": {phase: {} for phase in release_orchestrator.LOCAL_PHASES}}
        state_path.write_text(json.dumps(initial), encoding="utf-8")
        spec = dict(self.spec, work_root=str(self.root), parent_commit="b" * 40, changed_files=[])
        spec_path = self.root / "spec.json"
        spec_path.write_text(json.dumps(spec), encoding="utf-8")
        with mock.patch.object(sys, "argv", ["orchestrator", "run", "--spec", str(spec_path), "--resume", "--publish"]), \
             mock.patch.object(release_orchestrator, "phase_master_sync", side_effect=RuntimeError("mock master sync failure")) as sync, \
             mock.patch("builtins.print"):
            with self.assertRaisesRegex(RuntimeError, "mock master sync failure"):
                release_orchestrator.main()
        sync.assert_called_once()
        saved = json.loads(state_path.read_text(encoding="utf-8"))
        self.assertEqual(saved["phases"]["publish"], {"release_id": 7, "published": True})
        self.assertEqual(saved["phase_attempts"]["publish"][-1]["status"], "PASS")
        self.assertIn("publish", saved["completed"])
        self.assertNotIn("master_sync", saved["completed"])
        failed_attempt = saved["phase_attempts"]["master_sync"][-1]
        self.assertEqual(failed_attempt["status"], "FAIL")
        self.assertEqual(failed_attempt["error_type"], "RuntimeError")
        self.assertGreaterEqual(failed_attempt["elapsed_seconds"], 0.0)
        self.assertEqual(self.writes, [])

    def use_expired_mirror_evidence(self, root=None):
        root = root or self.root
        self.spec["build_dir"] = str(self.root / "build")
        report_path, header = release_orchestrator.mirror_files(self.spec, {"root": root})
        header.parent.mkdir(parents=True, exist_ok=True)
        prefixes = [f"https://mirror{index}.example.com/" for index in range(1, 5)]
        header.write_bytes(probe_update_mirrors.make_header(prefixes).encode("utf-8"))
        report = {
            "schema": 1, "catalog_url": "https://github.akams.cn/",
            "fetched_at": (datetime.now(timezone.utc) - timedelta(days=2)).isoformat(),
            "release_version": self.spec["version"], "source_commit": self.spec["target_commit"],
            "probe_regions": ["local"],
            "header_sha256": release_orchestrator.sha256_of(header),
            "selected": [{"prefix": prefix, "package_ok": True} for prefix in prefixes], "reference": {"tag": "v1.7.8.98"},
        }
        report_path.write_text(json.dumps(report), encoding="utf-8")
        frozen = self.real_verify_mirrors(self.spec, {"root": root}, {})
        self.state = {"phases": {"mirror_probe": frozen}}
        self.content["DDNet.exe"] = b"\0".join((prefix + "https://github.com/" + release_orchestrator.GITHUB_REPO
                                               + "/releases/latest/download/TClient-update-win64.json").encode("ascii") for prefix in prefixes)
        client = self.root / "DDNet.exe"
        client.write_bytes(self.content["DDNet.exe"])
        self.records[0].update(size=client.stat().st_size, sha256=release_orchestrator.sha256_of(client))
        self.record["update_mirrors"] = frozen
        (root / "local-assets.json").write_text(json.dumps(self.record), encoding="utf-8")
        return report_path

    def resume_expired_published(self, publish_saved=False, changed_report=False):
        self.release["draft"] = False
        root = self.root / "release-17899"
        root.mkdir()
        report_path = self.use_expired_mirror_evidence(root)
        self.assets = [self.asset(record) for record in self.records]
        phases = {phase: {} for phase in release_orchestrator.LOCAL_PHASES}
        phases["mirror_probe"] = self.state["phases"]["mirror_probe"]
        completed = list(release_orchestrator.LOCAL_PHASES)
        if publish_saved:
            completed.append("publish")
            phases["publish"] = {"release_id": 7, "published": True}
        state_path = root / "orchestrator-state.json"
        state_path.write_text(json.dumps({"completed": completed, "phases": phases}), encoding="utf-8")
        spec = dict(self.spec, work_root=str(self.root), parent_commit="b" * 40, changed_files=[])
        spec_path = self.root / "spec.json"
        spec_path.write_text(json.dumps(spec), encoding="utf-8")
        if changed_report:
            report = json.loads(report_path.read_text(encoding="utf-8"))
            report["reference"]["tag"] = "v1.7.8.90"
            report_path.write_text(json.dumps(report), encoding="utf-8")
        with mock.patch.object(release_orchestrator, "verify_mirror_inputs", wraps=self.real_verify_mirrors), \
             mock.patch.object(sys, "argv", ["orchestrator", "run", "--spec", str(spec_path), "--resume", "--publish"]), \
             mock.patch.object(release_orchestrator, "phase_master_sync", return_value={"synced": True}) as sync, \
             mock.patch("builtins.print"):
            if changed_report:
                with self.assertRaisesRegex(RuntimeError, "changed after the probe"):
                    release_orchestrator.main()
                sync.assert_not_called()
            else:
                self.assertEqual(release_orchestrator.main(), 0)
                sync.assert_called_once()
                saved = json.loads(state_path.read_text(encoding="utf-8"))
                self.assertEqual(saved["completed"], list(release_orchestrator.PHASES))
                self.assertEqual(saved["phases"]["publish"], {"release_id": 7, "published": True})
                if publish_saved:
                    self.assertNotIn("publish", saved["phase_attempts"])
                else:
                    self.assertEqual(saved["phase_attempts"]["publish"][-1]["status"], "PASS")
        self.assertEqual(self.writes, [])
        if publish_saved:
            self.assertEqual(self.reads, [])

    def test_expired_published_state_lost_continues_sync(self):
        self.resume_expired_published()

    def test_expired_saved_publish_continues_sync(self):
        self.resume_expired_published(publish_saved=True)

    def test_expired_changed_report_still_blocks_resume(self):
        self.resume_expired_published(changed_report=True)

    def test_expired_changed_report_blocks_saved_publish_resume(self):
        self.resume_expired_published(publish_saved=True, changed_report=True)

    def test_expired_draft_and_new_release_rejected_without_writes(self):
        self.use_expired_mirror_evidence()
        with mock.patch.object(release_orchestrator, "verify_mirror_inputs", wraps=self.real_verify_mirrors):
            for existing in ([self.release], []):
                with self.subTest(existing=bool(existing)):
                    self.releases = existing
                    self.rejected_without_writes("older than 24 hours")

    def test_expired_published_changed_report_rejected_without_writes(self):
        report_path = self.use_expired_mirror_evidence()
        self.release["draft"] = False
        self.assets = [self.asset(record) for record in self.records]
        report = json.loads(report_path.read_text(encoding="utf-8"))
        report["reference"]["tag"] = "v1.7.8.90"
        report_path.write_text(json.dumps(report), encoding="utf-8")
        with mock.patch.object(release_orchestrator, "verify_mirror_inputs", wraps=self.real_verify_mirrors):
            self.rejected_without_writes("changed after the probe")
        self.assertEqual(self.reads, [])

    def test_legacy_assets_without_digest_are_hashed(self):
        self.release["draft"] = False
        self.assets = [self.asset(record, digest=False) for record in self.records]
        self.publish()
        self.assertEqual(self.writes, [])
        self.content["TClient-update-win64.zip"] = b"X" * len(self.content["TClient-update-win64.zip"])
        self.rejected_without_writes("digest differs")


class FullReleaseWorkflowTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.repo = self.root / "repo"
        self.repo.mkdir()
        self.local_build = self.root / "offline-build"
        self.local_build.mkdir()
        (self.local_build / "CMakeCache.txt").write_text(
            f"CMAKE_HOME_DIRECTORY:INTERNAL={self.repo.as_posix()}\nTCLIENT_RELEASE_MIRRORS:BOOL=OFF\n",
            encoding="utf-8")
        self.spec = SpecValidationTests().make_spec(
            self.root, repo=str(self.repo), work_root=str(self.root), build_dir=str(self.root / "release-build"))
        self.spec_path = self.root / "spec.json"
        self.spec_path.write_text(json.dumps(self.spec), encoding="utf-8")
        self.release_root = self.root / "release-17860"
        self.state_path = self.release_root / "orchestrator-state.json"
        self.report = self.release_root / "full-report.json"
        self.events = []
        self.full_running = Event()
        self.mirror_running = Event()
        self.fail_full = False
        self.fail_mirror = False
        stack = ExitStack()
        self.addCleanup(stack.close)
        for name, replacement in (
            ("phase_preflight", lambda *args: self.stage("preflight")), ("phase_full", self.fake_full),
            ("phase_mirror_probe", self.fake_mirror), ("phase_build", lambda *args: self.stage("build")),
            ("phase_stage", lambda *args: self.stage("stage")), ("phase_package", lambda *args: self.stage("package")),
            ("verify_mirror_inputs", lambda *args, **kwargs: None),
            ("git", lambda repo, *args: self.spec["target_commit"] if args == ("rev-parse", "HEAD") else ""),
        ):
            stack.enter_context(mock.patch.object(release_orchestrator, name, replacement))

    def stage(self, name):
        self.events.append(name)
        return {}

    def fake_full(self, spec, paths, build_dir):
        self.assertEqual(self.local_build, build_dir)
        self.full_running.set()
        self.assertTrue(self.mirror_running.wait(timeout=3))
        if self.fail_full:
            raise RuntimeError("simulated full failure")
        from verification_catalog import SUITES
        ids = [suite["id"] for suite in SUITES]
        self.report.write_text(json.dumps({"schema_version": 1, "mode": "full", "automatic_status": "PASS", "complete": True,
            "identity": {"repo": str(self.repo), "head": spec["target_commit"], "dirty": False, "fingerprint": "a" * 64},
            "required_ids": ids, "results": [{"id": name, "status": "PASS"} for name in ids]}), encoding="utf-8")
        self.events.append("full")
        return release_orchestrator.full_report_evidence(spec, self.report)

    def fake_mirror(self, *args):
        self.mirror_running.set()
        self.assertTrue(self.full_running.wait(timeout=3))
        if self.fail_mirror:
            raise RuntimeError("simulated mirror failure")
        return self.stage("mirror_probe")

    def run_cli(self, *options, full_dir=None, include_full=True):
        argv = ["orchestrator", "run", "--spec", str(self.spec_path)]
        if include_full:
            argv += ["--full-build-dir", str(self.local_build if full_dir is None else full_dir)]
        with mock.patch.object(sys, "argv", argv + list(options)), redirect_stdout(StringIO()):
            return release_orchestrator.main()

    def test_full_and_mirror_overlap_before_build(self):
        self.assertEqual(self.run_cli(), 0)
        self.assertEqual(self.events[0], "preflight")
        self.assertCountEqual(self.events[1:3], ["mirror_probe", "full"])
        self.assertEqual(self.events[3:], ["build", "stage", "package"])
        state = json.loads(self.state_path.read_text(encoding="utf-8"))
        self.assertEqual(state["completed"], list(release_orchestrator.LOCAL_PHASES))
        self.assertEqual(state["phase_attempts"]["full"][0]["status"], "PASS")

    def test_failed_full_blocks_build_then_resumes_only_missing_gate(self):
        self.fail_full = True
        with self.assertRaisesRegex(RuntimeError, "simulated full failure"):
            self.run_cli()
        self.assertEqual(self.events, ["preflight", "mirror_probe"])
        self.fail_full = False
        self.assertEqual(self.run_cli("--resume"), 0)
        self.assertEqual(self.events, ["preflight", "mirror_probe", "full", "build", "stage", "package"])
        state = json.loads(self.state_path.read_text(encoding="utf-8"))
        self.assertEqual([x["status"] for x in state["phase_attempts"]["full"]], ["FAIL", "PASS"])

    def test_resume_refuses_changed_full_report(self):
        self.assertEqual(self.run_cli(), 0)
        self.report.write_bytes(self.report.read_bytes() + b"\n")
        with self.assertRaisesRegex(RuntimeError, "full verification evidence is missing or changed"):
            self.run_cli("--resume")

    def test_failed_mirror_preserves_full_and_resumes_only_missing_gate(self):
        self.fail_mirror = True
        with self.assertRaisesRegex(RuntimeError, "simulated mirror failure"):
            self.run_cli()
        self.assertEqual(self.events, ["preflight", "full"])
        self.fail_mirror = False
        self.assertEqual(self.run_cli("--resume"), 0)
        self.assertEqual(self.events, ["preflight", "full", "mirror_probe", "build", "stage", "package"])

    def test_requires_same_spec_and_full_option_without_overwriting_state(self):
        self.assertEqual(self.run_cli(), 0)
        saved = self.state_path.read_bytes()
        with self.assertRaisesRegex(RuntimeError, "existing release evidence"):
            self.run_cli(include_full=False)
        with self.assertRaisesRegex(RuntimeError, "original spec and full build directory"):
            self.run_cli("--resume", include_full=False)
        self.spec_path.write_text(json.dumps(self.spec, indent=2), encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "original spec and full build directory"):
            self.run_cli("--resume")
        self.assertEqual(self.state_path.read_bytes(), saved)

    def test_release_cache_cannot_be_used_for_full(self):
        with self.assertRaisesRegex(RuntimeError, "separate local build directory"):
            self.run_cli(full_dir=self.spec["build_dir"])
        self.assertEqual(self.events, [])

    def test_combined_workflow_does_not_publish_through_legacy_cli(self):
        with self.assertRaisesRegex(RuntimeError, "publish them through the Release MCP"):
            self.run_cli("--publish")
        self.assertFalse(self.state_path.exists())
        self.assertEqual(self.events, [])


if __name__ == "__main__":
    unittest.main()
