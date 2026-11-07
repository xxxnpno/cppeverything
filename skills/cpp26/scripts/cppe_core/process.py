"""Bounded subprocesses with argument arrays, never shell interpolation."""
from pathlib import Path
import subprocess
import time


def run(command: list[str], cwd: Path, timeout: int = 180) -> dict:
    started = time.monotonic()
    try:
        result = subprocess.run(command, cwd=cwd, capture_output=True, text=True,
                                errors="replace", timeout=timeout, shell=False)
        return {"command": command, "returncode": result.returncode,
                "output": (result.stdout + result.stderr)[-16000:],
                "seconds": round(time.monotonic() - started, 3)}
    except (OSError, subprocess.TimeoutExpired) as error:
        return {"command": command, "returncode": -1, "output": str(error),
                "seconds": round(time.monotonic() - started, 3)}
