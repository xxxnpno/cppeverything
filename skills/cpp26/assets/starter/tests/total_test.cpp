import std;
import cppe_demo.total;

// Deliberate return-code assertions: checks remain active with NDEBUG in Release.
auto main() -> int {
    using cppe_demo::parse_number;
    using cppe_demo::checked_total;
    using cppe_demo::total_error;
    if (checked_total({}).value_or(1) != 0) { return 1; }
    const std::array<std::int64_t, 3> values{10, 20, -5};
    if (checked_total(values).value_or(0) != 25) { return 2; }
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    const std::array<std::int64_t, 2> positive_overflow{maximum, 1};
    const std::array<std::int64_t, 2> negative_overflow{minimum, -1};
    for (const auto& input : {positive_overflow, negative_overflow}) {
        const auto result = checked_total(input);
        if (result || result.error() != total_error::overflow) { return 3; }
    }
    const std::array<std::int64_t, 2> extremes{minimum, maximum};
    if (checked_total(extremes).value_or(0) != -1) { return 4; }
    // Both mathematical totals fit. An intermediate prefix does not.
    const std::array<std::int64_t, 3> positive_cancel{maximum, 1, -1};
    const std::array<std::int64_t, 3> negative_cancel{minimum, -1, 1};
    for (const auto& input : {positive_cancel, negative_cancel}) {
        const auto result = checked_total(input);
        if (result || result.error() != total_error::overflow) { return 9; }
    }
    const std::array<std::int64_t, 4> endpoints{maximum, 0, minimum, 1};
    if (checked_total(endpoints).value_or(1) != 0) { return 10; }
    // Cover every position in a group and the scalar tail of a longer array.
    for (std::size_t offset = 1; offset <= 17; ++offset) {
        for (const auto limit : {minimum, maximum}) {
            std::array<std::int64_t, 19> input{};
            input[0] = limit;
            input[offset] = limit == maximum ? 1 : -1;
            input[offset + 1] = -input[offset];
            const auto result = checked_total(input);
            if (result || result.error() != total_error::overflow) { return 11; }
        }
    }
    for (const auto text : {"", "1x", " 1", "+1", "--1"}) {
        const auto result = parse_number(text);
        if (result || result.error() != total_error::invalid_number) { return 5; }
    }
    if (parse_number("9223372036854775807").value_or(0) != maximum) { return 6; }
    if (parse_number("-9223372036854775808").value_or(0) != minimum) { return 7; }
    for (const auto text : {"9223372036854775808", "-9223372036854775809"}) {
        const auto result = parse_number(text);
        if (result || result.error() != total_error::overflow) { return 8; }
    }
}
