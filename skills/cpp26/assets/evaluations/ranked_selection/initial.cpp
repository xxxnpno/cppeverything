module candidate.selection;
import std;

namespace candidate {
auto select_best(std::span<const record> records, std::function_ref<std::int64_t(const record&)> rank)
    -> std::optional<const record&> {
    static_cast<void>(records);
    static_cast<void>(rank);
    return std::nullopt; // Deliberately unfinished task body.
}
}
