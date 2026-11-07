# Ledger port contract

This example ports a byte-oriented Python CLI to C++26 named modules. Both
implementations are supplied and inspectable. This is a bounded aggregation
workload, not evidence that one language is universally faster.

## Input and output

- Read standard input as bytes, up to 1,048,576 bytes. Empty input succeeds.
- Each LF-delimited record is `account<TAB>amount`. One terminal CR is allowed on
  a record, including the final record without LF. The final LF is optional.
  A blank record is invalid; one final LF does not create another record.
- Account names match ASCII `[a-z][a-z0-9_]{0,31}` exactly. Unicode digits,
  uppercase names, NUL, control-Z, spaces and extra tabs are rejected.
- Amounts match ASCII `-?(0|[1-9][0-9]*)` and fit signed 64-bit integers.
  `-0` is valid. Leading zeros, `+`, whitespace and partial parses are invalid.
- Add each amount in input order to that account's balance. Reject the first
  overflowing prefix, even if a later record would cancel it. There may be at
  most 4096 distinct accounts. Existing accounts can still receive updates.
- On success, write each account and decimal balance separated by a tab and
  followed by LF, ordered lexicographically by account bytes. Write no stderr.
- On invalid input, write no stdout, one error line to stderr and exit 2.
  Parsing/aggregation completes before any success output is emitted.

## Error precedence

Input size is checked first. Within input size, process records in order.
For each record check field count/account syntax, amount syntax, amount range,
new-account capacity, then balance overflow. Errors are respectively:
`error=input_too_large`, `error=invalid_record`, `error=overflow`,
`error=too_many_accounts`, `error=overflow`; every line ends in LF.
Physical stream/configuration failures are outside the fixture contract and use
exit 3 in the C++ CLI. Neither program promises recovery from memory exhaustion.

## Architecture and tests

The C++ module borrows input views only while summarizing, then returns owned
account names. Tests destroy input storage before inspecting the result.
The Windows-only CRT wrapper sets binary stream modes; it is the sole explicit
preprocessor exception. CMake selects this implementation rather than putting
platform conditionals into domain modules. Unix uses a separate implementation.

The generated manifest contains hand-written edge cases, independently calculated
seeded valid cases and three sized workloads. The runner checks both programs
against declared results and compares stdout/stderr bytes and exit status exactly.
These tests are finite samples. They do not establish full program equivalence.
