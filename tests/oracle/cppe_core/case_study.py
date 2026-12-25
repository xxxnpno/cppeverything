"""Generate a complete, inspectable Python-to-C++ behavioral port."""
import base64
import json
import os
from pathlib import Path
import random
import shutil

from .scaffold import SKILL_ROOT, init_project, install_skill


def ledger_example(destination: Path, agent: str | None = None, *, library: bool = False) -> dict:
    destination = destination.resolve()
    init_project(destination, "cppe_ledger", ["checked_add", "function_ref"] if library else ["checked_add"])
    for relative in ("src/total.cpp", "src/total.cppm", "tests/total_test.cpp"):
        (destination / relative).unlink()
    source = SKILL_ROOT / "assets/ports/ledger"
    shutil.copytree(source, destination, dirs_exist_ok=True)
    cmake = (destination / "CMakeLists.txt").read_text(encoding="utf-8")
    cmake = cmake.replace("src/total.cppm", "src/ledger.cppm src/platform.cppm")
    cmake = cmake.replace("src/total.cpp", "src/ledger.cpp")
    cmake = cmake.replace("tests/total_test.cpp", "tests/ledger_test.cpp").replace("total_behavior", "ledger_behavior")
    cmake = cmake[:cmake.index("add_test(NAME cli_smoke")]
    cmake += """
if(WIN32)
  target_sources(cppe_ledger_core PRIVATE src/platform_windows.cpp)
else()
  target_sources(cppe_ledger_core PRIVATE src/platform_posix.cpp)
endif()
"""
    (destination / "CMakeLists.txt").write_text(cmake, encoding="utf-8")
    policy = (destination / "cppe.toml").read_text(encoding="utf-8")
    policy = policy.replace("allow_preprocessor = []", 'allow_preprocessor = ["src/platform_windows.cpp"]')
    (destination / "cppe.toml").write_text(policy, encoding="utf-8")
    (destination / "AGENTS.md").write_text(
        "Read CONTRACT.md before changing behavior. Preserve byte-level I/O, prefix overflow, "
        "error precedence and owned results. Use port.json to compare the Python reference and C++ port.\n",
        encoding="utf-8")
    (destination / "CLAUDE.md").write_text("Read AGENTS.md and CONTRACT.md.\n", encoding="utf-8")
    cases = []

    def case(name, data, output=b"", error=None, benchmark=False):
        record = {"id": name,
                      "expect": {"returncode": 2 if error else 0,
                                 "stdout_base64": base64.b64encode(output).decode("ascii"),
                                 "stderr": f"error={error}\n" if error else ""}, "benchmark": benchmark}
        if len(data) > 65536:
            fixture = destination / f"fixtures/{name}.bin"
            fixture.parent.mkdir(exist_ok=True)
            fixture.write_bytes(data)
            record["stdin_file"] = fixture.relative_to(destination).as_posix()
        else:
            record["stdin_base64"] = base64.b64encode(data).decode("ascii")
        cases.append(record)

    case("empty", b"")
    case("order-and-repeat", b"z\t5\na\t-2\nz\t-1", b"a\t-2\nz\t4\n")
    case("crlf", b"a\t1\r\na\t2\r\n", b"a\t3\n")
    case("terminal-cr", b"a\t1\r", b"a\t1\n")
    case("negative-zero", b"a\t-0", b"a\t0\n")
    case("extremes", b"a\t-9223372036854775808\na\t9223372036854775807", b"a\t-1\n")
    case("full-width-output", b"large\t9223372036854775807\nsmall\t-9223372036854775808",
         b"large\t9223372036854775807\nsmall\t-9223372036854775808\n")
    case("beyond-binary64-exact-integer", b"a\t9007199254740993\nb\t-9007199254740993",
         b"a\t9007199254740993\nb\t-9007199254740993\n")
    case("positive-prefix-overflow", b"a\t9223372036854775807\na\t1\na\t-1", error="overflow")
    case("negative-prefix-overflow", b"a\t-9223372036854775808\na\t-1", error="overflow")
    case("numeric-range", b"a\t9223372036854775808", error="overflow")
    case("huge-number", b"a\t" + b"9" * 6000, error="overflow")
    case("grammar-before-range", b"a\t" + b"9" * 6000 + b"x", error="invalid_record")
    case("record-before-number", b"A\t9223372036854775808", error="invalid_record")
    case("atomic-output", b"a\t1\nb\tbad", error="invalid_record")
    invalid = [b"\n", b"a\t01", b"a\t+1", b"a\t-", b"a\t1\t2", b"\t1", b"a\t 1",
               b"a\t1 ", b"a\t1\x00", b"a\t1\x1a", b"\xff\t1", b"a\t\xd9\xa1", b"a" * 33 + b"\t1"]
    for index, data in enumerate(invalid):
        case(f"invalid-{index}", data, error="invalid_record")
    many = b"".join(f"a{index}\t1\n".encode() for index in range(4096))
    ordered = b"".join(account + b"\t1\n" for account in sorted(f"a{index}".encode() for index in range(4096)))
    case("account-limit", many, ordered)
    case("account-limit-existing", many + b"a0\t1", ordered.replace(b"a0\t1\n", b"a0\t2\n"))
    case("account-limit-exceeded", many + b"other\t1", error="too_many_accounts")
    # Exactly 1 MiB: 262143 four-byte lines and a four-byte final record without LF.
    exact = b"a\t0\n" * 262143 + b"a\t10"
    case("input-limit", exact, b"a\t10\n")
    case("input-limit-exceeded", exact + b"\n", error="input_too_large")
    rng = random.Random(261107)
    for index in range(40):
        balances = {}
        records = []
        for _ in range(rng.randint(1, 150)):
            account = f"account_{rng.randrange(12)}"
            delta = rng.randint(-100000, 100000)
            balances[account] = balances.get(account, 0) + delta
            records.append(f"{account}\t{delta}")
        data = ("\n".join(records) + ("\n" if index % 2 else "")).encode("ascii")
        output = "".join(f"{account}\t{balance}\n" for account, balance in sorted(balances.items())).encode("ascii")
        case(f"seeded-valid-{index}", data, output)
    for records, accounts in ((100, 10), (10000, 100), (50000, 1000)):
        balances = {}
        chunks = []
        for index in range(records):
            account, delta = f"account_{index % accounts}", index % 101 - 50
            balances[account] = balances.get(account, 0) + delta
            chunks.append(f"{account}\t{delta}\n")
        output = "".join(f"{account}\t{balance}\n" for account, balance in sorted(balances.items())).encode("ascii")
        data = "".join(chunks).encode("ascii")
        if len(data) > 1024 * 1024:
            raise ValueError("Internal benchmark generator exceeded the input contract")
        fixture = destination / f"fixtures/records-{records}.tsv"
        fixture.parent.mkdir(exist_ok=True)
        fixture.write_bytes(data)
        case(f"workload-{records}", b"", output, benchmark=True)
        del cases[-1]["stdin_base64"]
        cases[-1]["stdin_file"] = fixture.relative_to(destination).as_posix()
    executable = "cppe_ledger.exe" if os.name == "nt" else "cppe_ledger"
    manifest = {"schema_version": 1, "name": "ledger-python-to-cpp", "timeout_seconds": 10,
                "reference": {"argv": ["{python}", "{root}/reference.py"], "artifacts": ["reference.py"]},
                "candidate": {"argv": ["{root}/build/release/" + executable],
                              "artifacts": ["src/ledger.cpp", "src/ledger.cppm", "src/main.cpp", "src/platform.cppm",
                                            "src/platform_windows.cpp", "src/platform_posix.cpp"]},
                "cases": cases}
    (destination / "port.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    if library:
        _native_extension(destination, manifest)
    if agent:
        install_skill(destination, agent)
    return {"project": str(destination), "manifest": str(destination / "port.json"),
            "cases": len(cases), "benchmark_cases": 3, "seed": 261107, "native_library": library}


def _native_extension(destination: Path, manifest: dict) -> None:
    shutil.copytree(SKILL_ROOT / "assets/ports/native_ledger", destination, dirs_exist_ok=True)
    cmake = (destination / "CMakeLists.txt").read_text(encoding="utf-8")
    cmake = cmake.replace("project(cppe_ledger", "set(CMAKE_POSITION_INDEPENDENT_CODE ON)\nproject(cppe_ledger")
    cmake = cmake.replace("LANGUAGES CXX)", "LANGUAGES C CXX)")
    cmake += '\ninclude(cmake/native.cmake)\n'
    (destination / "CMakeLists.txt").write_text(cmake, encoding="utf-8")
    policy = (destination / "cppe.toml").read_text(encoding="utf-8").replace(
        'roots = ["src", "tests"]', 'roots = ["src", "tests", "include"]')
    policy = policy.replace('allow_preprocessor = ["src/platform_windows.cpp"]',
        'allow_preprocessor = ["src/platform_windows.cpp", "src/ledger_abi.cpp", "src/cpp_consumer.cpp", "tests/abi_guard_test.cpp", "include/cppe_ledger.h"]')
    (destination / "cppe.toml").write_text(policy, encoding="utf-8")
    native = json.loads(json.dumps(manifest))
    filename = "cppe_ledger_native.dll" if os.name == "nt" else "libcppe_ledger_native.so"
    native["name"] = "ledger-python-to-native-library"
    native["candidate"]["argv"] = ["{python}", "{root}/consumer.py", "{root}/build/release/" + filename]
    native["candidate"]["artifacts"] += ["binding.py", "consumer.py", "include/cppe_ledger.h",
        "src/ledger_abi.cpp", "src/abi_guard.cppm", "src/abi_guard.cpp", "build/release/" + filename]
    (destination / "port-native.json").write_text(json.dumps(native, indent=2) + "\n", encoding="utf-8")
    cpp = json.loads(json.dumps(native))
    cpp["name"] = "ledger-cpp-c-abi-consumer"
    suffix = ".exe" if os.name == "nt" else ""
    cpp["candidate"]["argv"] = ["{root}/build/release/cppe_ledger_cpp_consumer" + suffix]
    cpp["candidate"]["artifacts"] += ["src/cpp_consumer.cpp"]
    (destination / "port-cpp-consumer.json").write_text(json.dumps(cpp, indent=2) + "\n", encoding="utf-8")
