module candidate.total;
import std;

namespace candidate {
auto parse_number(std::string_view) -> std::expected<std::int64_t, total_error> {
    return std::unexpected(total_error::invalid_number);
}

auto checked_total(std::span<const std::int64_t>) -> std::expected<std::int64_t, total_error> {
    return std::unexpected(total_error::overflow);
}
}
