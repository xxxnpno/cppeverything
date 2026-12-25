import std;
import std.compat;

auto main() -> int {
    using integer = std::int64_t;
    constexpr auto maximum = std::numeric_limits<integer>::max();
    constexpr auto minimum = std::numeric_limits<integer>::min();
    integer result = maximum;
    if (::ckd_add(&result, result, minimum) || result != -1) { return 1; }
    if (!::ckd_add(&result, maximum, 1)) { return 2; }
    if (!::ckd_add(&result, minimum, -1)) { return 3; }
    std::uint8_t narrow{};
    if (!::ckd_add(&narrow, 255, 1)) { return 4; }
}
