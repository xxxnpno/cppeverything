"""Reproduce the native grader's portable fixtures using independent Python arithmetic."""
import json
from pathlib import Path
import random
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "skills/cpp26/assets"
sys.path.insert(0, str(ROOT / "tests/oracle"))
from cppe_core.evaluation import _selection_cases


def integer_cases():
    low, high = -(2**63), 2**63 - 1
    inputs = [[], [high], [low], [high, 1], [low, -1], [high, 1, -1], [low, high],
              [0, -1, 1], [""], [" 1"], ["+1"], ["1x"], [str(high + 1)]]
    rng = random.Random(261107)
    inputs.extend([rng.randint(-100000, 100000) for _ in range(rng.randrange(12))] for _ in range(32))
    for values in inputs:
        total = 0
        for value in values:
            if not isinstance(value, int) or not low <= total + value <= high:
                total = None
                break
            total += value
        yield {"input": values, "expected_total": total}


def ledger_cases():
    rng = random.Random(261107)
    for index in range(40):
        balances = {}
        records = []
        for _ in range(rng.randint(1, 150)):
            account = f"account_{rng.randrange(12)}"
            delta = rng.randint(-100000, 100000)
            balances[account] = balances.get(account, 0) + delta
            records.append(f"{account}\t{delta}")
        data = "\n".join(records) + ("\n" if index % 2 else "")
        output = "".join(f"{account}\t{balance}\n" for account, balance in sorted(balances.items()))
        yield {"id": f"seeded-valid-{index}", "input": data, "output": output}


def fixtures():
    for path, cases in (("evaluations/checked_total/oracle.json", integer_cases()),
                        ("evaluations/ranked_selection/oracle.json", _selection_cases()),
                        ("ports/seeded-ledger.json", ledger_cases())):
        records = (json.dumps(case, separators=(",", ":")) for case in cases)
        yield ASSETS / path, "[\n" + ",\n".join(records) + "\n]\n"


class GoldenCases(unittest.TestCase):
    def test_exact_independent_fixtures(self):
        for path, text in fixtures():
            with self.subTest(path=path):
                self.assertEqual(path.read_text(encoding="utf-8"), text)


if __name__ == "__main__":
    if sys.argv[1:] == ["--regenerate"]:
        for target, content in fixtures():
            target.write_text(content, encoding="utf-8", newline="\n")
    else:
        unittest.main()
