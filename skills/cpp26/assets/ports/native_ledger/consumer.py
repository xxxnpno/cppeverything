"""CLI adapter that exercises the C++ library through the Python binding."""
import sys
from binding import LedgerError, NativeLibrary


def main():
    if len(sys.argv) != 2:
        print("usage: consumer.py <native-library>", file=sys.stderr)
        return 3
    try:
        library = NativeLibrary(sys.argv[1])
        data = sys.stdin.buffer.read(1024 * 1024 + 1)
        with library.open(data) as ledger:
            output = "".join(f"{account}\t{balance}\n" for account, balance in ledger.items()).encode("ascii")
        sys.stdout.buffer.write(output)
    except LedgerError as error:
        names = {2: "invalid_record", 3: "overflow", 4: "input_too_large", 5: "too_many_accounts"}
        name = names.get(error.status, "native_failure")
        sys.stderr.buffer.write(f"error={name}\n".encode("ascii"))
        return 2 if error.status in names else 3
    except (OSError, ValueError, RuntimeError, AttributeError):
        sys.stderr.buffer.write(b"error=native_library\n")
        return 3
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
