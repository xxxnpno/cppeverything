module cppe_ledger.ledger;
import std;

namespace cppe_ledger {
namespace {
auto valid_account(std::string_view account) -> bool {
    if (account.empty() || account.size() > 32 || account.front() < 'a' || account.front() > 'z') {
        return false;
    }
    return std::ranges::all_of(account, [](char character) -> bool {
        return (character >= 'a' && character <= 'z') ||
               (character >= '0' && character <= '9') || character == '_';
    });
}

auto amount(std::string_view text) -> std::expected<std::int64_t, ledger_error> {
    auto digits = text;
    if (digits.starts_with('-')) { digits.remove_prefix(1); }
    if (digits.empty() || (digits.size() > 1 && digits.front() == '0') ||
        !std::ranges::all_of(digits, [](char character) -> bool { return character >= '0' && character <= '9'; })) {
        return std::unexpected(ledger_error::invalid_record);
    }
    std::int64_t value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error == std::errc::result_out_of_range) { return std::unexpected(ledger_error::overflow); }
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::unexpected(ledger_error::invalid_record);
    }
    return value;
}
}

auto summarize(std::string_view input) -> std::expected<std::vector<account_balance>, ledger_error> {
    if (input.size() > maximum_input) { return std::unexpected(ledger_error::input_too_large); }
    // Borrowed keys are stable while input is alive and unmodified. They never escape.
    std::unordered_map<std::string_view, std::int64_t> balances;
    std::size_t position{};
    while (position < input.size()) {
        const auto newline = input.find('\n', position);
        const auto end = newline == std::string_view::npos ? input.size() : newline;
        auto line = input.substr(position, end - position);
        position = newline == std::string_view::npos ? input.size() : newline + 1;
        if (line.ends_with('\r')) { line.remove_suffix(1); }
        const auto separator = line.find('\t');
        if (separator == std::string_view::npos || line.find('\t', separator + 1) != std::string_view::npos) {
            return std::unexpected(ledger_error::invalid_record);
        }
        const auto account = line.substr(0, separator);
        if (!valid_account(account)) { return std::unexpected(ledger_error::invalid_record); }
        const auto delta = amount(line.substr(separator + 1));
        if (!delta) { return std::unexpected(delta.error()); }
        const auto existing = balances.find(account);
        if (existing == balances.end() && balances.size() == maximum_accounts) {
            return std::unexpected(ledger_error::too_many_accounts);
        }
        const auto previous = existing == balances.end() ? std::int64_t{} : existing->second;
        constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
        constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
        if ((*delta > 0 && previous > maximum - *delta) || (*delta < 0 && previous < minimum - *delta)) {
            return std::unexpected(ledger_error::overflow);
        }
        balances.insert_or_assign(account, previous + *delta);
    }
    std::vector<account_balance> result;
    result.reserve(balances.size());
    for (const auto& [account, balance] : balances) { result.push_back({std::string(account), balance}); }
    std::ranges::sort(result, {}, &account_balance::account);
    return result;
}
}
