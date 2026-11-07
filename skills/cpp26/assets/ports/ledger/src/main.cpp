import std;
import cppe_ledger.ledger;
import cppe_ledger.platform;

namespace {
auto error_name(cppe_ledger::ledger_error error) -> std::string_view {
    using enum cppe_ledger::ledger_error;
    switch (error) {
        case invalid_record: return "invalid_record";
        case overflow: return "overflow";
        case input_too_large: return "input_too_large";
        case too_many_accounts: return "too_many_accounts";
    }
    std::unreachable();
}
}

auto main() -> int {
    if (!configure_binary_io()) { std::cerr << "error=input_io\n"; return 3; }
    std::ios::sync_with_stdio(false);
    std::string input;
    std::array<char, 4096> buffer{};
    while (std::cin) {
        std::cin.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(std::cin.gcount());
        if (count > cppe_ledger::maximum_input - input.size()) {
            std::cerr << "error=input_too_large\n";
            return 2;
        }
        input.append(buffer.data(), count);
    }
    if (std::cin.bad()) { std::cerr << "error=input_io\n"; return 3; }
    const auto result = cppe_ledger::summarize(input);
    if (!result) { std::cerr << "error=" << error_name(result.error()) << '\n'; return 2; }
    std::string output;
    for (const auto& [account, balance] : *result) { output += std::format("{}\t{}\n", account, balance); }
    std::cout << output;
    if (!std::cout) { return 3; }
}
