module cppe_demo.total;
import std;
import std.compat;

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
    for (const auto value : values) {
        // Check each prefix. A later cancellation must never hide an overflow.
        if (::ckd_add(&result, result, value)) {
            return std::unexpected(total_error::overflow);
        }
    }
    return result;
}
}
