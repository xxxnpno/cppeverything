#include "../include/cppe_ledger.h"
import std;
import cppe_ledger.platform;

namespace {
enum class input_error { io };
auto read_input() -> std::expected<std::string, input_error> {
    constexpr std::size_t limit = 1024 * 1024;
    std::string input;
    std::array<char, 4096> buffer{};
    // Keep one extra byte so the C API itself exercises the oversize error path.
    while (std::cin && input.size() <= limit) {
        const auto wanted = std::min(buffer.size(), limit + 1 - input.size());
        std::cin.read(buffer.data(), static_cast<std::streamsize>(wanted));
        input.append(buffer.data(), static_cast<std::size_t>(std::cin.gcount()));
    }
    if (std::cin.bad()) { return std::unexpected(input_error::io); }
    return input;
}

auto fail(int status) -> int {
    auto name = std::string_view{"native_failure"};
    switch (status) {
        case CPPE_LEDGER_INVALID_RECORD: name = "invalid_record"; break;
        case CPPE_LEDGER_OVERFLOW: name = "overflow"; break;
        case CPPE_LEDGER_INPUT_TOO_LARGE: name = "input_too_large"; break;
        case CPPE_LEDGER_TOO_MANY_ACCOUNTS: name = "too_many_accounts"; break;
        default: break;
    }
    std::cerr << "error=" << name << '\n';
    return status >= CPPE_LEDGER_INVALID_RECORD && status <= CPPE_LEDGER_TOO_MANY_ACCOUNTS ? 2 : 3;
}
}

auto main() -> int {
    if (!configure_binary_io()) { return 3; }
    std::ios::sync_with_stdio(false);
    if (cppe_ledger_abi_version() != 1) { std::cerr << "error=native_library\n"; return 3; }
    const auto input = read_input();
    if (!input) { std::cerr << "error=input_io\n"; return 3; }
    cppe_ledger_handle* raw{};
    const auto status = cppe_ledger_open(input->data(), input->size(), &raw);
    const std::unique_ptr<cppe_ledger_handle, decltype(&cppe_ledger_close)> owned{raw, cppe_ledger_close};
    if (status != CPPE_LEDGER_OK) { return fail(status); }
    std::size_t count{};
    if (const auto error = cppe_ledger_count(owned.get(), &count); error != CPPE_LEDGER_OK) { return fail(error); }
    if (count > 4096) { return 3; }
    std::string output;
    for (std::size_t index{}; index < count; ++index) {
        std::array<char, 33> account{};
        std::size_t required{};
        std::int64_t balance{};
        const auto error = cppe_ledger_read(owned.get(), index, account.data(), account.size(), &required, &balance);
        if (error != CPPE_LEDGER_OK) { return fail(error); }
        if (required == 0 || required > account.size()) { return 3; }
        output += std::format("{}\t{}\n", account.data(), balance);
    }
    std::cout << output;
    if (!std::cout) { return 3; }
}
