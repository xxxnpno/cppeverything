# Choose modern features for a reason

## Functions, main and integer types

Use explicit trailing return types for named functions, including the entry point:

```cpp
import std;

auto main() -> int {
    std::println("Hello, modules");
}
```

Use `auto main(int argc, char* argv[]) -> int` when arguments are needed. The
`auto` here introduces an explicit trailing return type; bare `auto main()` with
a deduced result is not valid. The required result type of `main` is `int`.
`std::int32_t` is an optional exact-width alias and is not required to name `int`.
It can be used for main only when it is actually the same type as `int`, which
provides no extra guarantee for the exit-status contract.

Reaching the end of `main` has the effect of returning zero, so omit a redundant
final `return 0;`. Keep meaningful early error returns and computed test-result
returns. Ordinary non-void value-returning functions still need to return their
value on every normal path. Do not remove their returns by analogy with `main`.

Use fixed-width types for binary formats, protocols and numeric range contracts.
Use `std::size_t` for sizes/indexes where appropriate and `int` where an API, such
as main's argument count, requires it. Trailing return syntax is a style choice
available since C++11; it does not by itself indicate C++26 support or faster code.

Sources: [main](https://eel.is/c++draft/basic.start.main),
[exact-width integers](https://eel.is/c++draft/cstdint.syn).

## Choose the facility

| Need | Preferred direction | Check before committing |
| --- | --- | --- |
| Ownership | Values and containers; unique_ptr for dynamic single ownership | Who owns and destroys the object? |
| Borrowed sequence/text | span / string_view | Can the owner die or reallocate before the view is used? |
| Recoverable failure | expected with a meaningful error type | Are parse errors and range errors distinguishable? |
| Bounded storage | C++26 inplace_vector when verified | Is capacity sufficient? What happens when it is exceeded? |
| Compile-time constraint | Concepts / requires | Does the constraint express the API contract clearly? |
| Compile-time computation | constexpr / consteval / if constexpr | Is compile time or binary size becoming excessive? |
| Enum/schema introspection | C++26 reflection when verified | Does the exact library query and module use compile? |
| Internal precondition | Verified contracts | Does external input still get unconditional validation? |
| Parameter pack selection | C++26 pack indexing | Is the index valid and nonempty pack enforced? |
| Async composition | Verified senders/receivers facilities | Is the library implemented? Are cancellation/lifetimes tested? |

No application macros are needed for constants, generic code or configuration
selection: prefer typed constants, concepts, overloads and build-selected units.
Feature availability is a build/toolchain decision rather than an `#ifdef` tree
scattered throughout the domain code. `#embed` is a preprocessing directive even
though it is a C++26 feature; it conflicts with this profile. Use generated typed
asset modules when needed.

For `inplace_vector`, current `try_push_back` returns an optional reference, not
a nullable pointer. Test it as a boolean and dereference only on success, as in
`assets/probes/inplace_vector.cpp`. See the
[current modifier specification](https://eel.is/c++draft/inplace.vector.modifiers).

Do not disable exceptions, RTTI or bounds checks merely to look fast. Choose these
policies from the product's requirements and measurements. `shared_ptr` is useful
when ownership really is shared; do not use it to avoid deciding lifetimes.
`std::move` is a cast, not an ownership system. Avoid moving return locals when
copy elision should apply.

The starter combines full-consumption `from_chars`, checked addition,
expected errors and borrowed input. In C++26, `import std.compat;` makes
the global `::ckd_add(&sum, sum, value)` available. A true return means the
result did not fit the destination. Discard that output or use a temporary
if the old value must survive. Checking each prefix preserves the failure
even when the final mathematical sum would fit. A reordered reduction can
change that behavior. Try `features checked_add --source` and
`doctor --require checked_add --required-only` on the selected compiler.
See [library modules](https://eel.is/c++draft/std.modules) and the
[checked arithmetic declarations](https://eel.is/c++draft/stdckdint.h.syn).
