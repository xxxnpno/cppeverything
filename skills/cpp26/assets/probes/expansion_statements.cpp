import std;

auto main() -> int {
    static constexpr std::array values{1, 2, 3};
    auto total = 0;
    template for (constexpr auto value : values) { total += value; }
    if (total != 6) { return 1; }
}
