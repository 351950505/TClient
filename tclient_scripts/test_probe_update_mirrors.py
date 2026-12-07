#!/usr/bin/env python3
"""Offline regression tests; run with python -I -B <this file>."""
import hashlib
import importlib.util
import json
import tempfile
import unittest
from unittest.mock import patch
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from pathlib import Path

SPEC = importlib.util.spec_from_file_location("probe_update_mirrors", Path(__file__).with_name("probe_update_mirrors.py"))
probe = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(probe)


class CatalogTests(unittest.TestCase):
    def test_catalog_rejects_injection_and_private_literals(self):
        bad = ["localhost", "a.localhost", "proxy.local", "proxy.internal", "127.0.0.1",
               "192.168.1.1", "[::1]", "https://good.net", "good.net/path", "good.net:443",
               "good.net@evil.net", "good.net%0a", "good.net ", "good.net;calc.exe", "-bad.net"]
        entries = [{"label": "proxy", "value": value} for value in ["Fast.Example.net", *bad]]
        import json
        script = "let j=" + json.dumps(entries) + ";"
        domains, rejected = probe.parse_catalog(script)
        self.assertEqual(domains, ["fast.example.net"])
        self.assertEqual(len(rejected), len(bad))
        with self.assertRaises(probe.ProbeError):
            probe.parse_catalog("let j=[{label:'new format',host:'proxy.example.net'}];")

    def test_catalog_excludes_retired_domains_even_when_reintroduced(self):
        excluded = frozenset({"github1.me3.dpdns.org", "github2.me3.dpdns.org", "ghfast.top"})
        self.assertEqual(probe.EXCLUDED_DOMAINS, excluded)
        values = [*sorted(excluded), *(domain.upper() for domain in sorted(excluded))]
        entries = [{"label": "fixture", "value": value}
                   for value in [*values, "FAST.example.net", "fast.example.net"]]
        domains, rejected = probe.parse_catalog("let j=" + json.dumps(entries) + ";")
        self.assertEqual(domains, ["fast.example.net"])
        self.assertEqual(len(rejected), len(values))
        with self.assertRaises(probe.ProbeError):
            probe.parse_catalog("let j=" + json.dumps(entries[:-2]) + ";")

    def test_catalog_bounds_candidate_evidence(self):
        entries = [{"label": "fixture", "value": f"mirror{i}.example.net"} for i in range(201)]
        with self.assertRaises(probe.ProbeError):
            probe.parse_catalog("let j=" + json.dumps(entries) + ";")


class SignatureTests(unittest.TestCase):
    def setUp(self):
        self.key = Ed25519PrivateKey.generate()
        self.manifest = {"product": "TClient", "channel": "stable", "platform": "win64",
                         "version": "1.7.8.64", "asset": "TClient-update-win64.zip",
                         "size": 2097152, "sha256": "a" * 64,
                         "helper": {"name": "TClientUpdater.exe", "size": 2048, "sha256": "b" * 64}}
        self.assets = {"TClient-update-win64.json": {"size": 0}, "TClient-update-win64.json.sig": {"size": 64},
                       "TClient-update-win64.zip": {"size": 2097152}, "TClientUpdater.exe": {"size": 2048}}

    def validate(self, manifest=None, tamper=False):
        body = json.dumps(self.manifest if manifest is None else manifest).encode()
        signature = self.key.sign(body)
        self.assets["TClient-update-win64.json"]["size"] = len(body)
        return probe.validate_pair((body + b" " if tamper else body, signature), self.key.public_key(),
                                   "v1.7.8.64", self.assets)

    def test_valid_signature_and_stale_signed_version(self):
        self.assertEqual(self.validate()["version"], "1.7.8.64")
        with self.assertRaisesRegex(probe.ProbeError, "version"):
            self.validate({**self.manifest, "version": "1.7.8.63"})

    def test_tampered_signature_and_metadata_digest_are_rejected(self):
        with self.assertRaises(probe.ProbeError):
            self.validate(tamper=True)
        self.assets["TClient-update-win64.zip"]["digest"] = "sha256:" + "c" * 64
        with self.assertRaisesRegex(probe.ProbeError, "digest"):
            self.validate()


