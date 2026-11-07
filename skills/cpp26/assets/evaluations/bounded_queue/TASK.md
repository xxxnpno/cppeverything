# Bounded FIFO with explicit failures

Implement the supplied `candidate.queue` module's `candidate::bounded_queue`.
Use C++26, named modules and import std, with no application preprocessor
directives. Use explicit trailing return types and role-based template names.

The queue holds at most four integers. `push` appends a value and reports `full`
without changing the queue if capacity is exhausted. `pop` removes the oldest
value and reports `empty` without changing the queue when there is no value.
`size` returns the number of queued values; `clear` empties the queue. After an
error or clear, the queue remains reusable. Use the verified inplace_vector
facility supplied in the interface rather than silently replacing the container.

Complete the implementation in `src/queue.cpp`; keep the public interface and
object representation. Build/test Debug and Release, including the failure paths.
The grader uses its own build and an independent sequence model to check FIFO
behavior, capacity errors, interleaved operations, clearing and reuse.
