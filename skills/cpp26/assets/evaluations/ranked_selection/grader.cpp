import std;
import candidate.selection;

namespace {
struct rank_failure { const void* token; std::size_t index; };
auto fail(int code, std::string_view reason) -> int {
    std::cerr << "selection check " << code << ": " << reason << '\n';
    return code;
}
}

auto main() -> int {
    try {
        static_assert(!std::is_copy_constructible_v<candidate::record>);
        static_assert(std::is_move_constructible_v<candidate::record>);
        std::size_t calls{};
        auto empty_rank = [&](const candidate::record&) -> std::int64_t { ++calls; return 0; };
        if (candidate::select_best({}, empty_rank) || calls != 0) { return fail(1, "empty input must not invoke rank"); }
        std::array rows{candidate::record{5, 7}, candidate::record{8, 7}, candidate::record{13, 7}, candidate::record{21, 7}};
        const std::array<std::int64_t, 4> negative{-7, -2, -2, -9};
        auto rank = [&](const candidate::record& row) -> std::int64_t {
            if (calls >= rows.size() || std::addressof(row) != std::addressof(rows[calls])) {
                throw rank_failure{std::addressof(rows), calls};
            }
            return negative[calls++];
        };
        const auto selected = candidate::select_best(rows, rank);
        if (!selected || calls != 4 || std::addressof(*selected) != std::addressof(rows[1])) { return fail(2, "first greatest rank, call count or source identity violated"); }
        rows[1].value = 42;
        if (selected->value != 42) { return fail(3, "result must alias the caller's record"); }

        // Evaluate every callback, including after a maximal first result.
        calls = 0;
        auto maximal = [&](const candidate::record& row) -> std::int64_t {
            if (calls >= rows.size() || std::addressof(row) != std::addressof(rows[calls])) { throw 1; }
            return calls++ == 0 ? std::numeric_limits<std::int64_t>::max() : 0;
        };
        const auto first = candidate::select_best(rows, maximal);
        if (!first || calls != 4 || std::addressof(*first) != std::addressof(rows[0])) { return fail(4, "maximal rank does not permit skipping callbacks"); }

        calls = 0;
        const auto token = std::addressof(calls);
        auto throwing = [&](const candidate::record& row) -> std::int64_t {
            if (calls >= rows.size() || std::addressof(row) != std::addressof(rows[calls])) { throw 2; }
            const auto index = calls++;
            if (index == 2) { throw rank_failure{token, index}; }
            return -1;
        };
        try {
            static_cast<void>(candidate::select_best(rows, throwing));
            return fail(5, "callback exception was swallowed");
        } catch (const rank_failure& error) {
            if (calls != 3 || error.token != token || error.index != 2) { return fail(6, "callback exception/order changed"); }
        } catch (...) { return fail(7, "callback exception type changed"); }
        if (rows[0].value != 5 || rows[1].value != 42 || rows[2].value != 13 || rows[3].value != 21) { return fail(8, "input payload changed"); }
        for (const auto& row : rows) { if (row.id != 7) { return fail(9, "input identity changed"); } }
    } catch (...) { return fail(10, "unexpected exception while auditing callback invocation"); }
}