class RangeTests(unittest.TestCase):
    def test_range_requires_exact_offsets_complete_tail_and_206(self):
        valid = {"status": 206, "headers": {"content-range": "bytes 1048576-2097151/2097152"}, "size": 2097152}
        probe.check_range(valid, 1048576, 2097151, 2097152)
        for changed in [{"status": 200}, {"headers": {"content-range": "bytes 0-1048575/2097152"}},
                        {"headers": {"content-range": "bytes 1048576-2097150/2097152"}}, {"size": 2097151}]:
            with self.subTest(changed=changed), self.assertRaises(probe.ProbeError):
                probe.check_range({**valid, **changed}, 1048576, 2097151, 2097152)


class HeaderTests(unittest.TestCase):
    def test_four_mirrors_preserve_exact_official_raw_api_and_null_indices(self):
        prefixes = [f"https://mirror{i}.example.net/" for i in range(4)]
        header = probe.make_header(prefixes)
        import re
        arrays = re.findall(r"static const char \*const (\w+)\[\] = \{(.*?)\};", header, re.S)
        self.assertEqual([name for name, _ in arrays], ["TCLIENT_UPDATE_MANIFEST_SOURCES", "TCLIENT_UPDATE_SOURCE_SIBLING_BASES"])
        manifests = re.findall(r'"([^"\n]*)"', arrays[0][1])
        siblings = re.findall(r'"([^"\n]*)"|\b(nullptr)\b', arrays[1][1])
        siblings = [None if null else value for value, null in siblings]
        self.assertEqual(siblings, [*prefixes, "", "@api", None])
        self.assertEqual(manifests[4], probe.GITHUB + "latest/download/" + probe.MANIFEST)
        self.assertEqual(manifests[5], "https://raw.githubusercontent.com/351950505/TClient/master/update/TClient-update-win64.json")
        self.assertEqual(len(manifests), 6)
        self.assertEqual(len(siblings), 7)
        for prefix, url in zip(siblings[:-2], manifests[:-1]):
            self.assertEqual(url, prefix + "https://github.com/351950505/TClient/releases/latest/download/TClient-update-win64.json")
        self.assertEqual(probe.REQUIRED_MIRRORS, 4)

    def test_rejects_short_excess_duplicate_excluded_and_noncanonical_sources(self):
        prefixes = [f"https://mirror{i}.example.net/" for i in range(5)]
        invalid = [prefixes[:count] for count in (0, 1, 2, 3, 5)]
        invalid += [[*prefixes[:3], prefixes[0]]]
        invalid += [[*prefixes[:3], "https://" + domain + "/"] for domain in
                    ("github1.me3.dpdns.org", "github2.me3.dpdns.org", "ghfast.top")]
        invalid += [[*prefixes[:3], value] for value in
                    ('https://good.net/";system("calc");//', "https://UPPER.example.net/",
                     "https://good.example.net", "http://good.example.net/", "https://good.example.net/path")]
        for selected in invalid:
            with self.subTest(selected=selected), self.assertRaises(probe.ProbeError):
                probe.make_header(selected)

    def test_invalid_selection_does_not_replace_existing_outputs(self):
        prefixes = [f"https://mirror{i}.example.net/" for i in range(4)]
        with tempfile.TemporaryDirectory(prefix="tclient-header-test-") as temporary:
            output, header = Path(temporary) / "report.json", Path(temporary) / "mirrors.h"
            original_header = probe.make_header(prefixes).encode()
            output.write_bytes(b"previous verified report")
            header.write_bytes(original_header)
            with self.assertRaises(probe.ProbeError):
                probe.publish(output, header, {"selected": [{"prefix": value} for value in prefixes[:3]]})
            self.assertEqual(header.read_bytes(), original_header)
            self.assertEqual(output.read_bytes(), b"previous verified report")


