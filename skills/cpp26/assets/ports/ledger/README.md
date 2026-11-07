# Python-to-C++ ledger case study

Read [CONTRACT.md](CONTRACT.md) before changing semantics. The generated
`port.json` compares `reference.py` and the Release C++ executable.

Run these from the toolkit repository, replacing `<project>` with this directory:

```sh
python cppe.py verify <project>
python cppe.py verify <project> --build-type Release
python cppe.py port check <project>/port.json --output reports/ledger-check.json
python cppe.py port bench <project>/port.json --runs 11 --warmup 2 --output reports/ledger-benchmark.json
```

An installed skill has the same CLI at `<skill-directory>/scripts/cppe.py`.
On supported Linux GCC setups also run `verify <project> --sanitize`.
For differential checks of a Debug/sanitizer binary, use `port check --candidate`
to replace just the candidate executable in the manifest; retain its fixed args.
The benchmark includes process startup, input/output and capture overhead. It is
not a kernel benchmark. Raw samples and paired order are saved in JSON; inspect
dispersion and repeat outside shared CI before making a performance claim.
