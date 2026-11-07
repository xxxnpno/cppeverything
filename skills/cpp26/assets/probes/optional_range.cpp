import std;

auto main() -> int {
    std::optional<int> present{42};
    std::optional<int> absent;
    auto total = 0;
    for (const auto value : present) { total += value; }
    for (const auto value : absent) { total += value; }
    if (total != 42 || std::ranges::distance(absent) != 0) { return 1; }
}
