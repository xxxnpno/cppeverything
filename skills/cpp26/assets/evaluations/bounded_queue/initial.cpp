module candidate.queue;
import std;

namespace candidate {
auto bounded_queue::push(int) -> std::expected<void, queue_error> {
    return std::unexpected(queue_error::full);
}
auto bounded_queue::pop() -> std::expected<int, queue_error> {
    return std::unexpected(queue_error::empty);
}
auto bounded_queue::size() const noexcept -> std::size_t { return 0; }
auto bounded_queue::clear() noexcept -> void {}
}
