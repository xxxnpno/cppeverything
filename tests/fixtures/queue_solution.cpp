module candidate.queue;
import std;

namespace candidate {
auto bounded_queue::push(int value) -> std::expected<void, queue_error> {
    if (!values_.try_push_back(value)) { return std::unexpected(queue_error::full); }
    return {};
}

auto bounded_queue::pop() -> std::expected<int, queue_error> {
    if (values_.empty()) { return std::unexpected(queue_error::empty); }
    const auto value = values_.front();
    values_.erase(values_.begin());
    return value;
}

auto bounded_queue::size() const noexcept -> std::size_t { return values_.size(); }
auto bounded_queue::clear() noexcept -> void { values_.clear(); }
}
