"""Independent child processes for native-runner tests; never used by the CLI."""
import json
import os
import subprocess
import sys
import time

mode = sys.argv[1]
if mode == "args":
    sys.stdout.buffer.write(json.dumps(sys.argv[2:]).encode("utf-8"))
elif mode == "binary":
    sys.stdout.buffer.write(sys.stdin.buffer.read())
    sys.stderr.buffer.write(b"\0\xff\r\n")
    sys.exit(37)
elif mode == "env":
    sys.stdout.buffer.write(os.environ["CPPE_PROCESS_TEST"].encode("utf-8"))
elif mode == "sleep":
    time.sleep(30)
elif mode == "descendant":
    subprocess.Popen([sys.executable, __file__, "sleep"])
elif mode == "flood":
    while True:
        os.write(1, b"x" * 65536)
elif mode == "close":
    sys.stdin.close()
elif mode == "close-outputs":
    os.close(1)
    os.close(2)
    time.sleep(0.01)
    os._exit(23)