class CliTests(unittest.TestCase):
    def test_selection_is_fixed_at_four_and_candidates_are_a_batch_size(self):
        from contextlib import redirect_stderr
        import io
        argv = ["--repo", str(Path(__file__).resolve().parents[1]), "--output", "unused-report.json",
                "--header", "unused-mirrors.h", "--release-version", "1.7.9.7", "--source-commit", "a" * 40]
        with patch.object(probe, "run") as run, redirect_stderr(io.StringIO()):
            self.assertEqual(probe.main(argv), 0)
            self.assertEqual(run.call_args.args[0].max_selected, 4)
            self.assertEqual(run.call_args.args[0].max_candidates, 12)
            for size in (1, 12):
                self.assertEqual(probe.main([*argv, "--max-selected", "4", "--max-candidates", str(size)]), 0)
                self.assertEqual(run.call_args.args[0].max_candidates, size)
            for option, value in [("--max-selected", value) for value in (0, 1, 3, 5)] + [
                    ("--max-candidates", 0), ("--max-candidates", 13)]:
                run.reset_mock()
                with self.subTest(option=option, value=value), self.assertRaises(SystemExit) as error:
                    probe.main([*argv, option, str(value)])
                self.assertEqual(error.exception.code, 2)
                run.assert_not_called()


