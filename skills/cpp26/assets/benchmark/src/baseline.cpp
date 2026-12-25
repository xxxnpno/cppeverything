module cppe.workload;
import std;
import hotpath.total;

namespace workload {
// Preserve the pre-optimization implementation for a paired comparison.
auto bounds_total(std::span<const std::int64_t> values) -> result {
    std::int64_t sum{};
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    for (const auto value : values) {
        if ((value > 0 && sum > maximum - value) ||
            (value < 0 && sum < minimum - value)) {
            return std::unexpected(hotpath::total_error::overflow);
        }
        sum += value;
    }
    return sum;
}
}
