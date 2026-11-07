module cppe_ledger.abi_guard;
import std;

namespace cppe_ledger::abi {
auto translate_failure(std::function_ref<int()> operation) noexcept -> int {
    try { return operation(); }
    catch (const std::bad_alloc&) { return 8; }
    catch (...) { return 9; }
}
}