class BatchWorkflowTests(unittest.TestCase):
    def exercise(self, count, batch_size, local_failures=(), regional_failures=None):
        from contextlib import ExitStack, redirect_stdout
        from types import SimpleNamespace
        import io
        domains = [f"mirror{i:03d}.example.net" for i in range(count)]
        prefixes = ["https://" + domain + "/" for domain in domains]
        indices = {prefix: index for index, prefix in enumerate(prefixes)}
        canonical = (b"manifest", b"signature")
        manifest = {"version": "1.7.9.6", "sha256": "a" * 64, "size": 2097152, "helper": {}}
        package_calls, pair_calls, regional_batches = [], [], []

        def pair(curl, prefix, *args):
            pair_calls.append(prefix)
            return {"prefix": prefix, "manifest_ok": True, "manifest_seconds": indices.get(prefix, -1) + 1,
                    "edge": "cloudflare" if indices.get(prefix) in (1, 2) else "nginx"}, canonical

        def package(curl, row, reference):
            package_calls.append(row["prefix"])
            index = indices[row["prefix"]]
            return {**row, "package_ok": index not in local_failures,
                    "combined_bytes_per_second": 1000.0 - index, "error": "fixture integrity failure"}

        def remote(node, candidates, *args):
            regional_batches.append([row["prefix"] for row in candidates])
            return {row["prefix"]: {"package_ok": indices[row["prefix"]] not in regional_failures,
                                    "combined_bytes_per_second": 500.0 - indices[row["prefix"]],
                                    "error": "fixture regional failure"} for row in candidates}

        args = SimpleNamespace(repo=Path(__file__).resolve().parents[1], output=Path("unused-report.json"),
                               header=Path("unused-mirrors.h"), max_candidates=batch_size, max_selected=4,
                               probe_nodes=[] if regional_failures is None else [{"region": "eu", "host": "fixture"}],
                               release_version="1.7.9.7", source_commit="a" * 40)
        qualified = count - len(set(local_failures) | set(regional_failures or ()))
        report = None
        with ExitStack() as stack:
            for name, kwargs in [("repo_settings", {"return_value": ("fixture UA", object())}),
                                 ("Curl", {}), ("load_catalog", {"return_value": (domains, [])}),
                                 ("load_metadata", {"return_value": ("v1.7.9.6", {})}),
                                 ("probe_pair", {"side_effect": pair}), ("validate_pair", {"return_value": manifest}),
                                 ("probe_package", {"side_effect": package}), ("probe_remote_region", {"side_effect": remote})]:
                stack.enter_context(patch.object(probe, name, **kwargs))
            publish = stack.enter_context(patch.object(probe, "publish"))
            pools = stack.enter_context(patch.object(probe, "ThreadPoolExecutor", wraps=probe.ThreadPoolExecutor))
            stack.enter_context(patch.object(probe.subprocess, "run", side_effect=AssertionError("offline tests only")))
            stack.enter_context(redirect_stdout(io.StringIO()))
            if qualified < 4:
                with self.assertRaisesRegex(probe.ProbeError, "4"):
                    probe.run(args)
                publish.assert_not_called()
            else:
                report = probe.run(args)
                publish.assert_called_once_with(args.output, args.header, report)
                self.assertEqual(len(report["selected"]), 4)
                self.assertEqual(report["test_scope"]["package_concurrency"], 3)
                self.assertEqual(report["test_scope"]["max_candidates"], batch_size)
                self.assertEqual(report["test_scope"]["max_candidates_scope"], "per batch")
                self.assertEqual(report["candidates"], [prefix for batch in report["candidate_batches"] for prefix in batch])
                self.assertTrue(all(1 <= len(batch) <= batch_size for batch in report["candidate_batches"]))
                self.assertLessEqual(len(report["candidates"]), 200)
                self.assertLessEqual(len(report["results"]), 200)
            self.assertEqual(pools.call_args_list[0].kwargs, {"max_workers": 6})
            self.assertTrue(all(call.kwargs == {"max_workers": 3} for call in pools.call_args_list[1:]))
        self.assertCountEqual(pair_calls, ["", *prefixes])
        self.assertEqual(len(package_calls), len(set(package_calls)), "a candidate must not be re-probed")
        return report, package_calls, regional_batches

    def test_first_batch_shortfall_expands_without_retesting_or_scanning_unused_batches(self):
        report, calls, _ = self.exercise(40, 12, local_failures=set(range(9)))
        self.assertEqual(len(calls), 24)
        self.assertEqual([len(batch) for batch in report["candidate_batches"]], [12, 12])
        self.assertCountEqual(calls, report["candidates"])
        self.assertTrue(all(row["package_ok"] for row in report["selected"]))

    def test_one_candidate_batches_continue_until_four_qualify(self):
        report, calls, _ = self.exercise(8, 1)
        self.assertEqual(len(calls), 4)
        self.assertEqual(len(report["candidate_batches"]), 4)

    def test_exhaustion_and_fewer_than_four_candidates_refuse_publication(self):
        for count, size, failures in [(3, 12, set()), (8, 3, set(range(3, 8)))]:
            with self.subTest(count=count):
                report, calls, _ = self.exercise(count, size, local_failures=failures)
                self.assertIsNone(report)
                self.assertEqual(len(calls), count)

    def test_regional_shortfall_expands_and_scores_the_same_verified_rows(self):
        report, calls, regional = self.exercise(12, 4, regional_failures={3})
        self.assertEqual(len(calls), 8)
        self.assertEqual(regional, report["candidate_batches"])
        self.assertEqual(report["probe_regions"], ["local", "eu"])
        self.assertNotIn("https://mirror003.example.net/", [row["prefix"] for row in report["selected"]])
        for row in report["selected"]:
            self.assertEqual(row["selection_bytes_per_second"], row["regional_results"]["eu"]["combined_bytes_per_second"])

    def test_expansion_evidence_is_bounded_by_the_catalog(self):
        report, calls, _ = self.exercise(200, 12, local_failures=set(range(196)))
        self.assertEqual(len(calls), 200)
        self.assertEqual(len(report["candidate_batches"]), 17)
        self.assertEqual(len(report["candidates"]), 200)


