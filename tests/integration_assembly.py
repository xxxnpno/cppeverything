"""Run a copied plugin's kernel workflow on real x86-64 artifacts. No speed gate."""
import argparse
from fractions import Fraction
import hashlib
import html
import json
import math
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests/oracle"))
from cppe_core.execution import observe
from native_cli import BINARY, CLI, command


def independent_oracle(path):
    """Recompute every generated prefix using arbitrary-precision integers."""
    seen = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        name, calls, length, expected, *raw = line.split()
        if name in seen or int(length) != len(raw) or int(calls) < 0:
            raise AssertionError(("workload metadata", name))
        total = 0
        for value in map(int, raw):
            total += value
            if not -(2**63) <= total < 2**63:
                total = "overflow"
                break
        if str(total) != expected:
            raise AssertionError(("wrong expected output", name, total, expected))
        seen.add(name)
    if len(seen) != 512 or not {"short", "mixed", "positive", "tail-33", "tail-65537"} <= seen:
        raise AssertionError("Incomplete workload")


def check_selection(report):
    """Recompute the selection from raw candidate timings, independently of the CLI."""
    selection = report["selection"]
    assert selection["status"] == "compared" and selection["reference_trial"] == 0
    assert report["rounds"] == 4 and selection["min_gain_percent"] == 3
    valid = [index for index, trial in enumerate(report["trials"]) if trial["result"]["ok"]]
    assert valid == [0, 1, 2]
    schedule = report["round_order"]
    assert schedule == [[0, 1, 2, 4], [4, 2, 1, 0], [1, 2, 0], [0, 2, 1]]
    results = [trial["result"] for trial in report["trials"]]
    code = [results[i]["assembly"]["candidate"] for i in valid]
    common = set(valid[1:])
    assert len(selection["workloads"]) == 3
    for pos, decision in enumerate(selection["workloads"]):
        readings = [results[i]["benchmarks"][pos] for i in valid]
        assert all(row["id"] == decision["id"] for row in readings)
        assert [x["trial"] for x in decision["comparisons"]] == valid[1:]
        for row in readings:
            assert [pair["order"] for pair in row["samples"]] == ["AB", "BA", "AB"] * 4
            assert [pair["round"] for pair in row["samples"]] == [i for i in range(1, 5) for _ in range(3)]
            assert median(p["candidate_ns"] for p in row["samples"]) / row["calls"] == row["candidate"]["median_ns_per_call"]

        def clock(trial, turn, order):
            return median(p["candidate_ns"] for p in readings[trial]["samples"]
                          if (not turn or p["round"] == turn) and (not order or p["order"] == order))

        eligible = []
        for comparison in decision["comparisons"]:
            index = comparison["trial"]

            def reduction(turn, order=None):
                original = clock(0, turn, order)
                return 100 * Fraction(original - clock(index, turn, order)) / Fraction(original)

            pooled = reduction(None)
            pooled_ab, pooled_ba = (reduction(None, order) for order in ("AB", "BA"))
            gains = [reduction(r) for r in range(1, 5)]
            ab, ba = (median(reduction(r, order) for r in range(1, 5)) for order in ("AB", "BA"))
            assert all(math.isclose(x, y, abs_tol=1e-10)
                       for x, y in zip(gains, comparison["round_gain_percent"], strict=True))
            for key, value in (("pooled", pooled), ("worst", min(gains)), ("median", median(gains)),
                               ("ab", ab), ("ba", ba), ("pooled_ab", pooled_ab), ("pooled_ba", pooled_ba)):
                assert math.isclose(value, comparison[f"{key}_gain_percent"], abs_tol=1e-10)
            qualifies = (min(*gains, ab, ba, pooled, pooled_ab, pooled_ba) >= 3 and
                         code[index]["code_sha256"] != code[0]["code_sha256"])
            assert qualifies == comparison["qualified"]
            if qualifies:
                eligible.append((-min(gains), code[index]["metrics"]["bytes"], index))
        common.intersection_update(item[2] for item in eligible)
        assert decision["preferred_trial"] == (min(eligible)[2] if eligible else 0)
    assert sorted(common) == selection["all_workloads"]


