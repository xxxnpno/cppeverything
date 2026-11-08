# Readable generic code and review traps

## Names describe roles

For new cppeverything-style code, use UpperCamelCase template parameter names
that identify their purpose. Use snake_case for ordinary variables and functions.

| Role | Parameter names |
| --- | --- |
| Stored value / container element | `Value`, `Element` |
| Text element | `Character` |
| Input / output sequence | `InputRange`, `OutputRange` |
| Traversal boundary | `Iterator`, `Sentinel` |
| Function object | `Callable`, `Predicate`, `Projection` |
| Numeric / domain representation | `Representation`, `Quantity`, `Enum` |
| Distinct argument roles | `Source`, `Destination`, `Left`, `Right` |
| Variadic types | `ValueTypes`, `ArgumentTypes` |
| Constant template parameters | `Capacity`, `Extent`, `Index` |

Avoid `T`, `U`, `C`, `R`, `T1` and `T2` when they hide a useful role. Replacing
`T` with `Type` everywhere also hides the role. Match each repeated type name to
the same semantic role across declarations, constraints and definitions.

There is no universal C++26 naming standard. The Core Guidelines relate name
length to scope, and real modern libraries use both conventional short names
and role names. For example, mp-units uses `Rep`, `FromRep`, `ToRep`, `FromUnit`
and `ToUnit`, alongside short local parameters. This project's more descriptive
default is an explicit readability convention. Do not rename external APIs,
vendored code or mathematical notation mechanically to enforce it. Do not copy
reserved names such as `__value` or `_Type` from standard-library internals.

## State the actual requirements

Prefer an existing standard concept when it accurately describes the requirement:

```cpp
template <std::ranges::input_range Range>
auto count_elements(Range&& range) -> std::size_t {
    auto count = std::size_t{};
    for ([[maybe_unused]] auto&& element : range) {
        ++count;
    }
    return count;
}
```

The name `Range` identifies the role; `input_range` states the traversal contract.
Do not require `contiguous_range` or `sized_range` for an algorithm that only
needs input traversal. Do not reconstruct a standard concept with a long ad-hoc
requires-expression. Define a domain concept when it expresses a useful contract,
not just to decorate a template that has no meaningful requirement.

Use ordinary constrained overloads, `if constexpr`, folds and pack indexing when
they solve the problem clearly. Avoid defaulting to `enable_if`, recursive tuple
machinery or macro-based type dispatch. A template that accepts every type and
fails deep in its body has not documented its interface.

## Check semantics during modernization

- **Value categories:** choose whether an API borrows, copies or consumes. A
  forwarding reference is not automatically better. Use `std::forward<Argument>`
  only when preserving the caller's value category is intended; do not forward
  the same consuming argument more than once. Never add `std::move` to a returned
  local merely to look efficient; it can inhibit copy elision.
- **Borrowed results:** do not return views, iterators or references into local
  owners. A temporary may bind for one call without supporting a stored view.
  Check container invalidation and deferred callbacks as well as the return line.
  Use owned results when their lifetime must escape the source.
- **Numeric conversions:** remove unnecessary casts; justify necessary named casts
  with range/representation evidence. `static_cast` does not validate narrowing.
  Check signed/unsigned arithmetic before casting, and check overflow before
  performing the operation. Prefer parsers with explicit error reporting.
- **Mutability:** make locals and borrowed inputs const when their role permits
  it. Do not make move-source owners const and then expect a move from them.
- **Interfaces:** mark results `[[nodiscard]]` where ignoring them loses required
  error/resource information. Use explicit constructors for conversions that
  should not happen implicitly. Add `noexcept` only when the operations and
  error policy justify its termination behavior.
- **Ownership:** let resource-owning members supply destruction/copy/move behavior
  where possible. Avoid custom special members and shared ownership without a
  concrete need. A raw pointer can be a valid non-owning boundary; it is not
  automatically an owning allocation.
- **Clarity:** use names and types that carry intent. Avoid comments narrating
  obvious syntax, generic `Manager` wrappers, speculative abstraction layers and
  switching to a newer facility without a design benefit. Style does not prove
  correctness or performance.

These are review decisions, not properties proved by the lexical linter. Check
the owning code, compile actual instantiations and test the relevant behavior.

## Callback and projection semantics

Preserve observable call count/order when porting a callback-based API. A ranges
algorithm's projection is not a promise of one evaluation per element; inspect
its specified semantics. If a contract requires exactly one callback per record
in order, compute each rank once and preserve it for comparison. Compare signed
integer scores directly; subtraction can overflow. A returned optional reference
must alias live caller storage and does not extend its lifetime.

The public `ranked_selection` artifact task exercises these constraints with
function_ref, optional references, copy-deletion diagnostics and a Python oracle.
See [evaluation](evaluation.md). Source: [standard min/max algorithms](https://eel.is/c++draft/alg.min.max).

Sources inspected on 2026-11-07:
[Core Guidelines NL.7](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#nl7-make-the-length-of-a-name-roughly-proportional-to-the-length-of-its-scope),
[T.10/T.11](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#t10-specify-concepts-for-all-template-arguments),
[F.43/F.48](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#f43-never-directly-or-indirectly-return-a-pointer-or-a-reference-to-a-local-object),
[mp-units generic interfaces](https://github.com/mpusz/mp-units/blob/master/src/core/include/mp-units/framework/quantity.h).
