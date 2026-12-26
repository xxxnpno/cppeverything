export module cppe.workload;
import std;
import cppe.common;
import cppe.scaffold;
import cppe.metrics;
import cppe.disassembly;

namespace cppe::bench {
using Integer = std::int64_t;
using Values = std::vector<Integer>;

// An independent unsigned sign-bit oracle. The measured candidate uses
// ckd_add and the baseline checks bounds with signed comparisons.
auto expected_sum(const Values& input) -> std::string {
    std::uint64_t total{};
    constexpr auto sign = std::uint64_t{1} << 63;
    for (const auto value : input) {
        const auto addend = static_cast<std::uint64_t>(value);
        const auto sum = total + addend;
        if (((total ^ sum) & (addend ^ sum) & sign) != 0) {
            return "overflow";
        }
        total = sum;
    }
    return std::to_string(std::bit_cast<Integer>(total));
}

// Reuse the starter's parser and scalar tail, including its error policy.
// The alternatives live outside src/ so ordinary builds keep the compact loop.
auto write_variants(const fs::path& root) -> void {
    const auto source = read_text(root / "src/total.cpp");
    constexpr std::string_view tail = "    for (const auto value : values) {";
    const auto position = source.find(tail);
    if (position == std::string::npos || position != source.rfind(tail)) {
        throw std::logic_error("Expected one scalar loop in the checked sum starter");
    }
    constexpr std::string_view grouped = R"(    while (values.size() >= WIDTH) {
        for (const auto value : values.first<WIDTH>()) {
            if (::ckd_add(&result, result, value)) {
                return std::unexpected(total_error::overflow);
            }
        }
        values = values.subspan<WIDTH>();
    }
)";
    for (const auto width : {4, 8}) {
        auto variant = source;
        const auto count = std::to_string(width);
        variant.insert(position, replace_all(std::string(grouped), "WIDTH", count));
        write_bytes(root / "variants" / ("group" + count + ".cpp"), variant);
    }
}

export auto example(const Context& context, const fs::path& destination, std::string_view agent) -> Json {
    const auto root = resolved(destination);
    init_project(context, root, "hotpath", {"checked_add"});
    copy_tree(context.skill / "assets/benchmark", root);
    write_variants(root);
    write_bytes(root / "CMakeLists.txt", read_text(root / "CMakeLists.txt") + "\ninclude(benchmark.cmake)\n");
    write_bytes(
        root / "cppe.toml",
        read_text(root / "cppe.toml") +
            "\n[benchmark]\nbaseline_symbol = \"bounds_total\"\ncandidate_symbol = \"checked_total\"\n");
    std::size_t count{};
    std::string text;
    text.reserve(2'000'000);
    const auto add = [&](const std::string& id, const Values& values, int calls = 0) {
        text += id + " " + std::to_string(calls) + " " + std::to_string(values.size()) + " " +
                expected_sum(values);
        for (const auto value : values) {
            text += ' ';
            text += std::to_string(value);
        }
        text += '\n';
        ++count;
    };
    constexpr auto low = std::numeric_limits<Integer>::min(), high = std::numeric_limits<Integer>::max();
    constexpr std::array<Integer, 7> edges{low, low + 1, -1, 0, 1, high - 1, high};
    for (std::size_t length{}, combinations = 1; length <= 3; ++length, combinations *= edges.size()) {
        for (std::size_t i{}; i < combinations; ++i) {
            Values input(length);
            auto digits = i;
            for (auto& value : input | std::views::reverse) {
                value = edges[digits % edges.size()];
                digits /= edges.size();
            }
            add("edge-" + std::to_string(count), input);
        }
    }
    constexpr auto seed = 261225;
    std::mt19937_64 random(seed);
    for (int i{}; i < 64; ++i) {
        Values values(4 + random() % 61);
        for (auto& value : values) {
            value = std::bit_cast<Integer>(random());
        }
        add("random-" + std::to_string(i), values);
    }
    const auto mixed = [&] { return static_cast<Integer>(random() % 2001) - 1000; };
    add("short", {7, -15, 0, 16, -2, 4, 1, 9}, 200000);
    Values large(65536);
    for (auto& value : large) {
        value = static_cast<Integer>(random() % 1000) + 1;
    }
    add("positive", large, 128);
    std::ranges::generate(large, mixed);
    add("mixed", large, 128);
    const auto tail = [&](std::size_t length) {
        Values values(length - 1);
        std::ranges::generate(values, mixed);
        values.push_back(42);
        add("tail-" + std::to_string(length), values);
    };
    for (std::size_t length = 1; length <= 33; ++length) {
        tail(length);
    }
    for (const std::size_t length : {64U, 256U, 1024U, 65536U}) {
        tail(length - 1);
        tail(length);
        tail(length + 1);
    }
    write_bytes(root / "workload.txt", text);
    if (!agent.empty()) {
        install_skill(context, root, agent);
    }
    return {
        {"project", path_text(root)}, {"cases", count}, {"seed", seed}, {"workload_sha256", sha256(text)}};
}

