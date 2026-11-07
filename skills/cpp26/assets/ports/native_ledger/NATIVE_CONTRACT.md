# Ledger C ABI, version 1

This extends the generated `CONTRACT.md` with an in-process native boundary.
The domain implementation is unchanged. C++26 `function_ref` is required for
the synchronous exception adapter; it never retains the borrowed operation.
The C header and C++ wrapper are explicit interoperability boundaries.

## Ownership and valid calls

`cppe_ledger_open` copies the parsed account names/balances into an owned handle.
The caller may destroy/modify input bytes as soon as it returns. Release a
successful handle through this library's `cppe_ledger_close`, exactly once.
`close(NULL)` is allowed. A closed/forged/non-library handle is invalid.
The handle is immutable: concurrent reads are allowed, but destruction must be
synchronized with every use. The Python binding retains the library and protects
read/close sequences with a lock; ctypes releasing the GIL is accounted for.

Pointers must designate live, correctly aligned storage of the stated size.
Output storage must not overlap another output or library-owned storage.
The ABI checks permitted null values and sizes; it cannot validate arbitrary
addresses or make a stale C pointer safe. Sizes use platform `size_t`; balances
use signed `int64_t`; statuses use `int`. Calling convention is C/cdecl.
Standard-library objects and exceptions stay inside C++.

## Operations

| Operation | Contract |
| --- | --- |
| `abi_version()` | Returns uint32 value 1. Consumers reject other versions before using handles. |
| `open(data,length,output)` | `output` points to an initialized null handle. Null data is allowed only for zero length. Invalid arguments return 1 before domain parsing; errors leave the output null. Success transfers one handle to the caller. |
| `close(handle)` | Releases through the originating allocator/library. Null is a no-op; repeated release of a non-null C handle is invalid. Python close is idempotent and calls C once. |
| `count(handle,count)` | Requires a valid handle and output pointer. Writes its account count on success. |
| `read(handle,index,account,capacity,required,balance)` | Requires a valid handle and both scalar outputs. Null account is allowed only with capacity zero. Invalid arguments precede index validation. Out-of-range leaves outputs unchanged. |

For a valid index, `read` needs account length plus one byte for NUL. If capacity
is insufficient it writes only the required size and returns 7; account bytes and
balance remain unchanged. A zero-capacity/null-buffer call is a size query.
On success it copies the complete ASCII account name, writes NUL, the required
size and full-width balance. No borrowed output pointer escapes.

Statuses: 0 success; 1 invalid argument; 2 invalid record; 3 overflow; 4 input too
large; 5 too many accounts; 6 index out of range; 7 buffer too small; 8 allocation
failure; 9 other C++ exception/internal failure. Domain error precedence remains
the ledger contract's. Allocating work runs inside a noexcept exception barrier.
Tests throw bad_alloc, a standard exception and a non-standard exception through
that adapter. They do not exhaust the operating system's memory.

## Binding and deployment

The binding sets every ctypes argument/result type, including pointer-width
handles/size_t and signed int64. It constructs the Python owner before asking C++
to allocate, so status-handling exceptions still have an owner to clean up.
Use `with library.open(data)` for deterministic cleanup. A finalizer is fallback
cleanup. Returned Python rows own their strings/integers and survive handle close.

The example verifies Linux GCC and Windows MinGW. GNU linker exports are
restricted to five C entry points using an ELF version script or Windows .def
file. The Windows build stages available compiler runtime DLLs alongside the
native DLL; the binding adds that directory through os.add_dll_directory rather
than changing global PATH. Check actual runtime dependencies when packaging a
product. The example is a build-tree consumer, not a universal binary wheel.

The Python CTest loads an ASan-instrumented Linux library with the selected GCC's
libasan preloaded. Leak checking is disabled for that host Python process to
exclude interpreter allocations. C and C++ tests keep normal sanitizer behavior.
All 76 golden cases also run in-process through the Python binding in each
verified profile; the saved native-binding.json lists every outcome.

The C++ C-ABI consumer wraps handles in unique_ptr with the library's close
function as deleter. Integration runs its complete corpus in an instrumented
native process with leak checking enabled, independently of the Python host.
A compiled no-release close mutation must be rejected with a LeakSanitizer
diagnostic. This tests the native leak-checking path rather than treating the
Python-host exclusion as coverage for native resource leaks.
