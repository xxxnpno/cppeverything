"""Use cppe's real assembly harness to compare its C++ tokenizers. No speed gate."""
import argparse
from pathlib import Path
import random
import re
import subprocess
import tempfile

from native_cli import ROOT, command

BASE = "a5daa8ba16dadedcd45b268925cbde1bd909d44c"
SOURCE = Path("skills/cpp26/native/src")
FIXTURES = ROOT / "tests/fixtures/lexer"
TOKEN = re.compile(rb"[a-zA-Z0-9_\x80-\xff]+|::|\.\.\.|[^ \t\r\n\v\f]")


def previous(name):
    return subprocess.check_output(["git", "show", f"{BASE}:{(SOURCE / name).as_posix()}"], cwd=ROOT)


def corpus():
    """An independent byte regex specifies every expected token offset and length."""
    rng = random.Random(826137)
    cases = [
        ("statement", 12000, b"std::vector<std::size_t> values{};\n"),
        ("template", 100, (b"template<typename ValueType, class... Elements> auto apply(ValueType value, "
                           b"Elements... elements) -> ValueType {\n    return std::invoke(value, elements...);\n}\n") * 32),
        ("module", 40, previous("disassembly.cppm")[:12000]),
        ("sparse", 120, (b" " * 128 + b"std::int64_t number{};\t\t\n") * 32),
        ("dense", 90, b"x=(y+z)*p[i]+token[i-1]++; a::b<c>::d(...);\n" * 96),
        ("all-bytes", 0, bytes(range(256))),
        ("empty", 0, b""),
    ]
    for index in range(512 - len(cases)):
        cases.append((f"random-{index}", 0, bytes(rng.choices(range(256), k=rng.randrange(0, 320)))))
    for name, calls, raw in cases:
        spans = [f" {m.start()} {len(m.group())}" for m in TOKEN.finditer(raw)]
        yield f"{name} {calls} {len(raw)} {raw.hex() or '-'} {len(spans)}{''.join(spans)}\n"


def unit(text, module, namespace, name):
    """Compile the real function body under a distinct module and symbol name."""
    def block(start, stop):
        begin = text.index(start)
        return text[begin:text.index(stop, begin)].strip()

    table = block("constexpr auto byte_kinds", "auto sanitize_source")
    body = block("auto lex(", "auto ascii_letter").replace("auto lex(", f"auto {name}(", 1)
    return f"module {module};\nimport std;\nnamespace {namespace} {{\n{table}\n{body}\n}}\n"


def prepare(lab):
    subprocess.run(command("asm", "example", lab), check=True, stdout=subprocess.DEVNULL)
    original = previous("lint.cppm").decode("utf-8")
    current = (ROOT / SOURCE / "lint.cppm").read_text(encoding="utf-8")

    def write(path, text):
        (lab / path).write_text(text, encoding="utf-8", newline="\n")

    build = (lab / "CMakeLists.txt").read_text(encoding="utf-8")
    # Keep the generated module graph and measurement driver. Replace the sum API and tests.
    write("CMakeLists.txt", build[:build.index("add_executable(hotpath ")] +
          "enable_testing()\ninclude(benchmark.cmake)\n")
    write("cppe.toml", '[scan]\nroots = ["src", "tests"]\n[benchmark]\n'
          'baseline_symbol = "before_lex"\ncandidate_symbol = "new_lex"\n')
    for file in ("total.cppm", "workload.cppm"):
        write("src/" + file, (FIXTURES / file).read_text(encoding="utf-8"))
    write("src/baseline.cpp", unit(original, "cppe.workload", "workload", "before_lex"))
    write("src/total.cpp", unit(current, "hotpath.total", "hotpath", "new_lex"))
    write("workload.txt", "".join(corpus()))


def reserve_variants(lab):
    """Keep the current lexer in trial zero. Change only the initial capacity."""
    code = (lab / "src/total.cpp").read_text(encoding="utf-8")
    current = "tokens.reserve(code.size() / 3 + 8);"
    if code.count(current) != 1:
        raise ValueError("Update the experiment for the current token reservation policy")
    capacities = {"grow": "", "fifth": "code.size() / 5", "third": "code.size() / 3",
                  "quarter_plus_8": "code.size() / 4 + 8", "half_plus_8": "code.size() / 2 + 8"}
    for name, expr in capacities.items():
        variant = lab / "variants" / f"{name}.cpp"
        line = f"tokens.reserve({expr});" if expr else ""
        variant.write_text(code.replace(current, line), encoding="utf-8", newline="\n")
        yield variant


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="Fresh JSON report")
    parser.add_argument("--html", type=Path, help="Fresh offline report")
    parser.add_argument("--runs", type=int, default=32)
    parser.add_argument("--warmup", type=int, default=4)
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--objdump", default="objdump")
    parser.add_argument("--reserve-sweep", action="store_true",
                        help="Compare five capacity policies with the current lexer in six balanced rounds")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cppe-lexer-") as temp:
        lab = Path(temp) / "tokenizer"
        prepare(lab)
        action = "sweep" if args.reserve_sweep else "bench"
        invocation = command("asm", action, lab, "--cxx", args.cxx, "--objdump", args.objdump,
                             "--runs", args.runs, "--warmup", args.warmup, "--output", args.output)
        if args.reserve_sweep:
            invocation.extend(["--rounds", "6", "--min-gain", "3"])
            for variant in reserve_variants(lab):
                invocation.extend(["--variant", str(variant)])
        if args.html:
            invocation.extend(["--html", str(args.html)])
        return subprocess.run(invocation).returncode


if __name__ == "__main__":
    raise SystemExit(main())
