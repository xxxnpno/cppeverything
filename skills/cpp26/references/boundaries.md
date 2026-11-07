# Native boundaries and deployment

Use this when a C++ component interacts with C, Python/Rust/managed runtimes,
plugins, shared libraries or platform APIs. The public contract includes memory,
errors and lifecycle as well as function signatures.

For an executable example, run `scripts/cppe.py port example <empty-directory>
--library` from this skill's actual location. It supplies a C++26 library with
five C entry points, a C11 consumer, a typed Python binding and the same 76-case
ledger contract. `function_ref` is used synchronously inside the exception
adapter. Read the generated `NATIVE_CONTRACT.md` before changing its API.

## Own the boundary

Define which component allocates, releases and may retain every object/buffer.
Use opaque handles where consumers must not depend on a C++ object layout.
Provide a matching release operation from the allocating component; crossing
CRT/allocator boundaries with an unrelated free/delete can violate ownership.
Document nullability, buffer length units, alignment and validity periods.

A returned view into temporary storage is a bug even when its span/string_view
type looks modern. A pointer into a growable container can be invalidated by a
subsequent call. If the consumer needs persistence, transfer owned storage or
define an explicit retained handle. Read [generic code](generic-code.md) for
borrowing/invalidation review.

## C ABI and C++ modules solve different problems

Named modules control source-level interfaces and build dependencies. They do
not make C++ standard-library layouts or exception machinery a stable foreign
ABI. For a C ABI use `extern "C"`, documented scalar/buffer/handle representations
and explicit status values; document compiler/platform calling conventions when
they matter. Keep `std::string`, `std::expected`, templates and C++ exceptions on
the C++ side of a C-only contract. Wrap a C dependency behind a named module so
domain code imports an owned interface.

Use the normal C++ interface inside a coherently built C++ product. Introduce
an ABI layer when consumers need it; exposing a C ABI everywhere adds work.
For shared C++ libraries, record the compiler/library/ABI configuration and
rebuild consumers when that contract changes. Ship source/build instructions
rather than compiler-specific BMIs as portable assets.

## Translate failures at a defined point

Specify how expected domain errors, allocation failure, cancellation and unknown
exceptions cross the boundary. A function declared `noexcept` still needs to
contain exceptions if its operations can throw; escaping one terminates the
process. Catch/translate at the API boundary when the contract requires status
returns. Avoid promising recovery the implementation cannot provide.

Preserve atomic output rules: validate first or stage state before committing.
Returning an error after partially mutating caller storage is a behavior change
unless the interface permits it. Account for failure while constructing the
error result itself. Tests should exercise ownership and error paths through the
real consumer, not only the internal implementation.

## Callbacks and asynchronous retention

Specify whether a callback runs during the call, is stored, or may run on another
thread. A non-owning callable wrapper, reference capture or raw borrowed context
does not extend its lifetime. For retained callbacks choose an owning callable
and a lifetime protocol; for shared state also define synchronization.
Unregistering a callback must define what happens to in-flight invocations.

Use the catalog's C++26 `function_ref` recipe for a synchronous borrowed callback.
Its successful probe does not make storing that reference safe. The actual
callable/context must remain alive through every invocation. A templated callable
parameter may also fit an inline API; choose an owning representation when the
callback is retained. See [function_ref](https://eel.is/c++draft/func.wrap.ref).

Runtime locks, interpreter shutdown and thread attachment are runtime-specific.
Read the owning runtime/FFI documentation and test the actual binding. Batch
small operations where call/serialization overhead dominates the useful work.

For ctypes, declare every `argtypes`/`restype`, select the correct calling
convention and represent pointer-width handles, size_t and int64 accurately.
CDLL foreign calls release the GIL: Python reference ownership alone does not
serialize a native read against close. The example retains the DLL, creates its
Python owner before native allocation, locks handle operations and returns owned
Python rows. Context management releases the native handle exactly once.

Source: [Python ctypes](https://docs.python.org/3/library/ctypes.html).

## Platform wrappers and packaging

Select operating-system implementation files in the build. A narrow C/CRT
wrapper can use required platform headers and macros under an explicit
`policy.allow_preprocessor` path; application modules remain free of directives.
The ledger port demonstrates a real case: Windows CRT text mode otherwise
changes byte-oriented stdio semantics. This exception belongs in the wrapper.

Test the final deployed artifact with its actual library search paths, runtime
dependencies, CPU baseline and architecture. Compiler flags, standard-library
selection and LTO can affect interoperability. A development-machine build is
insufficient evidence that a plugin/extension loads on a user's installation.
For CPU-specific optimizations provide an explicit target requirement or a
tested dispatch/fallback strategy; avoid silently raising the binary's baseline.

Sources: [C++ language linkage](https://eel.is/c++draft/dcl.link),
[exception specifications](https://eel.is/c++draft/except.spec),
[object lifetime](https://eel.is/c++draft/basic.life),
[GCC ABI policy](https://gcc.gnu.org/onlinedocs/libstdc++/manual/abi.html),
[Microsoft CRT stream translation](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/setmode).
