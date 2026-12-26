"""Build and test real C/Python consumers, then reject compiled ABI mutations."""
import argparse
import base64
import json
import hashlib
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests/oracle"))
from native_cli import ledger_example, run_port, verify
from cppe_core.process import run
from cppe_core.execution import observe


def exported_symbols(project, compiler):
    program = "objdump" if os.name == "nt" else "nm"
    found = run([compiler, "-print-prog-name=" + program], project)
    executable = found["output"].strip() if not found["returncode"] else program
    resolved = shutil.which(executable)
    if not resolved:
        return {"ok": False, "error": "Compiler's binary-inspection tool was not found", "tool": executable}
    filename = "cppe_ledger_native.dll" if os.name == "nt" else "libcppe_ledger_native.so"
    command = [resolved, "-p"] if os.name == "nt" else [resolved, "-D", "--defined-only"]
    command.append(str(project / "build/release" / filename))
    output = observe(command, project)
    text = output.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
    names = []
    if os.name == "nt" and "[Ordinal/Name Pointer] Table" in text:
        section = text.split("[Ordinal/Name Pointer] Table", 1)[1].split("\n\n", 1)[0]
        names = [line.split()[-1] for line in section.splitlines() if re.match(r"\s*\[\s*\d+\]", line)]
    elif os.name != "nt":
        names = [parts[-1].split("@")[0] for line in text.splitlines()
                 if len(parts := line.split()) >= 3 and parts[-2] != "A"]
    expected = {"cppe_ledger_abi_version", "cppe_ledger_open", "cppe_ledger_close", "cppe_ledger_count", "cppe_ledger_read"}
    return {"ok": output.failure is None and output.returncode == 0 and set(names) == expected,
            "command": command, "returncode": output.returncode, "failure": output.failure,
            "exports": sorted(names), "expected": sorted(expected),
            "inspection_output_sha256": hashlib.sha256(output.stdout).hexdigest()}


