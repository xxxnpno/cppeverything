module cppe_demo.total;
import std;

namespace cppe_demo {
auto parse_number(std::string_view text) -> std::expected<std::int64_t, total_error> {
    if (text.empty()) {
        return std::unexpected(total_error::invalid_number);
    }
    std::int64_t value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error == std::errc::result_out_of_range) {
        return std::unexpected(total_error::overflow);
    }
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::unexpected(total_error::invalid_number);
    }
    return value;
}

auto checked_total(std::span<const std::int64_t> values) -> std::expected<std::int64_t, total_error> {
    std::int64_t result{};
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    for (const auto value : values) {
        // Test before adding: signed overflow would already be undefined behavior.
        if ((value > 0 && result > maximum - value) ||
            (value < 0 && result < minimum - value)) {
            return std::unexpected(total_error::overflow);
        }
        result += value;
    }
    return result;
}
}
