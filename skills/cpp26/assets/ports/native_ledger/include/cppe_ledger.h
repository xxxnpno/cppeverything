#ifndef CPPE_LEDGER_C_API_H
#define CPPE_LEDGER_C_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define CPPE_LEDGER_NOEXCEPT noexcept
extern "C" {
#else
#define CPPE_LEDGER_NOEXCEPT
#endif

typedef struct cppe_ledger_handle cppe_ledger_handle;
enum cppe_ledger_status {
    CPPE_LEDGER_OK = 0,
    CPPE_LEDGER_BAD_ARGUMENT = 1,
    CPPE_LEDGER_INVALID_RECORD = 2,
    CPPE_LEDGER_OVERFLOW = 3,
    CPPE_LEDGER_INPUT_TOO_LARGE = 4,
    CPPE_LEDGER_TOO_MANY_ACCOUNTS = 5,
    CPPE_LEDGER_OUT_OF_RANGE = 6,
    CPPE_LEDGER_BUFFER_TOO_SMALL = 7,
    CPPE_LEDGER_NO_MEMORY = 8,
    CPPE_LEDGER_INTERNAL_ERROR = 9
};

uint32_t cppe_ledger_abi_version(void) CPPE_LEDGER_NOEXCEPT;
int cppe_ledger_open(const char* data, size_t length, cppe_ledger_handle** output) CPPE_LEDGER_NOEXCEPT;
void cppe_ledger_close(cppe_ledger_handle* handle) CPPE_LEDGER_NOEXCEPT;
int cppe_ledger_count(const cppe_ledger_handle* handle, size_t* count) CPPE_LEDGER_NOEXCEPT;
int cppe_ledger_read(const cppe_ledger_handle* handle, size_t index, char* account, size_t capacity,
                     size_t* required, int64_t* balance) CPPE_LEDGER_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#undef CPPE_LEDGER_NOEXCEPT
#endif