def exercise(root: Path, args, evidence: dict) -> None:
    subprocess.run(command("install", "--project", root, "--agent", "codex"), cwd=root, timeout=60, check=True)
    skill = root / ".agents/skills/cpp26"
    if (skill / "scripts/cppe_core").exists():
        raise AssertionError("The test-only Python implementation must stay outside the distribution")
    binary_path = CLI
    if args.build_copy:
        build = skill / "build/native"
        configure = ["cmake", "-S", str(skill / "native"), "-B", str(build), "-G", "Ninja",
                     "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_COMPILER=" + args.cxx]
        if args.deps:
            for name in ("json", "tomlplusplus", "pugixml"):
                directory = (args.deps / (name + "-src")).resolve(strict=True)
                configure.append(f"-DFETCHCONTENT_SOURCE_DIR_{name.upper()}={directory.as_posix()}")
        subprocess.run(configure, cwd=root, check=True, timeout=300)
        subprocess.run(["cmake", "--build", str(build), "--parallel", "2"], cwd=root, check=True, timeout=900)
        subprocess.run(["ctest", "--test-dir", str(build), "--output-on-failure"], cwd=root, check=True, timeout=120)
        binary_path = build / "bin" / BINARY
    invocation = [str(binary_path), "--python", "intentionally-missing-python"]
    if not args.build_copy:
        invocation += ["--skill-root", str(skill)]
    evidence["standalone_build"] = args.build_copy
    project = root / "sum lab"

    def run(name, *argv, expected=0):
        result = observe([*invocation, *map(str, argv)], root, timeout=600)
        if result.failure or result.returncode != expected:
            raise RuntimeError(f"{name}: {result.failure or result.returncode} "
                               f"{result.stderr.decode(errors='replace')[:1000]} "
                               f"{result.stdout.decode(errors='replace')[-1000:]}")
        try:
            evidence[name] = json.loads(result.stdout)
        except (json.JSONDecodeError, UnicodeDecodeError) as error:
            raise RuntimeError(f"{name} returned exit {result.returncode} without a valid JSON report. "
                               f"{result.stderr.decode(errors='replace')[:1000]} "
                               f"{result.stdout.decode(errors='replace')[-1000:]}") from error
        print(f"{name} returned {expected}", flush=True)
        return evidence[name]

    def require(condition, reason):
        if not condition:
            raise RuntimeError(reason)

    example = run("example", "asm", "example", project)
    require(example["cases"] == 512, "Unexpected input corpus")
    independent_oracle(project / "workload.txt")
    run("debug", "verify", project, "--cxx", args.cxx, "--json")
    if args.sanitize:
        run("sanitize", "verify", project, "--cxx", args.cxx, "--sanitize", "--json")
    benchmark = ["asm", "bench", project, "--cxx", args.cxx, "--objdump", args.objdump,
                 "--runs", "3", "--warmup", "1", "--json"]
    html_path = root / "comparison.html"
    report = run("release", *benchmark, "--html", html_path)
    require(report["bindings"]["verified"], "Unverified symbol binding")
    require(not report["verification"]["clean_first"], "Fresh benchmark unnecessarily cleaned")
    page = html_path.read_text(encoding="utf-8")
    require(isinstance(report["processor"], str) and report["processor"] in html.unescape(page),
            "The offline comparison must include the available processor model")
    require("Content-Security-Policy" in page and "Paired samples" in page and "<script" not in page
            and str(project) not in page and project.as_posix() not in page, "Unexpected HTML report contents")
    require(report["cases"] == 512 and [row["id"] for row in report["benchmarks"]] ==
            ["short", "positive", "mixed"], "Missing benchmark inputs")
    require(all([s["order"] for s in row["samples"]] == ["AB", "BA", "AB"]
                and len(row["warmup"]) == 1 for row in report["benchmarks"]), "Incorrect pairing")
    build = project / "build/release"
    binary = build / ("cppe_bench.exe" if os.name == "nt" else "cppe_bench")
    flags = ["--objdump", args.objdump, "--json"]
    symbols = run("symbols", "asm", "list", binary, "--filter", "checked_total", *flags)
    require(len(symbols["symbols"]) == 1, "Missing or ambiguous checked_total")
    inspect = ["asm", "inspect", binary, "--symbol", "checked_total", *flags]
    pinned = ["--sequence", "add,jo", "--forbid", "call"] if args.expect_add_jo else []
    good = run("linked", *inspect, "--baseline-symbol", "bounds_total", *pinned)
    require(good["candidate"] == report["assembly"]["candidate"], "Measured and inspected code differ")
    require(good["comparison"]["diff"], "Missing before/after diff")
    for edge in good["candidate"]["back_edges"]:
        span = [item for item in good["candidate"]["instructions"]
                if edge["start"] <= item["offset"] <= edge["end"]]
        require(span and span[0]["offset"] == edge["start"] and span[-1]["offset"] == edge["end"]
                and edge["metrics"] == {
                    "bytes": sum(len(bytes.fromhex(item["bytes"])) for item in span),
                    "instructions": len(span),
                    "calls": sum(item["kind"] == "call" for item in span),
                    "conditional_branches": sum(item["kind"] == "conditional" for item in span),
                    "jumps": sum(item["kind"] == "jump" for item in span),
                }, "Wrong back-edge instruction span")
    if args.expect_add_jo:
        # On the pinned GCC build each instantiation has a direct call inside
        # the repetition loop. Check the actual targets between clock reads.
        targets = {int(good[key]["address"], 16) for key in ("baseline", "candidate")}
        timed = set()
        symbols = run("callers", "asm", "list", binary, "--filter", "::measure<", *flags)
        for index, symbol in enumerate(symbols["symbols"]):
            body = run(f"caller_{index}", "asm", "inspect", binary, "--symbol", symbol["name"], *flags)["candidate"]
            calls = [op for op in body["instructions"] if op["kind"] == "call"]
            clocks = [op["offset"] for op in calls if "steady_clock::now" in op["asm"]]
            for call in calls:
                if "target_offset" not in call:
                    continue
                address = int(body["address"], 16) + call["target_offset"]
                if address in targets and len(clocks) == 2 and any(
                        clocks[0] < edge["start"] <= call["offset"] <= edge["end"] < clocks[1]
                        for edge in body["back_edges"]):
                    timed.add(address)
        require(timed == targets, "Expected real calls to both kernels inside the timed loops")
    duplicate = observe([*invocation, *map(str, inspect), "--html", str(html_path)], root, timeout=30)
    require(duplicate.returncode == 2 and html_path.read_text(encoding="utf-8") == page, "Clobbered a report")
    application = build / ("hotpath.exe" if os.name == "nt" else "hotpath")
    linked_app = run("application", "asm", "inspect", application, "--symbol", "checked_total", *flags, *pinned)
    require(linked_app["candidate"]["code_sha256"] == good["candidate"]["code_sha256"],
            "The example measured different bytes from the linked application")
    bad = run("negative_guard", *inspect, "--max-instructions", "0", expected=1)
    require(not bad["checks"][0]["ok"], "Impossible instruction budget passed")
    unit, = [c["output"] for c in report["compile_commands"] if Path(c["file"]).name == "total.cpp"]
    run("object", "asm", "inspect", unit, "--symbol", "checked_total", *flags, *pinned)
    if args.llvm_mca:
        model_path = root / "model.html"
        result = run("model", *inspect, "--mca-cpu", "skylake", "--loop", "1",
                     "--llvm-mca", args.llvm_mca, "--html", model_path)
        model = result["model"]
        edge = result["candidate"]["back_edges"][0]
        span = [item for item in result["candidate"]["instructions"]
                if edge["start"] <= item["offset"] <= edge["end"]]
        require(model["summary"]["Iterations"] == 100
                and [(i["offset"], i["asm"]) for i in model["instructions"]] ==
                    [(i["offset"], i["display"]) for i in span]
                and len(span) * 100 == model["summary"]["Instructions"]
                and any(i["may_load"] for i in model["instructions"]), "Incomplete LLVM model")
        usage = [item["cycles"] for item in model["resources"]]
        require(usage and usage == sorted(usage, reverse=True) and min(usage) > 0
                and all(item["name"] and "\0" not in item["name"] for item in model["resources"]),
                "Missing or unordered resource pressure")
        rendered = model_path.read_text(encoding="utf-8")
        require(all(label in rendered for label in ("Resource pressure", "Back edges", "Cycles/op", "May load",
                                                    'href="#functionb')), "Missing LLVM detail in HTML")

    guard = run("timing_guard", *benchmark, "--max-bytes", "0", "--html", root / "guard.html", expected=1)
    require(guard["verification"]["ok"] and not guard["assembly"]["checks"][0]["ok"]
            and not guard["benchmarks"] and "execution" not in guard, "Rejected code was timed")
    require("Timing withheld" in (root / "guard.html").read_text(encoding="utf-8"), "Missing guard diagnostic")
    require(not guard["verification"]["clean_first"], "Unchanged benchmark unnecessarily rebuilt")

    # A content change can be invisible to Ninja when a checkout preserves timestamps.
    source = project / "src/total.cpp"
    saved = source.read_bytes()
    stamp = source.stat()

    # Build just the alternate library, then restore the original checkout.
    # A timestamp-only incremental build would relink the wrong implementation.
    artifacts = guard["verification"]["artifacts"]
    log = build / ".ninja_log"
    with (build / "total.vec.txt").open("a", encoding="utf-8") as notes:
        notes.write("STALE_VECTORIZER_DIAGNOSTIC\n")
    require(hashlib.sha256(log.read_bytes()).hexdigest() == artifacts["ninja_log_sha256"],
            "The verified build omitted its Ninja log")
    try:
        source.write_bytes((project / "variants/group4.cpp").read_bytes())
        subprocess.run(["cmake", "--build", build, "--target", "hotpath_core", "--parallel", "2"],
                       check=True, timeout=300)
    finally:
        source.write_bytes(saved)
        os.utime(source, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
    require(hashlib.sha256(log.read_bytes()).hexdigest() != artifacts["ninja_log_sha256"]
            and hashlib.sha256(binary.read_bytes()).hexdigest() == artifacts["benchmark_sha256"]
            and hashlib.sha256((build / "compile_commands.json").read_bytes()).hexdigest()
            == artifacts["compile_commands_sha256"], "Expected an isolated library rebuild")
    partial = run("partial_recovery", *benchmark)
    require(partial["verification"]["clean_first"] and partial["assembly"]["candidate"]["code_sha256"]
            == good["candidate"]["code_sha256"], "Reused an unverified library from a partial build")
    require("STALE_VECTORIZER_DIAGNOSTIC" not in (build / "total.vec.txt").read_text(
        encoding="utf-8", errors="replace"), "Outdated vectorizer notes survived a clean build")

    require(saved.count(b"return result;") == 1, "Stale-build mutation no longer applies")
    try:
        source.write_bytes(saved.replace(b"return result;", b"return INTENTIONAL_UNDEFINED_IDENTIFIER;"))
        os.utime(source, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
        # CMake regenerates this file without invalidating the old objects or Ninja log.
        (build / "build.ninja").unlink()
        stale = run("stale_source", *benchmark, expected=1)
        require(stale["verification"]["clean_first"] and "failed at build" in stale["error"]
                and not stale["benchmarks"] and "execution" not in stale, "Timed a stale binary")
    finally:
        source.write_bytes(saved)
        os.utime(source, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
    recovery = run("stale_recovery", *benchmark)
    require(recovery["verification"]["clean_first"] and recovery["bindings"]["verified"],
            "A failed rebuild left a reusable verification record")

    cmake = project / "CMakeLists.txt"
    original_cmake = cmake.read_bytes()
    try:
        cmake.write_bytes(original_cmake + b"\nset_tests_properties(kernel_contract PROPERTIES DISABLED TRUE)\n")
        disabled = run("disabled_contract", *benchmark, expected=1)
        require(disabled["verification"]["tests"]["disabled"] == 1 and not disabled["benchmarks"]
                and "kernel_contract" in disabled["error"] and "execution" not in disabled,
                "A disabled correctness test earned a speedup")
    finally:
        cmake.write_bytes(original_cmake)

    config = project / "cppe.toml"
    original_config = config.read_bytes()
    try:
        config.write_bytes(original_config.replace(b"bounds_total", b"temporary_label")
                           .replace(b"checked_total", b"bounds_total").replace(b"temporary_label", b"checked_total"))
        swapped = run("swapped", *benchmark, expected=2)
        require(swapped["verification"]["ok"] and not swapped["benchmarks"] and not swapped["bindings"]["verified"]
                and "binding mismatch" in swapped["error"], "Incorrect labels earned a speedup")
    finally:
        config.write_bytes(original_config)

    original = source.read_text(encoding="utf-8")
    marker = "    std::int64_t result{};"
    require(original.count(marker) == 1, "Mutation no longer applies")
    tail = "    if (values.size() == 33) { values = values.first(32); }\n"
    late = """    static bool seen{};
    if (values.size() == 8 && values.front() == 7) {
        if (seen) { return std::int64_t{0}; }
        seen = true;
    }
"""
    for name, mutation in [("dropped_tail", tail), ("unstable", late)]:
        source.write_text(original.replace(marker, mutation + marker), encoding="utf-8")
        broken = run(name, *benchmark, expected=1)
        stages = {s["name"]: s for s in broken["verification"]["stages"]}
        require(stages["build"]["status"] == "passed" and not broken["benchmarks"],
                f"{name} did not compile or produced misleading timing")
        if name == "dropped_tail":
            require("tail-33" in stages["test"]["details"]["output"], "Tail oracle did not catch mutation")
        else:
            require(stages["test"]["status"] == "passed" and "Unstable result" in broken["error"],
                    "Expected a mismatch during timing")
    source.write_text(original, encoding="utf-8")
    restored = run("restored", *benchmark)
    require(restored["assembly"]["candidate"]["code_sha256"] == good["candidate"]["code_sha256"],
            "Rebuilt implementation does not match the original code")
    if args.sweep:
        alternate = root / "dropped tail.cpp"
        alternate.write_text(original.replace(marker, tail + marker), encoding="utf-8")
        # This implementation passes CTest and the first timed process. Its next
        # process sees the marker in the isolated trial and returns a wrong value.
        changed = root / "second round.cpp"
        # Isolate I/O so GCC's split exception paths do not add a cold clone of the selected kernel.
        helper = """[[gnu::noinline]] auto timed_before() noexcept -> bool {
    static int seen{};
    if (seen == 0 && std::filesystem::exists("timed.marker")) { return true; }
    if (++seen == 2) { std::ofstream("timed.marker") << '1'; }
    return false;
}

"""
        mutation = """    if (values.size() == 8 && values.front() == 7 && timed_before()) {
        return std::int64_t{0};
    }
"""
        altered = original.replace("auto checked_total(", helper + "auto checked_total(")
        changed.write_text(altered.replace(marker, mutation + marker), encoding="utf-8")
        variants = [project / "variants" / f"group{width}.cpp" for width in (4, 8)]
        for width, path in zip((4, 8), variants, strict=True):
            require(f"values.first<{width}>()" in path.read_text(encoding="utf-8"),
                    "Missing grouped implementation in the generated project")
        duplicate = root / "copy.cpp"
        duplicate.write_bytes(variants[0].read_bytes())
        trials = run("sweep", "asm", "sweep", project, "--cxx", args.cxx, "--objdump", args.objdump,
                     "--variant", variants[0], "--variant", variants[1],
                     "--variant", duplicate,
                     "--variant", alternate, "--variant", changed, "--runs", 3, "--warmup", 0,
                     "--rounds", 4, "--min-gain", 3, "--json",
                     "--html", root / "sweep.html", expected=1)
        require(len(trials["trials"]) == 5 and not any(
            Path(trial["implementation"]).name == duplicate.name for trial in trials["trials"]),
            "Identical source copies must share a trial")
        passed, group4, group8, failed, later = (trial["result"] for trial in trials["trials"])
        require(later.get("failed_round") == 2 and not later["benchmarks"] and not later["ok"],
                "A later failure must invalidate all earlier measurements for that build")
        check_selection(trials)
        rendered = (root / "sweep.html").read_text(encoding="utf-8")
        require(all(label in rendered for label in ("Round-by-round evidence", "Pooled", "Linked from",
                                                   "Trial 0 · total.cpp · release",
                                                   "Trial 1 · group4.cpp · release", 'href="#build1"',
                                                   "failed in round 2")), "Missing comparison details")
        require(all(result["ok"] for result in (passed, group4, group8))
                and not failed["benchmarks"] and "tail-33" in failed["error"]
                and sorted(i for group in trials["code_groups"].values() for i in group) == [0, 1, 2],
                "Invalid trials must be excluded and every valid implementation measured")
        for result in (passed, group4, group8):
            proof = result["source_evidence"]
            require(proof["symbol"] == result["assembly"]["candidate"]["symbol"]
                    and proof["source"] == "src/total.cpp" and len(proof["object"]["sha256"]) == 64
                    and proof["link_map_sha256"] == result["verification"]["artifacts"]["link_map_sha256"]
                    and proof["definition"].endswith(("(total.cpp.o)", "(total.cpp.obj)"))
                    and Path(proof["archiver"]).is_file() and proof["member_sha256"] == proof["object"]["sha256"]
                    and proof["member_offset"] >= 68,
                    "Missing link between the requested translation unit and the measured symbol")
        require(len(trials["tradeoffs"]) == 3 and
                all(row["frontier"] and all(point["trial"] in (0, 1, 2) for point in row["frontier"])
                    for row in trials["tradeoffs"]),
                "A failed implementation influenced the time and size tradeoffs")
        require(source.read_text(encoding="utf-8") == original, "Sweep modified the project")

        # A quoted switch can override the optimization level earlier on the command line.
        decoy = project / "src/decoy.cpp"
        try:
            cmake.write_bytes(original_cmake + b'\nstring(APPEND CMAKE_CXX_FLAGS_RELEASE " \\"-O0\\"")\n')
            unoptimized = run("quoted_O0", *benchmark, expected=2)
            require("optimization level" in unoptimized["error"] and not unoptimized["benchmarks"],
                    "Quoted -O0 earned a Release measurement")
            # GNU ld takes the first satisfying archive member. The replacement
            # below defines the right symbol but its wrong answer never runs.
            cmake.write_bytes(original_cmake + b"\ntarget_sources(hotpath_core PRIVATE src/decoy.cpp)\n")
            decoy.write_text("auto decoy() -> int { return 11; }\n", encoding="utf-8")
            unrelated = run("decoy", "asm", "sweep", project, "--cxx", args.cxx, "--objdump", args.objdump,
                            "--source", "src/decoy.cpp", "--variant", alternate,
                            "--runs", 3, "--warmup", 0, "--json", expected=2)
            absent, unused = (t["result"] for t in unrelated["trials"])
            require(not unrelated["tradeoffs"] and not absent["benchmarks"] and "must define" in absent["error"]
                    and unused["verification"]["ok"] and not unused["benchmarks"]
                    and "did not supply" in unused["error"] and "total.cpp." in unused["error"],
                    "A compiled but unlinked source earned a speedup")
        finally:
            cmake.write_bytes(original_cmake)
            decoy.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--objdump", default="objdump")
    parser.add_argument("--llvm-mca", help="Also test modeling with this executable")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--sweep", action="store_true", help="Compile grouped and failing variants in isolation")
    parser.add_argument("--build-copy", action="store_true", help="Rebuild the CLI entirely inside the copied skill")
    parser.add_argument("--deps", type=Path, help="Reuse a CMake build's already verified _deps sources")
    parser.add_argument("--expect-add-jo", action="store_true", help="Check the pinned GCC x86-64 code shape")
    parser.add_argument("--output", type=Path, default=Path("reports/assembly-controls.json"))
    args = parser.parse_args()
    evidence = {"schema_version": 1, "kind": "assembly-controls", "ok": False}
    try:
        with tempfile.TemporaryDirectory(prefix="cppe-asm-") as directory:
            exercise(Path(directory), args, evidence)
        evidence["ok"] = True
    finally:
        args.output.parent.mkdir(exist_ok=True, parents=True)
        args.output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
