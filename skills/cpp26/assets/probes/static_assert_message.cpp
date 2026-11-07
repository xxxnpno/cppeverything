import std;

constexpr auto message = std::string_view{"value must be positive"};
static_assert(42 > 0, message);
auto main() -> int {}
