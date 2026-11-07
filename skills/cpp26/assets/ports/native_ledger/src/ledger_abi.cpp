// Explicit C interoperability boundary; the domain implementation uses modules.
#include "../include/cppe_ledger.h"
import std;
import cppe_ledger.ledger;
import cppe_ledger.abi_guard;

struct cppe_ledger_handle {
    std::vector<cppe_ledger::account_balance> balances;
};

namespace {
auto status(cppe_ledger::ledger_error error) noexcept -> int {
    using enum cppe_ledger::ledger_error;
    switch (error) {
        case invalid_record: return CPPE_LEDGER_INVALID_RECORD;
        case overflow: return CPPE_LEDGER_OVERFLOW;
        case input_too_large: return CPPE_LEDGER_INPUT_TOO_LARGE;
        case too_many_accounts: return CPPE_LEDGER_TOO_MANY_ACCOUNTS;
    }
    return CPPE_LEDGER_INTERNAL_ERROR;
}
}

extern "C" auto cppe_ledger_abi_version() noexcept -> std::uint32_t { return 1; }

extern "C" auto cppe_ledger_open(const char* data, std::size_t length, cppe_ledger_handle** output) noexcept -> int {
    if (!output || *output || (!data && length != 0)) { return CPPE_LEDGER_BAD_ARGUMENT; }
    return cppe_ledger::abi::translate_failure([&]() -> int {
        const auto input = length == 0 ? std::string_view{} : std::string_view{data, length};
        auto result = cppe_ledger::summarize(input);
        if (!result) { return status(result.error()); }
        auto owned = std::make_unique<cppe_ledger_handle>(std::move(*result));
        *output = owned.release();
        return CPPE_LEDGER_OK;
    });
}

extern "C" auto cppe_ledger_close(cppe_ledger_handle* handle) noexcept -> void {
    // Ownership returns to the allocator/library that created it; null is valid.
    const std::unique_ptr<cppe_ledger_handle> owned{handle};
}

extern "C" auto cppe_ledger_count(const cppe_ledger_handle* handle, std::size_t* count) noexcept -> int {
    if (!handle || !count) { return CPPE_LEDGER_BAD_ARGUMENT; }
    *count = handle->balances.size();
    return CPPE_LEDGER_OK;
}

extern "C" auto cppe_ledger_read(const cppe_ledger_handle* handle, std::size_t index, char* account,
                                std::size_t capacity, std::size_t* required, std::int64_t* balance) noexcept -> int {
    if (!handle || !required || !balance || (!account && capacity != 0)) { return CPPE_LEDGER_BAD_ARGUMENT; }
    if (index >= handle->balances.size()) { return CPPE_LEDGER_OUT_OF_RANGE; }
    const auto& row = handle->balances[index];
    const auto size = row.account.size() + 1;
    if (capacity < size) { *required = size; return CPPE_LEDGER_BUFFER_TOO_SMALL; }
    std::ranges::copy(row.account, account);
    account[row.account.size()] = '\0';
    *balance = row.balance;
    *required = size;
    return CPPE_LEDGER_OK;
}
