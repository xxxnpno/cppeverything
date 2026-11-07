"""Readable Python baseline for the ledger contract; uses binary standard streams."""
import re
import sys

MAX_INPUT = 1024 * 1024
MAX_ACCOUNTS = 4096
MINIMUM = -(2**63)
MAXIMUM = 2**63 - 1
ACCOUNT = re.compile(rb"[a-z][a-z0-9_]{0,31}\Z")
AMOUNT = re.compile(rb"-?(0|[1-9][0-9]*)\Z")


def summarize(data):
    if len(data) > MAX_INPUT:
        return None, "input_too_large"
    balances = {}
    lines = data.split(b"\n")
    if lines[-1] == b"":
        lines.pop()
    for line in lines:
        if line.endswith(b"\r"):
            line = line[:-1]
        fields = line.split(b"\t")
        if len(fields) != 2 or not ACCOUNT.fullmatch(fields[0]) or not AMOUNT.fullmatch(fields[1]):
            return None, "invalid_record"
        account, text = fields
        # Avoid Python's configurable decimal-digit limit on huge input numbers.
        if len(text.removeprefix(b"-")) > 19:
            return None, "overflow"
        delta = int(text)
        if not MINIMUM <= delta <= MAXIMUM:
            return None, "overflow"
        if account not in balances and len(balances) == MAX_ACCOUNTS:
            return None, "too_many_accounts"
        result = balances.get(account, 0) + delta
        if not MINIMUM <= result <= MAXIMUM:
            return None, "overflow"
        balances[account] = result
    output = b"".join(account + b"\t" + str(balance).encode("ascii") + b"\n"
                      for account, balance in sorted(balances.items()))
    return output, None


def main():
    data = sys.stdin.buffer.read(MAX_INPUT + 1)
    output, error = summarize(data)
    if error:
        sys.stderr.buffer.write(f"error={error}\n".encode("ascii"))
        return 2
    sys.stdout.buffer.write(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
