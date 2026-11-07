export module cppe_ledger.ledger;
import std;

export namespace cppe_ledger {
inline constexpr std::size_t maximum_input = 1024 * 1024;
inline constexpr std::size_t maximum_accounts = 4096;
enum class ledger_error { invalid_record, overflow, input_too_large, too_many_accounts };
struct account_balance {
    std::string account;
    std::int64_t balance;
};

// The result owns its account names; no view into input escapes this function.
[[nodiscard]] auto summarize(std::string_view input)
    -> std::expected<std::vector<account_balance>, ledger_error>;
}
