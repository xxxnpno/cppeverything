#include "../include/cppe_ledger.h"
import std;
import cppe_ledger.abi_guard;

auto main() -> int {
    using cppe_ledger::abi::translate_failure;
    int calls{};
    const auto success = [&]() -> int { ++calls; return CPPE_LEDGER_OK; };
    if (translate_failure(success) != CPPE_LEDGER_OK || calls != 1) { return 1; }
    if (translate_failure([]() -> int { throw std::bad_alloc{}; }) != CPPE_LEDGER_NO_MEMORY) { return 2; }
    if (translate_failure([]() -> int { throw std::runtime_error("failure"); }) != CPPE_LEDGER_INTERNAL_ERROR) { return 3; }
    if (translate_failure([]() -> int { throw 42; }) != CPPE_LEDGER_INTERNAL_ERROR) { return 4; }
}
