"""Compatibility launcher only. The native C++26 executable owns every command."""
import os
from pathlib import Path
import subprocess
import sys

SKILL = Path(__file__).resolve().parents[1]
BINARY = "cppe.exe" if os.name == "nt" else "cppe"


def main():
    if "CPPE_CLI" in os.environ:
        paths = [Path(os.environ["CPPE_CLI"]).resolve()]
    else:
        paths = [SKILL / "build/native/bin" / BINARY, SKILL / "native/build/bin" / BINARY]
        if len(SKILL.parents) >= 2 and (SKILL.parents[1] / "plugin.json").is_file():
            paths.append(SKILL.parents[1] / "build/native/bin" / BINARY)
    binary = next((path for path in paths if path.is_file()), None)
    if binary is None:
        print("Build the C++26 CLI first or set CPPE_CLI to the executable.\n"
              f'cmake -S "{SKILL / "native"}" -B "{SKILL / "build/native"}" -G Ninja -DCMAKE_BUILD_TYPE=Release\n'
              f'cmake --build "{SKILL / "build/native"}" --parallel 2', file=sys.stderr)
        return 2
    environment = dict(os.environ, CPPE_SKILL_ROOT=str(SKILL))
    environment.setdefault("CPPE_PYTHON", sys.executable)
    return subprocess.call([str(binary), *sys.argv[1:]], env=environment)


if __name__ == "__main__":
    raise SystemExit(main())
