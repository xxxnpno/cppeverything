"""Byte-preserving, output-bounded execution for differential process checks."""
from dataclasses import dataclass
import os
from pathlib import Path
import signal
import subprocess
import threading
import time


@dataclass(frozen=True)
class Observation:
    returncode: int | None
    stdout: bytes
    stderr: bytes
    seconds: float
    failure: str | None = None
    detail: str = ""

    def same_result(self, other: "Observation") -> bool:
        return (self.failure is None and other.failure is None and
                (self.returncode, self.stdout, self.stderr) ==
                (other.returncode, other.stdout, other.stderr))


def _kill_tree(process: subprocess.Popen) -> None:
    if os.name == "posix":
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    else:
        # Best effort on Windows; a child that deliberately escapes the tree is
        # outside this runner's scope. This is execution control, not a sandbox.
        try:
            subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           timeout=2, shell=False)
        except (OSError, subprocess.TimeoutExpired):
            pass
    if process.poll() is None:
        try:
            process.kill()
        except ProcessLookupError:
            pass


def observe(argv: list[str], cwd: Path, stdin: bytes = b"", *, timeout: float = 10,
            output_limit: int = 8 * 1024 * 1024, env: dict | None = None) -> Observation:
    if timeout <= 0 or output_limit <= 0:
        raise ValueError("Timeout and output limit must be positive")
    started = time.perf_counter()
    if os.name == "nt" and Path(argv[0]).suffix.lower() in {".bat", ".cmd"}:
        return Observation(None, b"", b"", time.perf_counter() - started, "launch",
                           "Batch files require an explicitly selected command interpreter; use an executable or name the interpreter in argv")
    try:
        process = subprocess.Popen(argv, cwd=cwd, stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   env=env, shell=False, start_new_session=os.name == "posix")
    except OSError as error:
        return Observation(None, b"", b"", time.perf_counter() - started, "launch", str(error))
    lock = threading.Lock()
    output = {"stdout": bytearray(), "stderr": bytearray()}
    retained = 0
    failure = None

    def fail(kind):
        nonlocal failure
        with lock:
            first = failure is None
            if first:
                failure = kind
        if first:
            _kill_tree(process)

    def read(pipe, stream):
        nonlocal retained
        try:
            while chunk := os.read(pipe.fileno(), 65536):
                with lock:
                    remaining = max(0, output_limit - retained)
                    output[stream].extend(chunk[:remaining])
                    retained += min(len(chunk), remaining)
                if len(chunk) > remaining:
                    fail("output_limit")
                    break
        except OSError:
            fail("capture")
        finally:
            pipe.close()

    def write():
        try:
            process.stdin.write(stdin)
            process.stdin.flush()
        except (BrokenPipeError, OSError):
            pass
        finally:
            try:
                process.stdin.close()
            except OSError:
                pass

    readers = [threading.Thread(target=read, args=(process.stdout, "stdout"), daemon=True),
               threading.Thread(target=read, args=(process.stderr, "stderr"), daemon=True)]
    writer = threading.Thread(target=write, daemon=True)
    for thread in [*readers, writer]:
        thread.start()
    try:
        process.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        fail("timeout")
    deadline = started + timeout
    for thread in [*readers, writer]:
        thread.join(max(0, deadline - time.perf_counter()))
    if any(thread.is_alive() for thread in [*readers, writer]):
        fail("timeout")
    if failure:
        _kill_tree(process)
        for thread in [*readers, writer]:
            thread.join(1)
    try:
        process.wait(timeout=2)
    except subprocess.TimeoutExpired:
        fail("cleanup")
    with lock:
        return Observation(process.returncode, bytes(output["stdout"]), bytes(output["stderr"]),
                           time.perf_counter() - started, failure)
