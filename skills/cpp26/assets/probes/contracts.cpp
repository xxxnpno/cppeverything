import std;

auto positive(int value) -> int pre(value > 0) post(result: result > 0) { return value; }

// A public boundary validates independently of the contract evaluation mode.
auto accept_amount(int input) -> std::expected<int, std::string_view> {
    if (input <= 0) { return std::unexpected("amount must be positive"); }
    return positive(input);
}

auto main() -> int {
    if (accept_amount(0) || accept_amount(-1)) { return 1; }
    if (accept_amount(42).value_or(0) != 42) { return 2; }
    contract_assert(positive(1) == 1);
}
