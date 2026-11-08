import std;
import candidate.selection;

auto main() -> int {
    std::array rows{candidate::record{-7, 0}, candidate::record{-2, 1}, candidate::record{-2, 2}};
    int calls{};
    auto rank = [&calls](const candidate::record& row) -> std::int64_t { ++calls; return row.value; };
    const auto result = candidate::select_best(rows, rank);
    if (!result || std::addressof(*result) != std::addressof(rows[1]) || calls != 3) { return 1; }
}
