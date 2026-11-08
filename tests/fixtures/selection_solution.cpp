module candidate.selection;
import std;

namespace candidate {
auto select_best(std::span<const record> records, std::function_ref<std::int64_t(const record&)> rank)
    -> std::optional<const record&> {
    std::optional<const record&> best;
    std::int64_t best_score{};
    for (const auto& row : records) {
        const auto score = rank(row);
        if (!best || score > best_score) {
            best = std::optional<const record&>{row};
            best_score = score;
        }
    }
    return best;
}
}
