"""Reproduce the linter study. The native CLI performs all comparisons and timing."""
import argparse
import io
import json
from pathlib import Path
import subprocess
import tempfile
import zipfile

from native_cli import CLI, SKILL, ROOT

CORPUS_REVISION = "4b79dedad248f74666548dad4216079fca0c589e"
FILES = ["cppe.toml", "skills/cpp26/native/src", "skills/cpp26/native/tests",
         "skills/cpp26/assets", "tests/fixtures"]


def corpus(path):
    # Read only tracked ordinary blobs in the pinned revision. No checkout or branch changes.
    data = subprocess.check_output(["git", "archive", "--format=zip", CORPUS_REVISION, "--", *FILES], cwd=ROOT)
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for item in archive.infolist():
            if item.is_dir():
                continue
            output = path / item.filename
            if not output.resolve().is_relative_to(path.resolve()):
                raise ValueError(f"Unexpected study path {item.filename}")
            output.parent.mkdir(exist_ok=True, parents=True)
            output.write_bytes(archive.read(item))


def synthetic(path):
    path.mkdir()
    lines = ["import std; // using namespace std;", "std::vector<double> result{};",
             'struct widget {widget(const widget&)=delete("noncopyable");};',
             'auto text = R"ABC(\n#foo\n)ABC";',
             "template<typename ValueType> auto project(ValueType value) -> ValueType {return value;}",
             "auto x = std::move(value);"]
    for index in range(24):
        content = "\n".join(lines[(index + line) % len(lines)] for line in range(700)) + "\n"
        (path / f"bench-{index:02}.cpp").write_text(content, encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True, help="Release cppe executable for comparison")
    parser.add_argument("--candidate", type=Path, default=CLI)
    parser.add_argument("--output", type=Path, required=True, help="Fresh location for the full JSON evidence")
    parser.add_argument("--html", type=Path, help="Fresh location for a standalone HTML comparison")
    parser.add_argument("--runs", type=int, default=32)
    parser.add_argument("--warmup", type=int, default=4)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cppe-lint-study-") as temp:
        root = Path(temp)
        tree, stress = root / "source", root / "synthetic"
        corpus(tree)
        synthetic(stress)
        artifacts = sorted(p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file())

        def actor(program):
            return {"argv": [str(program.resolve(strict=True)), "--skill-root", str(SKILL)],
                    "artifacts": artifacts}

        def workload(name, directory, files, boundaries):
            line = f"{files} source files scanned; 0 findings; {boundaries} explicit boundary files.\n"
            return {"id": name, "args": ["lint", str(directory), "--strict"], "benchmark": True,
                    "expect": {"returncode": 0, "stdout": line, "stderr": ""}}

        study = {"schema_version": 1, "name": "C++26 linter",
                 "reference": actor(args.baseline), "candidate": actor(args.candidate),
                 "cases": [workload("Source tree", tree, 68, 8), workload("Larger files", stress, 24, 0)]}
        manifest = root / "benchmark.json"
        manifest.write_text(json.dumps(study, indent=2), encoding="utf-8")
        cmd = [str(args.candidate.resolve()), "--skill-root", str(SKILL), "port", "bench", str(manifest),
               "--runs", str(args.runs), "--warmup", str(args.warmup), "--output", str(args.output)]
        if args.html:
            cmd.extend(["--html", str(args.html)])
        return subprocess.run(cmd, check=False).returncode


if __name__ == "__main__":
    raise SystemExit(main())
