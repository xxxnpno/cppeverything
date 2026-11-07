"""Bounded subprocesses with argument arrays, never shell interpolation."""
from pathlib import Path
import subprocess
import time


def diagnostics(stdout: str, stderr: str, limit: int = 16000) -> tuple[str, bool]:
    output = stdout + stderr
    if len(output) <= limit:
        return output, False
    # Keep the first/last part of each stream so verbose stdout cannot erase stderr's cause.
    def clip(text, budget):
        if len(text) <= budget:
            return text
        head = budget * 3 // 4
        return text[:head] + "\n... output truncated ...\n" + text[-(budget - head):]
    stdout_budget = min(len(stdout), limit // 4) if stderr else limit
    stderr_budget = limit - stdout_budget
    return clip(stdout, stdout_budget) + clip(stderr, stderr_budget), True


def run(command: list[str], cwd: Path, timeout: int = 180) -> dict:
    started = time.monotonic()
    try:
        result = subprocess.run(command, cwd=cwd, capture_output=True, text=True,
                                errors="replace", timeout=timeout, shell=False)
        output, truncated = diagnostics(result.stdout, result.stderr)
        return {"command": command, "returncode": result.returncode,
                "output": output, "output_truncated": truncated,
                "seconds": round(time.monotonic() - started, 3)}
    except subprocess.TimeoutExpired as error:
        stdout = error.stdout or b""
        stderr = error.stderr or b""
        if isinstance(stdout, bytes):
            stdout = stdout.decode(errors="replace")
        if isinstance(stderr, bytes):
            stderr = stderr.decode(errors="replace")
        output, truncated = diagnostics(stdout, stderr)
        return {"command": command, "returncode": -1, "output": output + f"\nTimed out after {timeout}s",
                "output_truncated": truncated, "timed_out": True,
                "seconds": round(time.monotonic() - started, 3)}
    except OSError as error:
        return {"command": command, "returncode": -1, "output": str(error), "launch_error": True,
                "seconds": round(time.monotonic() - started, 3)}
