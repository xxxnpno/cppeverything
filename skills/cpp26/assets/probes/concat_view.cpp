import std;

auto main() -> int {
    const std::array first{1, 2};
    const std::array second{3, 4};
    auto total = 0;
    for (const auto value : std::views::concat(first, second)) { total += value; }
    if (total != 10) { return 1; }
}
