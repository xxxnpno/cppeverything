# Choose modern features for a reason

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

The starter illustrates full-consumption `from_chars`, overflow checking before
signed addition, expected errors, borrowed input and module separation. It is a
small base, not a requirement to force every product into the same architecture.
