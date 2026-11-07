import std;
import candidate.queue;

auto main() -> int {
    candidate::bounded_queue queue;
    std::deque<int> model;
    const std::array edge_values{std::numeric_limits<int>::min(), -1, 0, std::numeric_limits<int>::max()};
    for (const auto value : edge_values) {
        if (!queue.push(value)) { return 7; }
    }
    const auto full = queue.push(42);
    if (full || full.error() != candidate::queue_error::full) { return 8; }
    for (const auto value : edge_values) {
        const auto result = queue.pop();
        if (!result || *result != value) { return 9; }
    }
    // Repeatable operation sequence: exercise mixed operations rather than only fill/drain.
    auto state = std::uint32_t{0x13579bdf};
    for (auto step = 0; step < 1000; ++step) {
        state = state * 1664525u + 1013904223u;
        const auto operation = (state >> 24) % 5u;
        if (operation < 3u) {
            const auto value = static_cast<int>(state & 0x7fffu);
            const auto result = queue.push(value);
            if (model.size() == 4) {
                if (result || result.error() != candidate::queue_error::full) { return 1; }
            } else {
                if (!result) { return 2; }
                model.push_back(value);
            }
        } else if (operation == 3u) {
            const auto result = queue.pop();
            if (model.empty()) {
                if (result || result.error() != candidate::queue_error::empty) { return 3; }
            } else {
                if (!result || *result != model.front()) { return 4; }
                model.pop_front();
            }
        } else {
            queue.clear();
            model.clear();
        }
        if (queue.size() != model.size()) { return 5; }
    }
    queue.clear();
    if (queue.size() != 0 || queue.pop()) { return 6; }
}
