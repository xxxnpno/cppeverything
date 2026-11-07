import std;
import candidate.queue;

auto main() -> int {
    candidate::bounded_queue pending;
    if (!pending.push(42)) { return 1; }
    const auto value = pending.pop();
    if (!value || *value != 42) { return 2; }
    std::println("queue=42");
}
