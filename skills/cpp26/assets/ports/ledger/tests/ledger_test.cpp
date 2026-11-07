import std;
import cppe_ledger.ledger;

auto main() -> int {
    using cppe_ledger::summarize;
    using enum cppe_ledger::ledger_error;
    const auto empty = summarize("");
    if (!empty || !empty->empty()) { return 1; }
    const auto ordered = summarize("z\t5\r\na\t-2\nz\t-1");
    if (!ordered || ordered->size() != 2 || (*ordered)[0].account != "a" ||
        (*ordered)[0].balance != -2 || (*ordered)[1].account != "z" || (*ordered)[1].balance != 4) { return 2; }
    for (const auto input : {"a\t9223372036854775807\na\t1\na\t-1", "a\t-9223372036854775808\na\t-1"}) {
        const auto result = summarize(input);
        if (result || result.error() != overflow) { return 3; }
    }
    for (const auto input : {"\n", "a\t+1", "a\t01", "a\t-", "A\t1", "a\t1\t2", "a\t999999999999999999999x"}) {
        const auto result = summarize(input);
        if (result || result.error() != invalid_record) { return 4; }
    }
    // The returned account names must survive destruction of the input storage.
    auto owned = [] { return summarize(std::string("owned\t9")); }();
    if (!owned || owned->front().account != "owned" || owned->front().balance != 9) { return 5; }
    const auto oversized = summarize(std::string(cppe_ledger::maximum_input + 1, 'x'));
    if (oversized || oversized.error() != input_too_large) { return 6; }
    const auto extremes = summarize("a\t-9223372036854775808\na\t9223372036854775807");
    if (!extremes || extremes->front().balance != -1) { return 7; }
}
