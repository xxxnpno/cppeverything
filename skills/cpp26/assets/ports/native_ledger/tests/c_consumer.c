#include "../include/cppe_ledger.h"
#include <string.h>

int main(void) {
    cppe_ledger_handle* handle = 0;
    size_t count = 99;
    size_t required = 99;
    int64_t balance = 99;
    char account[33] = "unchanged";
    const char input[] = "z\t5\na\t-2\nz\t-1";
    if (cppe_ledger_abi_version() != 1) { return 1; }
    if (cppe_ledger_open(input, sizeof(input) - 1, &handle) != CPPE_LEDGER_OK || !handle) { return 2; }
    if (cppe_ledger_count(handle, &count) != CPPE_LEDGER_OK || count != 2) { return 3; }
    if (cppe_ledger_read(handle, 0, 0, 0, &required, &balance) != CPPE_LEDGER_BUFFER_TOO_SMALL ||
        required != 2 || balance != 99) { return 4; }
    if (cppe_ledger_read(handle, 0, account, sizeof(account), &required, &balance) != CPPE_LEDGER_OK ||
        strcmp(account, "a") != 0 || balance != -2 || required != 2) { return 5; }
    if (cppe_ledger_read(handle, count, account, sizeof(account), &required, &balance) != CPPE_LEDGER_OUT_OF_RANGE ||
        balance != -2 || strcmp(account, "a") != 0) { return 6; }
    if (cppe_ledger_open(input, sizeof(input) - 1, &handle) != CPPE_LEDGER_BAD_ARGUMENT) { return 7; }
    cppe_ledger_close(handle);
    handle = 0;
    cppe_ledger_close(0);
    if (cppe_ledger_open(0, 1, &handle) != CPPE_LEDGER_BAD_ARGUMENT || handle) { return 8; }
    if (cppe_ledger_open("a\tbad", 5, &handle) != CPPE_LEDGER_INVALID_RECORD || handle) { return 9; }
    if (cppe_ledger_open(0, 0, &handle) != CPPE_LEDGER_OK || !handle) { return 10; }
    if (cppe_ledger_count(handle, &count) != CPPE_LEDGER_OK || count != 0) { return 11; }
    cppe_ledger_close(handle);
}
