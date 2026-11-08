import std;
import candidate.selection;

namespace {
struct invocation_violation {};
auto number(std::string_view text) -> std::optional<std::int64_t> {
    std::int64_t value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) { return std::nullopt; }
    return value;
}
}

auto main(int argc, char* argv[]) -> int {
    if (argc < 1 || (argc - 1) % 2 != 0) { return 64; }
    std::vector<candidate::record> rows;
    std::vector<std::int64_t> scores;
    const auto count = static_cast<std::size_t>((argc - 1) / 2);
    rows.reserve(count);
    scores.reserve(count);
    for (int index = 1; index < argc; index += 2) {
        const auto payload = number(argv[index]);
        const auto score = number(argv[index + 1]);
        if (!payload || !score) { return 64; }
        rows.emplace_back(*payload, rows.size());
        scores.push_back(*score);
    }
    std::size_t seen{};
    bool violated{};
    auto rank = [&](const candidate::record& row) -> std::int64_t {
        if (seen >= rows.size() || std::addressof(row) != std::addressof(rows[seen])) {
            violated = true;
            throw invocation_violation{};
        }
        return scores[seen++];
    };
    try {
        const auto result = candidate::select_best(rows, rank);
        if (violated || seen != rows.size()) { return 70; }
        for (std::size_t index{}; index < rows.size(); ++index) {
            const auto original = number(argv[1 + 2 * index]);
            if (!original || rows[index].value != *original || rows[index].id != index) { return 71; }
        }
        if (!result) { std::cout << "index=none\n"; }
        else {
            const auto found = std::ranges::find_if(rows, [&](const auto& row) -> bool {
                return std::addressof(row) == std::addressof(*result);
            });
            if (found == rows.end()) { return 72; }
            std::cout << "index=" << std::distance(rows.begin(), found) << '\n';
        }
    } catch (...) { return 73; }
}
