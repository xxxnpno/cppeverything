import std;
import cppe.workload;

// Subtract a symbol in the same image so ASLR cancels out. Only x86-64 ELF
// and PE/COFF targets with direct code pointers use this measurement adapter.
extern "C" auto cppe_bench_anchor() noexcept -> std::uintptr_t {
    return std::bit_cast<std::uintptr_t>(&cppe_bench_anchor);
}

namespace {
using clock_type = std::chrono::steady_clock;
using duration = std::chrono::nanoseconds;

auto number(std::string_view text) -> std::optional<int> {
    int value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || value < 0 || value > 1000) {
        return std::nullopt;
    }
    return value;
}

auto measure(auto function, const workload::sample& test, auto& results)
    -> std::optional<duration> {
    const auto start = clock_type::now();
    for (auto& value : results) {
        value = function(test.input);
    }
    const auto elapsed = std::chrono::duration_cast<duration>(clock_type::now() - start);
    // Every call stays observable. Validation, allocation and I/O are outside the interval.
    if (elapsed.count() <= 0 || !std::ranges::all_of(results, [&](const auto& value) {
            return value == test.expected;
        })) {
        return std::nullopt;
    }
    return elapsed;
}

auto pairs(const workload::sample& test, int count, std::string_view phase) -> bool {
    // Keep ownership, destruction and reuse on the same side of each pair.
    // The two representations need only compare equal to the independent oracle.
    std::vector<decltype(workload::baseline(test.input))> old_results(test.calls);
    std::vector<decltype(workload::candidate(test.input))> new_results(test.calls);
    for (int index = 0; index < count; ++index) {
        const auto first = index % 2 == 0;
        const auto a = [&] { return measure(workload::baseline, test, old_results); };
        const auto b = [&] { return measure(workload::candidate, test, new_results); };
        const auto left = first ? a() : b();
        const auto right = first ? b() : a();
        if (!left || !right) { return false; }
        std::println("{} {} {} {} {} {}", test.id, phase, index, first ? "AB" : "BA",
                     (first ? left : right)->count(), (first ? right : left)->count());
    }
    return true;
}
}

auto main(int argc, char* argv[]) -> int {
    const bool check = argc == 1;
    if (!check && argc != 5) { return 2; }
    const auto runs = check ? std::optional{0} : number(argv[1]);
    const auto warmup = check ? std::optional{0} : number(argv[2]);
    if (!runs || !warmup || (!check && *runs < 3)) { return 2; }
    if (!check) {
        const auto relative = [](auto function) {
            return std::bit_cast<std::uintptr_t>(function) - cppe_bench_anchor();
        };
        const auto baseline = relative(workload::baseline);
        const auto candidate = relative(workload::candidate);
        if (baseline == candidate || std::to_string(baseline) != argv[3] || std::to_string(candidate) != argv[4]) {
            std::cerr << "Kernel binding mismatch. Match cppe.toml symbols to the workload module.\n";
            return 2;
        }
        std::println("binding {} {}", baseline, candidate);
    }

    std::ifstream input{"workload.txt"};
    std::vector<workload::sample> timed;
    std::size_t checked{};
    for (std::string line; std::getline(input, line);) {
        auto test = workload::parse(line);
        if (!test) { std::cerr << "Malformed workload row " << checked + 1 << '\n'; return 2; }
        if (workload::baseline(test->input) != test->expected) {
            std::cerr << "Baseline mismatch on " << test->id << '\n';
            return 2;
        }
        if (workload::candidate(test->input) != test->expected) {
            std::cerr << "Candidate mismatch on " << test->id << '\n';
            return 1;
        }
        ++checked;
        if (test->calls) { timed.push_back(std::move(*test)); }
    }
    if (!input.eof() || timed.empty()) { return 2; }
    std::println("checked {}", checked);
    if (!check) {
        for (const auto& test : timed) {
            if (!pairs(test, *warmup, "warmup") || !pairs(test, *runs, "sample")) {
                std::cerr << "Unstable result or clock on " << test.id << '\n';
                return 1;
            }
        }
    }
}