class WorkflowTests(unittest.TestCase):
    def exercise(self, fault=None, preserve_outputs=False, official_failed=False):
        from contextlib import redirect_stdout, redirect_stderr
        import io
        import subprocess
        key = Ed25519PrivateKey.generate()
        package, helper = b"PK" + b"z" * (2 * 1024**2 - 2), b"MZ" + b"h" * 2046
        manifest = {"product": "TClient", "channel": "stable", "platform": "win64", "version": "1.7.8.64",
                    "asset": "TClient-update-win64.zip", "size": len(package), "sha256": hashlib.sha256(package).hexdigest(),
                    "helper": {"name": "TClientUpdater.exe", "size": len(helper), "sha256": hashlib.sha256(helper).hexdigest()}}
        body = json.dumps(manifest).encode()
        files = {"TClient-update-win64.json": body, "TClient-update-win64.json.sig": key.sign(body),
                 "TClient-update-win64.zip": package, "TClientUpdater.exe": helper}
        metadata = {"tag_name": "v1.7.8.64", "draft": False, "prerelease": False,
                    "assets": [{"name": name, "size": len(data), "digest": "sha256:" + hashlib.sha256(data).hexdigest(),
                                "browser_download_url": "https://github.com/351950505/TClient/releases/download/v1.7.8.64/" + name}
                               for name, data in files.items()]}
        directories, calls = set(), []
        prefixes = [f"https://probe{i}.example.net/" for i in range(4)]
        excluded = ("github1.me3.dpdns.org", "github2.me3.dpdns.org", "ghfast.top")

        def network(command, **kwargs):
            self.assertFalse(kwargs["shell"])
            self.assertIn("--ipv4", command)
            self.assertEqual(command[1], "-q")
            self.assertEqual(command[command.index("--proto") + 1], "=https")
            self.assertEqual(command[command.index("--proto-redir") + 1], "=https")
            self.assertEqual(command[command.index("--max-redirs") + 1], "4")
            self.assertNotIn("--insecure", command)
            self.assertEqual(command[command.index("--user-agent") + 1], "DDNet 20.1 (windows; amd64)")
            self.assertEqual(command[command.index("--retry") + 1], "0")
            if command[-1].endswith((".zip", ".exe")):
                self.assertEqual(command[command.index("--max-time") + 1], "30")
                self.assertEqual(kwargs["timeout"], 32)
            target, header = Path(command[command.index("--output") + 1]), Path(command[command.index("--dump-header") + 1])
            self.assertNotIn(target.parent, directories)
            self.assertNotIn(Path(__file__).parent, target.parents)
            directories.add(target.parent)
            url, status, extra = command[-1], 200, ""
            calls.append(url)
            self.assertNotIn(probe.urlsplit(url).hostname, excluded)
            if official_failed and url.startswith(probe.GITHUB):
                return subprocess.CompletedProcess(command, 22, b"", b"official fixture unavailable")
            if url == "https://github.akams.cn/":
                data = b'<script src="/_next/static/chunks/catalog.js"></script>'
            elif url.endswith("/catalog.js"):
                values = [*(probe.urlsplit(prefix).hostname for prefix in prefixes), *excluded, "PROBE0.EXAMPLE.NET"]
                data = ("let j=" + json.dumps([{"label": "fixture", "value": value} for value in values]) + ";").encode()
            elif url.startswith("https://api.github.com/"):
                data = json.dumps(metadata).encode()
            else:
                data = files[url.rsplit("/", 1)[1]]
                if fault == "helper_sha" and url.endswith(".exe"):
                    data = b"x" + data[1:]
                if url.endswith(".zip"):
                    if fault == "full_sha":
                        data = b"x" + data[1:]
                    if "--range" in command:
                        status, data = 206, data[:1048576]
                        extra = "Content-Range: bytes 0-1048575/2097152\r\n"
                        if fault == "range_status":
                            status = 200
                    elif "-C" in command:
                        self.assertEqual(target.stat().st_size, 1048576)
                        status = 206
                        extra = "Content-Range: bytes 1048576-2097151/2097152\r\n"
                        if fault == "range_shift":
                            extra = "Content-Range: bytes 0-1048575/2097152\r\n"
                        data = target.read_bytes() + data[1048576:]
                        if fault == "resume_sha":
                            data = data[:-1] + b"x"
                        if fault == "truncate":
                            data = data[:-1]
            target.write_bytes(data)
            header.write_bytes(f"HTTP/2 {status}\r\n{extra}\r\n".encode())
            return subprocess.CompletedProcess(command, 0, f"{status}\n{url}".encode(), b"")

        with tempfile.TemporaryDirectory(prefix="tclient-mirror-test-") as temporary:
            root = Path(temporary)
            version = root / "src/game/version.h"
            public = root / "src/game/client/components/tclient/update_public_key.h"
            public.parent.mkdir(parents=True)
            version.write_text('#define GAME_NAME "DDNet"\n#define GAME_RELEASE_VERSION_INTERNAL 20.1\n#define GAME_RELEASE_VERSION STRINGIFY(GAME_RELEASE_VERSION_INTERNAL)\n')
            public.write_text("static constexpr unsigned char s_aUpdateEd25519PublicKey[32] = {" +
                              ",".join(f"0x{byte:02x}" for byte in key.public_key().public_bytes_raw()) + "};")
            output, header = root / "out/update-mirrors.json", root / "generated/tclient_update_mirrors.h"
            previous_header = probe.make_header(prefixes).encode()
            if preserve_outputs:
                output.parent.mkdir(parents=True)
                header.parent.mkdir(parents=True)
                output.write_bytes(b"previous verified report")
                header.write_bytes(previous_header)
            with patch.object(probe.shutil, "which", return_value="curl.exe"), patch.object(probe.subprocess, "run", side_effect=network), redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                code = probe.main(["--repo", str(root), "--output", str(output), "--header", str(header),
                                   "--release-version", "1.7.8.72", "--source-commit", "a" * 40,
                                   "--max-candidates", "2"])
            if fault:
                self.assertEqual(code, 1)
                if preserve_outputs:
                    self.assertEqual(header.read_bytes(), previous_header)
                    self.assertEqual(output.read_bytes(), b"previous verified report")
                else:
                    self.assertFalse(header.exists())
                    self.assertFalse(output.exists())
            else:
                self.assertEqual(code, 0)
                report = json.loads(output.read_text())
                self.assertEqual(report["schema"], 1)
                self.assertEqual(report["release_version"], "1.7.8.72")
                self.assertEqual(report["reference"]["tag"], "v1.7.8.64")
                self.assertEqual(report["user_agent"], "DDNet 20.1 (windows; amd64)")
                self.assertEqual(report["header_sha256"], hashlib.sha256(header.read_bytes()).hexdigest())
                self.assertCountEqual([row["prefix"] for row in report["selected"]], prefixes)
                self.assertEqual([len(batch) for batch in report["candidate_batches"]], [2, 2])
                self.assertEqual(report["catalog_count"], 4)
                self.assertEqual(len(report["catalog_rejected"]), 3)
                self.assertEqual([row["prefix"] for row in report["canonical_results"]], [""])
                self.assertEqual(report["canonical_results"][0]["manifest_ok"], not official_failed)
                self.assertTrue(all(row["range_verified"] and row["sha256_verified"] and row["helper_verified"]
                                    for row in report["selected"]))
                self.assertEqual(sum(url.endswith(".zip") for url in calls), 12)
        self.assertTrue(all(not directory.exists() for directory in directories))

    def test_cli_publishes_verified_report_and_two_arrays(self):
        self.exercise()

    def test_failures_never_publish_header_or_report(self):
        for fault in ("full_sha", "helper_sha", "range_status", "range_shift", "resume_sha", "truncate"):
            with self.subTest(fault=fault):
                self.exercise(fault)

    def test_exhaustion_preserves_existing_verified_outputs(self):
        self.exercise("full_sha", preserve_outputs=True)

    def test_directory_signed_pair_remains_a_canonical_source(self):
        self.exercise(official_failed=True)


if __name__ == "__main__":
    unittest.main()