def exercise(project, compiler, sanitize):
    ledger_example(project, library=True)
    records = []
    expected_ids = {case["id"] for case in json.loads((project / "port.json").read_text(encoding="utf-8"))["cases"]}

    def record(name, expected, actual, evidence):
        records.append({"name": name, "expected": expected, "actual": actual, "report": evidence})
        print(f"{name}: {actual}", flush=True)

    profiles = [("Debug", False), ("Release", False)] + ([("Debug", True)] if sanitize else [])
    for mode, instrumented in profiles:
        name = mode.lower() + ("-sanitize" if instrumented else "")
        proof = verify(project, compiler, mode, sanitize=instrumented)
        record(name + "-verification", True, proof["ok"], proof)
        if not proof["ok"]:
            return records
        binding = json.loads((project / "build" / name / "native-binding.json").read_text(encoding="utf-8"))
        corpus_ok = (binding["ok"] and len(binding["corpus_cases"]) == len(expected_ids) and
                     {case["id"] for case in binding["corpus_cases"]} == expected_ids and
                     all(case["ok"] for case in binding["corpus_cases"]))
        record(name + "-binding-corpus", True, corpus_ok, binding)
        cpp_manifest = json.loads((project / "port-cpp-consumer.json").read_text(encoding="utf-8"))
        cpp_manifest["candidate"]["argv"] = [argument.replace("build/release/", "build/" + name + "/")
                                                for argument in cpp_manifest["candidate"]["argv"]]
        cpp_manifest["candidate"]["artifacts"] = [path.replace("build/release/", "build/" + name + "/")
                                                    for path in cpp_manifest["candidate"]["artifacts"]]
        if instrumented:
            cpp_manifest["candidate"]["env"] = {"ASAN_OPTIONS": "detect_leaks=1", "LSAN_OPTIONS": "exitcode=23"}
        cpp_path = project / ("port-cpp-" + name + ".json")
        cpp_path.write_text(json.dumps(cpp_manifest), encoding="utf-8")
        comparison = run_port(cpp_path)
        record(name + "-c-abi-cpp-corpus", "passed", comparison["status"], comparison)
        if not comparison["ok"]:
            return records
        if name == "debug":
            # Preserve size and mtime so only content distinguishes this valid C mutation.
            consumer = project / "tests/c_consumer.c"
            original = consumer.read_bytes()
            stamp = consumer.stat()
            check = b"cppe_ledger_abi_version() != 1"
            if original.count(check) != 1:
                raise ValueError("C consumer version mutation no longer applies")
            try:
                consumer.write_bytes(original.replace(check, b"cppe_ledger_abi_version() != 2"))
                os.utime(consumer, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                changed = verify(project, compiler, mode)
                rejected = (not changed["ok"] and changed.get("clean_first") is True
                            and changed["inputs_sha256"] != proof["inputs_sha256"]
                            and changed.get("tests", {}).get("failures") == 1
                            and ET.parse(project / "build/debug/ctest.xml").find(
                                "./testcase[@name='native_c_consumer']/failure") is not None)
                record("same-mtime-c-consumer-rejected", True, rejected, changed)
            finally:
                consumer.write_bytes(original)
                os.utime(consumer, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
            restored = verify(project, compiler, mode)
            recovered = (restored["ok"] and restored.get("clean_first") is True
                         and restored["inputs_sha256"] == proof["inputs_sha256"])
            record("restored-c-consumer-verified", True, recovered, restored)
            if not (rejected and recovered):
                return records
    inventory = exported_symbols(project, proof["capabilities"]["compiler"])
    record("native-export-inventory", True, inventory["ok"], inventory)
    # A mixed C/C++ build must apply experimental C++ flags only to C++ sources.
    policy = project / "cppe.toml"
    original_policy = policy.read_text(encoding="utf-8")
    policy.write_text(original_policy.replace('required_features = ["checked_add", "function_ref"]',
        'required_features = ["checked_add", "function_ref", "reflection", "contracts"]'), encoding="utf-8")
    try:
        flagged_build = project / "build/release-cxx-features"
        flagged = verify(project, compiler, "Release", build_dir=flagged_build)
        record("mixed-language-feature-profile", True, flagged["ok"], flagged)
        if not flagged["ok"]:
            return records
        commands = json.loads((flagged_build / "compile_commands.json").read_text(encoding="utf-8"))
        c_commands = [entry.get("command", " ".join(entry.get("arguments", []))) for entry in commands
                      if entry["file"].endswith("c_consumer.c")]
        cpp_commands = [entry.get("command", " ".join(entry.get("arguments", []))) for entry in commands
                        if entry["file"].endswith("abi_guard.cpp")]
        isolated = (bool(c_commands) and bool(cpp_commands) and
                    all("-freflection" not in command and "-fcontracts" not in command for command in c_commands) and
                    all("-freflection" in command and "-fcontracts" in command for command in cpp_commands))
        record("cxx-flags-excluded-from-c", True, isolated,
               {"c_compile_commands": c_commands, "cxx_compile_commands": cpp_commands})
    finally:
        policy.write_text(original_policy, encoding="utf-8")
    comparison = run_port(project / "port-native.json")
    record("python-consumer-differential", "passed", comparison["status"], comparison)
    measurement = run_port(project / "port-native.json", benchmark=True, runs=7, warmup=1)
    record("python-consumer-paired-measurements", "passed", measurement["status"], measurement)
    implementation = project / "src/ledger_abi.cpp"
    original = implementation.read_text(encoding="utf-8")
    mutations = [
        ("wrong-abi-version", 'cppe_ledger_abi_version() noexcept -> std::uint32_t { return 1; }',
                              'cppe_ledger_abi_version() noexcept -> std::uint32_t { return 2; }'),
        ("narrowed-balance", '*balance = row.balance;', '*balance = static_cast<std::int32_t>(row.balance);'),
    ]
    try:
        for name, old, new in mutations:
            if old not in original:
                raise ValueError(f"Mutation no longer applies: {name}")
            implementation.write_text(original.replace(old, new), encoding="utf-8")
            built = run(["cmake", "--build", str(project / "build/release"), "--parallel", "2"], project)
            record(name + "-build", 0, built["returncode"], built)
            if built["returncode"]:
                return records
            result = run_port(project / "port-native.json")
            record(name, "failed", result["status"], result)
    finally:
        implementation.write_text(original, encoding="utf-8")
    if sanitize:
        try:
            old = "const std::unique_ptr<cppe_ledger_handle> owned{handle};"
            if old not in original:
                raise ValueError("Native close mutation no longer applies")
            implementation.write_text(original.replace(old, "static_cast<void>(handle);"), encoding="utf-8")
            built = run(["cmake", "--build", str(project / "build/debug-sanitize"), "--parallel", "2"], project)
            record("leaking-close-build", 0, built["returncode"], built)
            if built["returncode"]:
                return records
            result = run_port(project / "port-cpp-debug-sanitize.json")
            detected = result["status"] == "failed" and any(
                b"LeakSanitizer" in base64.b64decode((case.get("candidate") or {}).get("stderr", {}).get("preview_base64", ""))
                for case in result["cases"])
            record("leaking-close-detected-by-native-host", True, detected, result)
        finally:
            implementation.write_text(original, encoding="utf-8")
        rebuilt = run(["cmake", "--build", str(project / "build/debug-sanitize"), "--parallel", "2"], project)
        record("restored-sanitizer-build", 0, rebuilt["returncode"], rebuilt)
        if rebuilt["returncode"]:
            return records
        result = run_port(project / "port-cpp-debug-sanitize.json")
        record("restored-native-leak-check", "passed", result["status"], result)
    built = run(["cmake", "--build", str(project / "build/release"), "--parallel", "2"], project)
    record("restored-build", 0, built["returncode"], built)
    if not built["returncode"]:
        result = run_port(project / "port-native.json")
        record("restored-differential", "passed", result["status"], result)
    return records


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--output", default="reports/native-controls.json")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cppe-native-controls-") as temporary:
        records = exercise(Path(temporary) / "native", args.cxx, args.sanitize)
    report = {"schema_version": 1, "kind": "native-library-controls", "model_calls": 0,
              "sanitizers_requested": args.sanitize,
              "ok": all(case["expected"] == case["actual"] for case in records), "cases": records}
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
