export module cppe_ledger.abi_guard;
import std;

export namespace cppe_ledger::abi {
// Synchronous borrow: the operation is invoked before this function returns.
// Statuses 8/9 match the C ABI; the independent C-header test verifies this.
[[nodiscard]] auto translate_failure(std::function_ref<int()> operation) noexcept -> int;
}
