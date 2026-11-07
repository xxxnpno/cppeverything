import std;

// Borrow arguments for this call; return an owned copy of the first value.
template <typename... ValueTypes>
    requires (sizeof...(ValueTypes) > 0 && std::copy_constructible<ValueTypes...[0]>)
constexpr auto first_value(const ValueTypes&... values) -> ValueTypes...[0] {
    return values...[0];
}
static_assert(first_value(42, 1.0) == 42);
auto main() -> int { return first_value(0, 1); }
