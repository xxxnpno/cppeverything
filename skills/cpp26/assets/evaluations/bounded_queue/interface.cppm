export module candidate.queue;
import std;

export namespace candidate {
enum class queue_error { full, empty };

class bounded_queue {
public:
    [[nodiscard]] auto push(int value) -> std::expected<void, queue_error>;
    [[nodiscard]] auto pop() -> std::expected<int, queue_error>;
    [[nodiscard]] auto size() const noexcept -> std::size_t;
    auto clear() noexcept -> void;
private:
    std::inplace_vector<int, 4> values_;
};
}
