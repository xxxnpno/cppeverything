"""Black-box controls for the shipping C++ executable. No compiler invocation in these tests."""
import base64
import hashlib
import json
import os
import statistics
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

from native_cli import CLI, SKILL, command, invoke, requires_native
from integration_assembly import independent_oracle
from cppe_core.case_study import ledger_example

ECHO = "import sys; sys.stdout.buffer.write(sys.stdin.buffer.read())"


@requires_native
class NativeCLI(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="native tests ")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.manifest = self.root / "port.json"
        self.data = {"schema_version": 1, "name": "native controls",
                     "reference": {"argv": ["{python}", "-c", ECHO]},
                     "candidate": {"argv": ["{python}", "-c", ECHO]},
                     "cases": [{"id": "binary", "stdin_base64": "AP8NGg==", "benchmark": True,
                                "expect": {"returncode": 0, "stdout_base64": "AP8NGg==", "stderr": ""}}]}

    def raw(self, *args, status):
        result = subprocess.run(command(*args), cwd=self.root, capture_output=True, timeout=30)
        self.assertEqual(result.returncode, status, (args, result.stderr[:1000], result.stdout[:1000]))
        return result

    def check_lint(self, source, expected):
        (self.root / "sample.cpp").write_text(source, encoding="utf-8", newline="\n")
        result = self.raw("lint", self.root, "--strict", "--json", status=1 if expected else 0)
        actual = [(finding["line"], finding["rule"]) for finding in json.loads(result.stdout)["findings"]]
        self.assertEqual(actual, expected)

    def make_link(self, target, link, *, directory=False):
        if directory and os.name == "nt":
            import _winapi
            if hasattr(_winapi, "CreateJunction"):
                _winapi.CreateJunction(str(target), str(link))
                # Remove the junction itself before TemporaryDirectory walks the tree.
                self.addCleanup(link.rmdir)
                return
        try:
            link.symlink_to(target, target_is_directory=directory)
        except OSError as error:
            if getattr(error, "winerror", None) == 1314:
                self.skipTest("Windows file symlink privilege unavailable")
            raise
        self.addCleanup(link.unlink)

    def test_lint_prunes_directory_links_and_rejects_outside_scan_roots(self):
        project, sibling = self.root / "project", self.root / "project-other"
        src = project / "src"
        src.mkdir(parents=True)
        (src / "keep.cpp").write_text("import std;\n", encoding="utf-8")
        (sibling / "nested").mkdir(parents=True)
        (sibling / "nested/escape.cpp").write_text("#error outside\n", encoding="utf-8")
        self.make_link(sibling, src / "out", directory=True)
        self.assertEqual(invoke("lint", project, "--strict", "--json", expected=0, timeout=5)["files_scanned"], 1)

        config = project / "cppe.toml"
        for folder in ("src/out", "src/out/nested"):
            with self.subTest(root=folder):
                config.write_text(f'[scan]\nroots = ["{folder}"]\n', encoding="utf-8")
                self.raw("lint", project, "--strict", status=2)
        config.unlink()
        self.make_link(src, project / "alias", directory=True)
        self.assertEqual(invoke("lint", project, "--strict", "--json", expected=0, timeout=5)["files_scanned"], 1)
        self.make_link(project, src / "back", directory=True)
        self.assertEqual(invoke("lint", project, "--strict", "--json", expected=0, timeout=5)["files_scanned"], 1)

    def test_lint_file_symlinks_keep_lexical_policy_paths_inside_project(self):
        project = self.root / "project"
        src = project / "src"
        src.mkdir(parents=True)
        (project / "cppe.toml").write_text(
            '[scan]\nroots = ["src"]\n[policy]\nallow_preprocessor = ["src/platform.hpp"]\n', encoding="utf-8")
        target = project / "defs.inc"
        target.write_text("#define FLAG 1\n", encoding="utf-8")
        outside = self.root / "outside.cpp"
        outside.write_text("#error outside\n", encoding="utf-8")
        self.make_link(target, src / "platform.hpp")
        self.make_link(target, src / "plain.cpp")
        self.make_link(outside, src / "escape.cpp")
        self.make_link(project / "missing", src / "broken.cpp")
        report = json.loads(self.raw("lint", project, "--strict", "--json", status=1).stdout)
        self.assertEqual(report["files_scanned"], 2)
        self.assertEqual(report["boundaries"], ["src/platform.hpp"])
        self.assertEqual([(f["path"], f["rule"]) for f in report["findings"]], [("src/plain.cpp", "CPPE001")])

    def test_redirected_skill_destination_is_rejected_before_creation(self):
        project, sibling = self.root / "project", self.root / "project-other"
        project.mkdir()
        sibling.mkdir()
        self.make_link(sibling, project / ".agents", directory=True)
        result = self.raw("install", "--project", project, "--agent", "codex", status=2)
        self.assertIn(b"outside", result.stderr)
        self.assertFalse(any(sibling.iterdir()))

    def test_benchmark_rejects_directory_aliases_before_build(self):
        project = self.root / "project"
        self.raw("asm", "example", project, status=0)
        sibling = self.root / "project-other"
        sibling.mkdir()
        (sibling / "extra.cpp").write_text("import std;\n", encoding="utf-8")
        self.make_link(sibling, project / "src/outside", directory=True)
        for action in ("bench", "sweep"):
            result = self.raw("asm", action, project, "--cxx", "unused-compiler", status=2)
            self.assertIn(b"self-contained benchmark input", result.stderr)
        self.assertFalse((project / "build").exists())

    def test_benchmark_rejects_build_directories_inside_inputs(self):
        project = self.root / "project"
        self.raw("asm", "example", project, status=0)
        for build in (project / "src/out", project / "tests/out"):
            with self.subTest(build=build):
                result = self.raw("asm", "bench", project, "--build-dir", build,
                                  "--cxx", "unused-compiler", status=2)
                self.assertIn(b"build directory", result.stderr.lower())
                self.assertIn(b"benchmark", result.stderr.lower())
                self.assertFalse(build.exists())

    def test_lint_rejects_external_configuration_link(self):
        project = self.root / "project"
        project.mkdir()
        (project / "main.cpp").write_text("import std;\n", encoding="utf-8")
        config = self.root / "other.toml"
        config.write_bytes(b"\xff")
        self.make_link(config, project / "cppe.toml")
        result = self.raw("lint", project, "--strict", status=2)
        self.assertIn(b"outside its source tree", result.stderr)

    def test_lint_overlapping_roots_unicode_and_ignored_ancestors(self):
        src = self.root / "src"
        (src / "étage").mkdir(parents=True)
        (src / "vendor/nested").mkdir(parents=True)
        (src / "vendor/nested/ignored.cpp").write_bytes(b"\xff")
        (src / "étage/π.HPP").write_text("#define FLAG 1\n", encoding="utf-8")
        (src / "core.CPP").write_text("import std;\n", encoding="utf-8")
        (self.root / "cppe.toml").write_text(
            '[scan]\nroots = [".", "src", "src/étage", "src/vendor/nested"]\n'
            '[policy]\nallow_preprocessor = ["src/étage/?.HPP"]\n', encoding="utf-8")
        report = invoke("lint", self.root, "--strict", "--json", expected=0, timeout=5)
        self.assertEqual(report["files_scanned"], 2)
        self.assertEqual(report["boundaries"], ["src/étage/π.HPP"])

    def test_header_imports_and_contextual_identifiers(self):
        self.check_lint(
            "auto f(int import) -> bool { return import < 4; }\n"
            "struct Parser { template<class Element> static auto import() -> int; };\n"
            "auto k = Parser::import<int>(); auto fn = Parser::import<int>;\n"
            "struct Intervals { int free{}; };\n", [])
        self.check_lint(
            "export /* gap */\nimport /* gap */ <vector>;\n"
            'import /* gap */ "data.hpp";\n'
            "im\\ \t\nport\n<project/header.hpp> [[deprecated]];\n",
            [(1, "CPPE007"), (3, "CPPE007"), (4, "CPPE007")])

    def test_character_literals_adjacent_to_keywords_do_not_hide_code(self):
        self.check_lint(
            """auto q() -> char { return'"'; } auto p = new int; auto s = "x";\n"""
            """auto r() -> char { return'"'; } _Pragma("GCC diagnostic push")\n"""
            "auto binary = 0b1'0'1; auto hex = 0xAB'CD'EF; auto n = 1'000'000;\n"
            "auto fraction = 0xA.B'CDp2; auto c = u8'X'; auto d = '\\'';\n"
            "  \\\n#define BAD 1\n",
            [(1, "CPPE004"), (2, "CPPE001"), (6, "CPPE001")])

    def test_policy_inside_template_defaults_and_global_qualifications(self):
        for comparison in ("1 < 2", "3 > 2"):
            with self.subTest(comparison=comparison):
                self.check_lint(
                    f"template<bool Enabled = ({comparison}), class T = int> struct Test {{}};\n",
                    [(1, "CPPE009")])
        self.check_lint(
            "using namespace /* gap */ ::std;\n"
            "auto release = &std::free;\n",
            [(1, "CPPE003"), (2, "CPPE004")])

    def test_deep_template_nesting_retains_outer_diagnostics_and_short_tokens(self):
        nested = "Box<" * 2048 + "int" + ">" * 2048
        self.check_lint(
            "template<class T,\n"
            f"         class Payload = {nested},\n"
            "         class... Ts> struct Stream {};\n"
            "int main() { auto x = new int; }\n%:define FLAG 1\n",
            [(1, "CPPE009"), (3, "CPPE009"), (4, "CPPE004"), (4, "CPPE010"), (5, "CPPE001")])

    def test_explicit_reports_never_overwrite_an_existing_file(self):
        project = self.root / "uncreated"
        report = self.root / "notes.cpp"
        sentinel = b"// user content\r\n"
        report.write_bytes(sentinel)
        for action in (["features", "checked_add"], ["lint", self.root], ["verify", project],
                       ["doctor"], ["compare", "--cxx", "a", "--cxx", "b"],
                       ["eval", "grade", "checked_total", project]):
            with self.subTest(command=action[0]):
                result = self.raw(*action, "--output", report, status=2)
                self.assertIn(b"new report filename", result.stderr)
                self.assertEqual(report.read_bytes(), sentinel)
                self.assertFalse(project.exists())
        fresh = self.root / "reports" / "new.json"
        output = self.raw("features", "checked_add", "--output", fresh, "--json", status=0)
        self.assertEqual(json.loads(output.stdout), json.loads(fresh.read_bytes()))

    def test_verify_rejects_build_directories_covering_scan_roots(self):
        project = self.root / "project"
        source = project / "src/core"
        source.mkdir(parents=True)
        (project / "tests").mkdir()
        (project / "cppe.toml").write_text('[scan]\nroots = ["src/core", "tests"]\n', encoding="utf-8")
        (source / "blocked.cpp").write_text("#define BLOCKED 1\n", encoding="utf-8")
        (project / "tests/ok.cpp").write_text("import std;\n", encoding="utf-8")
        lint = json.loads(self.raw("lint", project, "--strict", "--json", status=1).stdout)
        self.assertEqual(lint["files_scanned"], 2)
        self.assertEqual([finding["path"] for finding in lint["findings"]], ["src/core/blocked.cpp"])
        for build in (source, source.parent, project):
            with self.subTest(build=build):
                result = self.raw("verify", project, "--build-dir", build,
                                  "--cxx", "unused-compiler", status=2)
                self.assertIn(b"build directory", result.stderr.lower())
                self.assertIn(b"scan root", result.stderr.lower())
                self.assertFalse((build / "verification.json").exists())

    def test_verify_hashes_build_inputs_without_linting_them_or_its_output(self):
        project = self.root / "project"
        build = project / "src/out"
        for folder in ("src", "tests", "cmake"):
            (project / folder).mkdir(parents=True)
        (project / "cppe.toml").write_text('[scan]\nroots = ["src", "tests"]\n', encoding="utf-8")
        (project / "src/blocked.cpp").write_text("#error blocked\n", encoding="utf-8")
        inputs = ("tests/c_consumer.c", "src/ledger.def", "src/exports.map",
                  "src/options.cmake", "src/CMakeLists.txt", "cmake/native.cmake")
        contents = b"#define RAW 1\n\xff"
        for name in inputs:
            (project / name).write_bytes(contents)
        lint = json.loads(self.raw("lint", project, "--strict", "--json", status=1).stdout)
        self.assertEqual(lint["files_scanned"], 1)
        self.assertEqual([finding["rule"] for finding in lint["findings"]], ["CPPE001"])

        def fingerprint():
            run = self.raw("verify", project, "--build-dir", build, "--json", status=1)
            proof = json.loads(run.stdout)
            policy, *later = proof["stages"]
            self.assertEqual(policy["details"], lint)
            self.assertTrue(all(stage["status"] == "skipped" for stage in later))
            return proof["inputs_sha256"]

        baseline = fingerprint()
        for name in inputs:
            with self.subTest(path=name):
                path = project / name
                stamp = path.stat()
                path.write_bytes(contents[:-1] + b"\xfe")
                os.utime(path, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                try:
                    self.assertNotEqual(fingerprint(), baseline)
                finally:
                    path.write_bytes(contents)
        generated = build / "CMakeFiles"
        generated.mkdir()
        for name in ("compiler.c", "compiler.cpp", "library.map", "options.cmake"):
            (generated / name).write_bytes(contents)
        self.assertEqual(fingerprint(), baseline)
        for sibling in (project / "src/output", project / "src/OUT"):
            if sibling.exists() and sibling.samefile(build):
                continue
            sibling.mkdir()
            source = sibling / "consumer.c"
            source.write_bytes(contents)
            self.assertNotEqual(fingerprint(), baseline)
            source.unlink()
            self.assertEqual(fingerprint(), baseline)

    def test_build_reports_protect_unrelated_files_and_avoid_explicit_collisions(self):
        project = self.root / "project"
        project.mkdir()
        (project / "oops.cpp").write_text("#define BAD 1\n", encoding="utf-8")
        for name in ("verification.json", "capabilities.json", "cppe-profile.json", "ctest.xml"):
            with self.subTest(name=name):
                build = self.root / ("build-" + name)
                target = build / name
                result = self.raw("verify", project, "--build-dir", build, "--output", target, status=2)
                self.assertIn(b"managed build reports", result.stderr)
                self.assertFalse(build.exists())
                result = self.raw("asm", "bench", project, "--html", project / "build/release" / name, status=2)
                self.assertIn(b"managed build reports", result.stderr)
                build.mkdir()
                target.write_bytes(b'{"keep":"user content"}')
                self.raw("verify", project, "--build-dir", build, status=2)
                self.assertEqual(target.read_bytes(), b'{"keep":"user content"}')
                self.assertEqual(list(build.iterdir()), [target])

    def test_build_reports_update_only_for_the_owning_project(self):
        build = self.root / "out"
        report = build / "verification.json"
        first, other = self.root / "one", self.root / "two"
        for project in (first, other):
            project.mkdir()
            (project / "oops.cpp").write_text("#define BAD 1\n", encoding="utf-8")
        run = self.raw("verify", first, "--build-dir", build, status=1)
        self.assertIn(b"oops.cpp:1 CPPE001", run.stdout)
        retry = self.raw("verify", first, "--build-dir", build, "--json", status=1)
        self.assertEqual(json.loads(retry.stdout), json.loads(report.read_bytes()))
        before = report.read_bytes()
        self.raw("verify", other, "--build-dir", build, status=2)
        self.assertEqual(report.read_bytes(), before)
        copy = self.root / "user.json"
        os.link(report, copy)
        self.raw("verify", first, "--build-dir", build, status=2)
        self.assertEqual(copy.read_bytes(), before)
        if os.name != "nt":
            report.unlink()
            report.symlink_to(copy)
            self.raw("verify", first, "--build-dir", build, status=2)
            self.assertEqual(copy.read_bytes(), before)

    @unittest.skipUnless(os.name == "nt", "Windows delete sharing")
    def test_build_report_sharing_retry_preserves_concurrent_edits(self):
        project, build = self.root / "work", self.root / "tree"
        project.mkdir()
        source = project / "oops.cpp"
        source.write_text("#error blocked\n", encoding="utf-8")
        args = ["verify", project, "--build-dir", build, "--json"]
        self.raw(*args, status=1)
        report = build / "verification.json"
        for case in ("brief", "persistent", "edited"):
            with self.subTest(case=case):
                source.write_text(f"// {case}\n#define BAD 1\n", encoding="utf-8")
                before = report.read_bytes()
                # The open handle permits reads and writes but blocks replacement.
                with report.open("r+b") as held, subprocess.Popen(
                    command(*args), cwd=self.root, stdout=subprocess.PIPE, stderr=subprocess.PIPE
                ) as child:
                    deadline = time.monotonic() + 10
                    while not list(build.glob("verification.json.*.tmp")) and child.poll() is None:
                        if time.monotonic() > deadline:
                            child.kill()
                            self.fail("Report replacement never started")
                        time.sleep(0.002)
                    if case == "brief":
                        # Keep the handle past the previous 630 ms retry window.
                        time.sleep(0.82)
                    if case == "edited":
                        time.sleep(0.05)
                        held.write(b"user changes")
                        held.truncate()
                    if case != "persistent":
                        held.close()
                    out, err = child.communicate(timeout=10)
                self.assertEqual(list(build.glob("*.tmp")), [])
                if case == "brief":
                    self.assertEqual(child.returncode, 1, err)
                    self.assertNotEqual(report.read_bytes(), before)
                    self.assertEqual(json.loads(out), json.loads(report.read_bytes()))
                else:
                    self.assertEqual(child.returncode, 2, err)
                    if case == "edited":
                        self.assertIn(b"Refusing to overwrite", err)
                        self.assertEqual(report.read_bytes(), b"user changes")
                    else:
                        self.assertIn(b"Cannot update build report (replacement", err)
                        self.assertIn(b"retry delay", err)
                        self.assertEqual(report.read_bytes(), before)

    def test_build_report_retry_with_trailing_separator(self):
        project, build = self.root / "work", self.root / "tree"
        project.mkdir()
        (project / "oops.cpp").write_text("#error blocked\n", encoding="utf-8")
        args = ["verify", project, "--build-dir", str(build) + os.sep, "--json"]
        first = json.loads(self.raw(*args, status=1).stdout)
        retry = json.loads(self.raw(*args, status=1).stdout)
        self.assertEqual(first["build_dir"], retry["build_dir"])
        self.assertFalse(first["build_dir"].endswith("/"))
        # A previous version could record a trailing separator on first use.
        first["build_dir"] += "/"
        (build / "verification.json").write_text(json.dumps(first), encoding="utf-8")
        self.raw("verify", project, "--build-dir", build, status=1)

    def test_build_report_ownership_respects_filesystem_case(self):
        project, build = self.root / "work", self.root / "tree"
        project.mkdir()
        (project / "oops.cpp").write_text("#error blocked\n", encoding="utf-8")
        self.raw("verify", project, "--build-dir", build, status=1)
        original = (build / "verification.json").read_bytes()
        for source, target in ((self.root / "WORK", build), (project, self.root / "TREE")):
            with self.subTest(source=source, target=target):
                if not source.exists():
                    source.mkdir()
                    (source / "oops.cpp").write_text("#error blocked\n", encoding="utf-8")
                if not target.exists():
                    target.mkdir()
                    (target / "verification.json").write_bytes(original)
                same = source.samefile(project) and target.samefile(build)
                self.raw("verify", source, "--build-dir", target, status=1 if same else 2)
                if not same:
                    self.assertEqual((target / "verification.json").read_bytes(), original)

    def test_legacy_junit_counts_are_insufficient_for_replacement(self):
        project = self.root / "project"
        project.mkdir()
        (project / "oops.cpp").write_text("#error blocked\n", encoding="utf-8")
        build = self.root / "tree"
        args = ["verify", project, "--build-dir", build, "--json"]
        record = build / "verification.json"
        previous = json.loads(self.raw(*args, status=1).stdout)
        del previous["managed_reports"]
        previous["tests"] = {"tests": 1, "failures": 0, "errors": 0, "disabled": 0, "skipped": 0}
        record.write_text(json.dumps(previous), encoding="utf-8")
        xml = build / "ctest.xml"
        foreign = b'<testsuite tests="1"><testcase name="mine"/></testsuite>'
        xml.write_bytes(foreign)
        self.raw(*args, status=2)
        self.assertEqual(xml.read_bytes(), foreign)
        self.assertEqual(json.loads(record.read_text(encoding="utf-8")), previous)

    def test_build_report_ownership_survives_an_interrupted_publication(self):
        project = self.root / "work"
        project.mkdir()
        (project / "oops.cpp").write_text("#error blocked\n", encoding="utf-8")
        build = self.root / "tree"
        args = ["verify", project, "--build-dir", build, "--json"]
        record = build / "verification.json"
        proof = json.loads(self.raw(*args, status=1).stdout)
        self.assertEqual(proof["managed_reports"], {})
        for name, contents in (
                ("ctest.xml", b'<testsuite tests="1"><testcase name="mine"/></testsuite>'),
                ("capabilities.json", b'{"compiler":"x","features":{},"profile_flags":[],"artifacts":{}}')):
            with self.subTest(name=name):
                sibling = build / name
                sibling.write_bytes(contents)
                self.raw(*args, status=2)
                self.assertEqual(sibling.read_bytes(), contents)
                digest = hashlib.sha256(contents).hexdigest()
                proof["pending_report"] = {name: digest}
                record.write_text(json.dumps(proof), encoding="utf-8")
                proof = json.loads(self.raw(*args, status=1).stdout)
                self.assertNotIn("pending_report", proof)
                self.assertEqual(proof["managed_reports"][name], digest)
                sibling.write_bytes(contents + b"\n")
                self.raw(*args, status=2)
                self.assertEqual(sibling.read_bytes(), contents + b"\n")
                sibling.write_bytes(contents)

    def port(self, *, status=0, bench=False):
        self.manifest.write_text(json.dumps(self.data), encoding="utf-8")
        args = ["port", "bench" if bench else "check", self.manifest, "--json"]
        if bench:
            args += ["--runs", "3", "--warmup", "2"]
        report = json.loads(self.raw(*args, status=status).stdout)
        self.assertEqual(report["exit_code"], status)
        self.assertEqual(report["ok"], status == 0)
        return report

    def test_exact_streams_nonzero_exit_and_literal_arguments(self):
        code = ("import sys; assert sys.argv[1:] == ['', 'space and λ', 'a;b', '$HOME']; "
                "sys.stderr.buffer.write(b'\\x00\\xff');" + ECHO + "; raise SystemExit(37)")
        for actor in ("reference", "candidate"):
            self.data[actor]["argv"][-1] = code
        entry = self.data["cases"][0]
        entry["args"] = ["", "space and λ", "a;b", "$HOME"]
        entry["expect"].pop("stderr")
        entry["expect"].update(returncode=37, stderr_base64="AP8=")
        report = self.port()
        self.assertEqual(report["cases"][0]["candidate"]["stderr"]["preview_base64"], "AP8=")

    def test_wrong_reference_blocks_before_candidate(self):
        self.data["cases"][0]["expect"]["stdout_base64"] = "AQ=="
        report = self.port(status=2, bench=True)
        self.assertIsNone(report["cases"][0]["candidate"])
        self.assertEqual(report["benchmarks"], [])
        self.assertEqual(report["benchmark_status"], "skipped")

    def test_non_utf8_difference_cannot_earn_measurements(self):
        self.data["candidate"]["argv"][-1] = "import sys; sys.stdout.buffer.write(b'\\0\\xfe\\r\\x1a')"
        report = self.port(status=1, bench=True)
        self.assertEqual(report["cases"][0]["differences"], ["stdout"])
        self.assertEqual(report["benchmarks"], [])

    def test_alternating_pairs_exclude_warmup_and_redact_environment(self):
        overrides = {"CPPE_FIXTURE": "only-visible-to-the-child", "CPPE_EXTRA": "λ🦀\n\t\\\x7f"}
        self.data["candidate"]["env"] = overrides
        report = self.port(bench=True)
        self.assertNotIn("only-visible-to-the-child", json.dumps(report))
        fingerprint = hashlib.sha256(json.dumps(overrides, sort_keys=True).encode()).hexdigest()
        self.assertEqual(report["commands"]["candidate"]["environment_overrides_sha256"], fingerprint)
        row = report["benchmarks"][0]
        self.assertEqual(len(row["observations"]), 10)
        self.assertEqual([x["actor"] for x in row["observations"][:4]], ["reference", "candidate", "candidate", "reference"])
        self.assertEqual(len(row["paired_ratios"]), 3)
        self.assertEqual(len(row["reference"]["samples_seconds"]), 3)
        a = row["reference"]["samples_seconds"]
        b = row["candidate"]["samples_seconds"]
        ratios = [x / y for x, y in zip(a, b)]
        self.assertEqual(row["median_paired_ratio"], statistics.median(ratios))
        self.assertEqual(row["median_ratio_by_order"]["AB"], statistics.median(ratios[::2]))
        self.assertEqual(row["median_ratio_by_order"]["BA"], statistics.median(ratios[1::2]))
        self.assertEqual(row["candidate_faster_pairs"], sum(x > y for x, y in zip(a, b)))

    def test_process_report_escapes_text_and_preserves_prior_evidence(self):
        self.data["name"] = "run <img src=x>"
        self.data["cases"][0]["id"] = "<script>input</script>"
        self.manifest.write_text(json.dumps(self.data), encoding="utf-8")
        page, data = self.root / "report.html", self.root / "evidence.json"
        args = ["port", "bench", self.manifest, "--runs", 3, "--warmup", 1, "--html", page, "--output", data]
        self.raw(*args, status=0)
        markup = page.read_text(encoding="utf-8")
        self.assertIn("run &lt;img src=x&gt;", markup)
        self.assertNotIn("<script>", markup)
        self.assertNotIn(str(self.root), markup)
        self.assertIn("Paired samples", markup)
        self.assertIn("1 behavior check · 3 pairs per workload · 1 warmup pair<", markup)
        report = json.loads(data.read_bytes())
        self.assertTrue(report["ok"])
        row = report["benchmarks"][0]
        by_order = list(row["median_ratio_by_order"].values())
        self.assertEqual(row["order_reversal"], min(by_order) < 1 < max(by_order))
        self.assertEqual("AB and BA favor different implementations" in markup, row["order_reversal"])
        self.raw(*args, status=2)
        self.assertEqual(page.read_text(encoding="utf-8"), markup)
        other = self.root / "same"
        self.raw("port", "check", self.manifest, "--html", other, "--output", other, status=2)
        self.assertFalse(other.exists())
        self.data["candidate"]["argv"][-1] = "pass"
        self.manifest.write_text(json.dumps(self.data), encoding="utf-8")
        self.raw("port", "bench", self.manifest, "--html", other, status=1)
        self.assertIn("Timing withheld", other.read_text(encoding="utf-8"))

    def test_unstable_warmup_suppresses_every_ratio(self):
        code = ("import sys; from pathlib import Path; p=Path('seen'); "
                "sys.stdout.buffer.write(b'bad' if p.exists() else sys.stdin.buffer.read()); p.touch()")
        self.data["candidate"]["argv"][-1] = code
        row = self.port(status=1, bench=True)["benchmarks"][0]
        self.assertEqual(row["status"], "unstable-or-failed")
        self.assertNotIn("paired_ratios", row)
        self.assertNotIn("order_reversal", row)
        self.assertNotIn("reference_over_candidate_median_ratio", row)

    def test_modified_input_fixture_blocks_comparison(self):
        fixture = self.root / "fixture.bin"
        test = self.data["cases"][0]
        fixture.write_bytes(base64.b64decode(test.pop("stdin_base64")))
        test["stdin_file"] = fixture.name
        self.data["candidate"]["argv"][-1] = "from pathlib import Path; Path('fixture.bin').write_bytes(b'changed'); " + ECHO
        report = self.port(status=2, bench=True)
        self.assertFalse(report["artifacts_unchanged"])
        self.assertEqual(report["benchmarks"], [])
        self.assertEqual(report["benchmark_status"], "skipped")

    def test_missing_executable_is_a_blocked_launch(self):
        self.data["candidate"]["argv"] = ["missing-tool-cppe-9325"]
        report = self.port(status=2)
        self.assertEqual(report["cases"][0]["candidate"]["failure"], "launch")

    def test_timeout_and_output_limit_are_bounded(self):
        for limit, value, code, failure in (
                ("timeout_seconds", 1, "import time; time.sleep(20)", "timeout"),
                ("output_limit_bytes", 4096, "import sys; sys.stdout.buffer.write(b'a'*1000000)", "output_limit")):
            with self.subTest(limit=limit):
                self.data[limit] = value
                self.data["candidate"]["argv"][-1] = code
                row = self.port(status=1)["cases"][0]["candidate"]
                self.assertEqual(row["failure"], failure)
                self.assertLessEqual(row["stdout"]["bytes"] + row["stderr"]["bytes"], 4096)
                del self.data[limit]

    def test_reject_invalid_contract_before_execution(self):
        self.data["reference"]["argv"][-1] = "from pathlib import Path; Path('executed').touch()"
        base = json.dumps(self.data)
        for text in [base.replace('"name":', '"missing":'), base.replace('"returncode": 0', '"returncode": -11'),
                     base.replace('"schema_version": 1', '"schema_version": true'),
                     base.replace('"schema_version": 1', '"schema_version": 1, "schema_version": 1'),
                     base.replace('"stdin_base64":', '"stdin": "", "stdin_base64":'),
                     base.replace("AP8NGg==", "===!"), base.replace('"benchmark": true', '"benchmark": 1'),
                     base.replace('"binary"', '""'), base.replace('"argv":', '"argv2":')]:
            self.manifest.write_text(text, encoding="utf-8")
            self.raw("port", "check", self.manifest, status=2)
            self.assertFalse((self.root / "executed").exists())

    def test_native_example_matches_python_port_cases_and_fixtures(self):
        native, reference = self.root / "native", self.root / "oracle"
        invoke("port", "example", native, "--library", expected=0)
        ledger_example(reference, library=True)
        for path in ["port.json", "port-native.json", "port-cpp-consumer.json"]:
            self.assertEqual(json.loads((native/path).read_bytes()), json.loads((reference/path).read_bytes()))
        for fixture in (reference / "fixtures").iterdir():
            self.assertEqual(fixture.read_bytes(), (native / "fixtures" / fixture.name).read_bytes())

    def test_no_interpreter_required_for_standalone_commands(self):
        env = dict(os.environ, CPPE_SKILL_ROOT=str(SKILL), PATH="", CPPE_PYTHON="missing-interpreter")
        for args in (["features", "checked_add", "--source", "--json"], ["eval", "list", "--json"],
                     ["asm", "example", str(self.root / "lab")], ["port", "example", str(self.root / "ledger")],
                     ["eval", "prepare", "bounded_queue", str(self.root / "grader"), "--json"],
                     ["lint", str(self.root / "lab"), "--strict", "--json"]):
            result = subprocess.run([str(CLI), *args], env=env, cwd=self.root, capture_output=True, timeout=30)
            self.assertEqual(result.returncode, 0, (args, result.stderr[:500]))
            self.assertTrue(json.loads(result.stdout))
        independent_oracle(self.root / "lab/workload.txt")

    def test_grading_does_not_run_candidate_configuration(self):
        for task, unit in (("checked_total", "total"), ("bounded_queue", "queue"), ("ranked_selection", "selection")):
            target = self.root / task
            invoke("eval", "prepare", task, target, "--json", expected=0)
            interface = target / "src" / (unit + ".cppm")
            interface.write_bytes(interface.read_bytes() + b"\nexport int changed();")
            report = invoke("eval", "grade", task, target, "--json", expected=1)
            self.assertFalse(report["interface"]["ok"])
            self.assertNotIn("verification", report)
            interface.write_bytes(b"\xff")
            report = invoke("eval", "grade", task, target, "--json", expected=1)
            self.assertTrue(report["input_errors"])

    def test_cli_guards_and_non_overwrite(self):
        target = self.root / "evidence.json"
        target.write_text("unchanged", encoding="utf-8")
        for args in (["asm", "inspect", CLI, "--symbol", "main", "--output", target],
                     ["asm", "inspect", CLI, "--symbol", "main", "--loop", "1"],
                     ["asm", "bench", self.root, "--runs", "2"], ["asm", "bench", self.root, "--warmup", "-1"],
                     ["asm", "sweep", self.root, "--rounds", "5"],
                     ["asm", "sweep", self.root, "--min-gain", "100"],
                     ["asm", "sweep", self.root, "--rounds", "1", "--min-gain", "3"],
                     ["asm", "bench", self.root, "--rounds", "4"],
                     ["asm", "example", self.root], ["eval", "prepare", "checked_total", self.root],
                     ["init", self.root, "--name", "../escape"], ["install", "--project", self.root, "--agent", "unknown"]):
            self.raw(*args, status=2)
        self.assertEqual(target.read_text(encoding="utf-8"), "unchanged")


if __name__ == "__main__":
    unittest.main()
