# Concurrency: preserve lifecycle and happens-before

Use this for a threaded port, asynchronous API, callback registry, queue, worker
pool or cancellation change. A sequential algorithm converted to several threads
changes ownership and failure behavior even if every function still compiles.

## State the lifecycle

Identify each shared object, its owner, who may mutate it and the synchronization
that orders those accesses. Give workers a bounded/explicit work queue, a
backpressure policy and a shutdown path. Decide whether shutdown drains accepted
work, cancels pending work, or returns it to callers. Define which errors survive
shutdown and who observes them.

Test construction failure after some workers start, empty work, full capacity,
repeated shutdown, cancellation during work and caller destruction with tasks
in flight. Boundedness includes both queued work and retained results/captures;
an unbounded result map can defeat a bounded input queue.

## RAII joins still need a liveness argument

Prefer scoped ownership such as `std::jthread` when it fits. Its destructor
requests stop and joins a joinable thread. A stop request is cooperative: a
callback or blocking operation needs a way to observe it and make progress.
Destroying a thread while holding a mutex its worker needs can deadlock.
Cancel or unblock owned I/O/waits before joining according to the API contract.
Do not detach a worker that borrows stack objects merely to avoid waiting.

Condition-variable waits use a predicate protected by the appropriate mutex;
account for spurious wakeups and shutdown in that predicate. Notify relevant
waiters after state transitions. Avoid executing arbitrary caller callbacks
while holding an internal lock unless reentrancy/lock-order behavior is designed
and documented. A callback may throw, block or call back into the component.

## Atomics need a protocol

Use ordinary synchronized ownership when it is sufficient. For an atomic
protocol, identify the publication/observation relationship and required memory
ordering. A relaxed counter does not publish other non-atomic state. An atomic
pointer alone does not solve lifetime/reclamation. Avoid changing mutex code
to lock-free structures without an actual bottleneck and a verified algorithm.

Define task-exception handling. An exception escaping a thread's initial function
terminates the process. Transport failures through owned result channels and
ensure the consumer still drains/cleans up after an error. Preserve cancellation
as a distinct outcome if callers depend on it.

## Validate the chosen runtime

The feature catalog's execution probe establishes only its exact sample.
Choosing senders/coroutines still requires an available scheduler, ownership and
cancellation design. A coroutine frame can retain references after the initiating
scope ends. Audit captures and suspension points; syntax does not create lifetime.

The `inplace_stop` catalog recipe checks C++26 locally owned stop state, normal
callback invocation and late registration after stop. The immovable source must
outlive its tokens/callbacks. It is not a universal replacement for the
`std::stop_token` passed by jthread, and its probe does not establish scheduler
availability. Consult [in-place stop sources](https://eel.is/c++draft/stopsource.inplace)
and probe the actual integration before selecting it.

Exercise concurrency through invariants and repeated schedules without relying
on arbitrary sleeps as proof of ordering. Run a separate TSan build where the
target/toolchain supports it; ASan/UBSan do not establish race freedom. Test the
actual shutdown paths and production resource limits as well. This toolkit's
current `--sanitize` runs ASan/UBSan and does not claim to run TSan.

Sources: [data races](https://eel.is/c++draft/intro.races),
[jthread lifecycle](https://eel.is/c++draft/thread.jthread.cons),
[condition variables](https://eel.is/c++draft/thread.condition.condvar),
[atomic ordering](https://eel.is/c++draft/atomics.order),
[thread entry exceptions](https://eel.is/c++draft/thread.thread.constr).
