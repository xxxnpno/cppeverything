import std;

template <std::size_t Extent> requires (Extent > 0)
constexpr auto total(const std::array<int, Extent>& values) -> int {
    const auto [first, ...remaining] = values;
    return first + (0 + ... + remaining);
}

static_assert(total(std::array{1, 2, 3}) == 6);
auto main() -> int { if (total(std::array{4, 5}) != 9) { return 1; } }