export struct Sample {
    std::string id;
    std::uint64_t calls{};
    std::uint64_t elements{};
};
export struct Plan {
    std::size_t checked{};
    std::vector<Sample> timed;
};

export auto read_plan(const fs::path& path) -> Plan {
    Plan plan;
    std::set<std::string> ids;
    std::ifstream input(path);
    for (std::string line; std::getline(input, line);) {
        std::istringstream row(line);
        std::string id, calls, size, expected;
        if (!(row >> id >> calls >> size >> expected) || !ids.insert(id).second ||
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") !=
                id.npos) {
            throw std::invalid_argument("Invalid or duplicate workload record " +
                                        std::to_string(plan.checked + 1));
        }
        Sample test{id, assembly::unsigned_number(calls), assembly::unsigned_number(size)};
        if (test.calls > 1'000'000 || test.elements > 1'000'000) {
            throw std::invalid_argument("Workload record exceeds one million calls or elements: " + id);
        }
        ++plan.checked;
        if (test.calls) {
            plan.timed.push_back(std::move(test));
        }
    }
    if (!input.eof() || plan.timed.empty()) {
        throw std::invalid_argument("Expected readable workload.txt with timed cases");
    }
    return plan;
}

auto timing_stats(const Samples& times, std::uint64_t calls) -> Json {
    const auto center = median(times);
    Samples deviations;
    for (const auto time : times) {
        deviations.push_back(std::abs(time - center));
    }
    const auto [low, high] = std::ranges::minmax(times);
    return {{"median_batch_ns", center},
            {"median_ns_per_call", center / static_cast<double>(calls)},
            {"mad_ns_per_call", median(deviations) / static_cast<double>(calls)},
            {"min_sample_ns", low},
            {"max_sample_ns", high}};
}

export auto measurements(std::string_view output, const Plan& plan, int runs, int warmup,
                         const std::string& binding) -> Json {
    validate_schedule(runs, warmup);
    std::istringstream lines{std::string(output)};
    const auto next = [&] {
        std::string line;
        if (!std::getline(lines, line)) {
            throw std::invalid_argument("Incomplete benchmark output");
        }
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        return line;
    };
    if (next() != binding) {
        throw std::invalid_argument("Benchmark did not confirm both kernel bindings");
    }
    if (next() != "checked " + std::to_string(plan.checked)) {
        throw std::invalid_argument("Wrong number of checked cases");
    }
    Json records = Json::array();
    for (const auto& test : plan.timed) {
        Json row{{"id", test.id},
                 {"elements", test.elements},
                 {"calls", test.calls},
                 {"warmup", Json::array()},
                 {"samples", Json::array()}};
        Samples before, after;
        for (const bool sampled : {false, true}) {
            for (int i{}; i < (sampled ? runs : warmup); ++i) {
                const auto order = i % 2 ? "BA" : "AB";
                const auto fields = split(next(), ' ');
                if (fields.size() != 6 || fields[0] != test.id ||
                    fields[1] != (sampled ? "sample" : "warmup") || fields[2] != std::to_string(i) ||
                    fields[3] != order) {
                    throw std::invalid_argument("Missing or out-of-order timing for " + test.id);
                }
                const auto a = assembly::unsigned_number(fields[4]), b = assembly::unsigned_number(fields[5]);
                if (!a || !b || !std::in_range<std::int64_t>(a) || !std::in_range<std::int64_t>(b)) {
                    throw std::invalid_argument("Expected positive nanoseconds for " + test.id);
                }
                row[sampled ? "samples" : "warmup"].push_back(
                    Json{{"order", order}, {"baseline_ns", a}, {"candidate_ns", b}});
                if (sampled) {
                    before.push_back(static_cast<double>(a));
                    after.push_back(static_cast<double>(b));
                }
            }
        }
        row["baseline"] = timing_stats(before, test.calls);
        row["candidate"] = timing_stats(after, test.calls);
        paired_summary(row, before, after);
        records.push_back(std::move(row));
    }
    if (lines.peek() != std::char_traits<char>::eof()) {
        throw std::invalid_argument("Unexpected trailing benchmark output");
    }
    return records;
}

