"""Bounded subprocesses with argument arrays, never shell interpolation."""
from pathlib import Path
import locale

from .execution import observe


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


def run(command: list[str], cwd: Path, timeout: int = 180, *, output_limit: int = 8 * 1024 * 1024) -> dict:
    observed = observe(command, cwd, timeout=timeout, output_limit=output_limit)
    encoding = locale.getpreferredencoding(False)
    output, truncated = diagnostics(observed.stdout.decode(encoding, errors="replace"),
                                    observed.stderr.decode(encoding, errors="replace"))
    result = {"command": command,
              "returncode": -1 if observed.failure else observed.returncode,
              "output": output, "output_truncated": truncated or observed.failure == "output_limit",
              "seconds": round(observed.seconds, 3)}
    if observed.failure == "launch":
        result.update(output=observed.detail, launch_error=True)
    elif observed.failure == "timeout":
        result.update(output=output + f"\nTimed out after {timeout}s", timed_out=True)
    elif observed.failure == "output_limit":
        result.update(output=output + f"\nProcess exceeded {output_limit} bytes of stdout/stderr",
                      output_limit_exceeded=True)
    elif observed.failure:
        result.update(output=output + f"\nExecution failure: {observed.failure}", execution_error=True)
    return result
