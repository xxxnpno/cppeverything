export module cppe.workload;
import std;
import hotpath.total;

// Adapt this module to the owning API. Keep both functions in separate implementation units.
export namespace workload {
using result = std::expected<std::int64_t, hotpath::total_error>;
struct sample {
    std::string id;
    std::size_t calls{};
    std::vector<std::int64_t> input;
    result expected;
};

[[nodiscard]] auto bounds_total(std::span<const std::int64_t> values) -> result;
inline constexpr auto baseline = &bounds_total;
inline constexpr auto candidate = &hotpath::checked_total;

[[nodiscard]] auto parse(std::string_view line) -> std::optional<sample> {
    std::istringstream stream{std::string{line}};
    sample test;
    std::size_t length{};
    std::string target;
    if (!(stream >> test.id >> test.calls >> length >> target) ||
        test.calls > 1'000'000 || length > 1'000'000) {
        return std::nullopt;
    }
    if (target == "overflow") {
        test.expected = std::unexpected(hotpath::total_error::overflow);
    } else {
        std::int64_t value{};
        const auto [end, error] = std::from_chars(target.data(), target.data() + target.size(), value);
        if (error != std::errc{} || end != target.data() + target.size()) { return std::nullopt; }
        test.expected = value;
    }
    test.input.resize(length);
    for (auto& value : test.input) {
        if (!(stream >> value)) { return std::nullopt; }
    }
    stream >> std::ws;
    if (!stream.eof()) { return std::nullopt; }
    return test;
}
}