// Keep every raw pair and the per-process medians. AB starts afresh in
// each process, including when a round has an odd number of observations.
export auto pool_rounds(std::vector<Json> rounds) -> Json {
    if (rounds.empty() || rounds.front().empty()) {
        throw std::invalid_argument("No complete rounds to summarize");
    }
    Json totals = Json::array();
    for (std::size_t test{}; test < rounds.front().size(); ++test) {
        const auto& first = rounds.front()[test];
        const auto count = first.at("samples").size();
        const auto calls = first.at("calls").get<std::uint64_t>();
        Json row{
            {"id", first.at("id")},           {"calls", calls},          {"elements", first.at("elements")},
            {"round_medians", Json::array()}, {"warmup", Json::array()}, {"samples", Json::array()}};
        Samples before, after, pooled_ab, pooled_ba;
        for (std::size_t i{}; i < rounds.size(); ++i) {
            if (rounds[i].size() != rounds.front().size()) {
                throw std::invalid_argument("Incomplete workloads between benchmark rounds");
            }
            auto& current = rounds[i][test];
            if (current.at("id") != row.at("id") || current.at("calls") != row.at("calls") ||
                current.at("elements") != row.at("elements") || current.at("samples").size() != count) {
                throw std::invalid_argument("Inconsistent workloads between benchmark rounds");
            }
            Samples ab, ba;
            for (const auto& pair : current.at("samples").as_array()) {
                before.push_back(pair.at("baseline_ns").get<double>());
                after.push_back(pair.at("candidate_ns").get<double>());
                (pair.at("order").get<std::string>() == "AB" ? ab : ba).push_back(after.back());
            }
            pooled_ab.append_range(ab);
            pooled_ba.append_range(ba);
            const auto first = median(std::move(ab)), second = median(std::move(ba));
            row["round_medians"].push_back(
                Json{{"round", i + 1},
                     {"candidate_batch_ns", current.at("candidate").at("median_batch_ns")},
                     {"candidate_ab_batch_ns", first},
                     {"candidate_ba_batch_ns", second},
                     {"baseline_ns_per_call", current.at("baseline").at("median_ns_per_call")},
                     {"candidate_ns_per_call", current.at("candidate").at("median_ns_per_call")},
                     {"candidate_ab_ns_per_call", first / static_cast<double>(calls)},
                     {"candidate_ba_ns_per_call", second / static_cast<double>(calls)}});
            for (const auto key : {"warmup", "samples"}) {
                for (auto& pair : current[key].as_array()) {
                    pair["round"] = i + 1;
                    row[key].push_back(std::move(pair));
                }
            }
        }
        row["baseline"] = timing_stats(before, calls);
        row["candidate"] = timing_stats(after, calls);
        row["candidate"]["median_ab_batch_ns"] = median(std::move(pooled_ab));
        row["candidate"]["median_ba_batch_ns"] = median(std::move(pooled_ba));
        paired_summary(row, before, after, count);
        totals.push_back(std::move(row));
    }
    return totals;
}
}
