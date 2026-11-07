import std;

constexpr auto maximum = std::numeric_limits<int>::max();
static_assert(std::saturating_add(maximum, 1) == maximum);
static_assert(std::saturating_sub(0u, 1u) == 0u);
auto main() -> int { if (std::saturating_add(20, 22) != 42) { return 1; } }
