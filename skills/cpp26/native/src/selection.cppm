export module cppe.selection;
import std;
import cppe.common;
import cppe.metrics;

namespace cppe::bench {
export auto validate_rounds(int rounds, int minimum_gain) -> void {
    if (rounds != 1 && (rounds < 4 || rounds > 20 || rounds % 2)) {
        throw std::invalid_argument("Use --rounds 1 for exploration or an even number from 4 to 20");
    }
    if (minimum_gain < 0 || minimum_gain > 99) {
        throw std::invalid_argument("--min-gain must be an integer percentage from 0 to 99");
    }
}

// Rotating the start of each pair spreads the first and last slots around.
// Mirroring its second round gives every pair of builds both process orders.
export auto trial_order(std::vector<std::size_t> ready, int round) -> std::vector<std::size_t> {
    if (!ready.empty()) {
        const auto start = static_cast<std::size_t>(round / 2) % ready.size();
        std::ranges::rotate(ready, ready.begin() + static_cast<std::ptrdiff_t>(start));
        if (round % 2) {
            std::ranges::reverse(ready);
        }
    }
    return ready;
}

auto candidate(const Json& trial) -> const Json& {
    return trial.at("result").at("assembly").at("candidate");
}

auto reduction(const Json& reference, const Json& alternative, std::string_view key) -> double {
    const auto current = reference.at(key).get<double>();
    const auto proposed = alternative.at(key).get<double>();
    if (!(current > 0) || !(proposed > 0)) {
        throw std::invalid_argument("Expected positive per-round medians");
    }
    return 100 * (current - proposed) / current;
}

auto order_gain(Samples gains) -> double {
    const auto value = median(std::move(gains));
    // The midpoint of two rounded percentages can fall a few ulps below
    // an exact integer boundary, especially if their signs differ. Each
    // term of a nonnegative midpoint is bounded in magnitude by 100.
    constexpr double roundoff = 4 * 100 * std::numeric_limits<double>::epsilon();
    const auto nearest = std::round(value);
    return std::abs(value - nearest) <= roundoff ? nearest : value;
}

auto compare_rounds(const Json& reference, const Json& alternative, bool identical, int minimum_gain)
    -> Json {
    const auto& original = reference.at("round_medians");
    const auto& other = alternative.at("round_medians");
    if (original.size() != other.size() || reference.at("id") != alternative.at("id") ||
        reference.at("calls") != alternative.at("calls") ||
        reference.at("elements") != alternative.at("elements")) {
        throw std::invalid_argument("Cannot compare different workloads or incomplete rounds");
    }
    Json raw = Json::array();
    Samples gains, ab, ba;
    for (std::size_t i{}; i < original.size(); ++i) {
        if (original[i].at("round") != Json(i + 1) || other[i].at("round") != Json(i + 1)) {
            throw std::invalid_argument("Missing or repeated round in trial comparison");
        }
        // The call counts are equal. Keep the integer or half-integer batch
        // medians to avoid rounding an exact threshold down during division.
        gains.push_back(reduction(original[i], other[i], "candidate_batch_ns"));
        ab.push_back(reduction(original[i], other[i], "candidate_ab_batch_ns"));
        ba.push_back(reduction(original[i], other[i], "candidate_ba_batch_ns"));
        raw.push_back(gains.back());
    }
    const auto worst = std::ranges::min(gains);
    const auto first = order_gain(std::move(ab)), second = order_gain(std::move(ba));
    const auto pooled_gain = [&](std::string_view key) {
        return reduction(reference.at("candidate"), alternative.at("candidate"), key);
    };
    const auto pooled = pooled_gain("median_batch_ns");
    const auto pooled_ab = pooled_gain("median_ab_batch_ns"), pooled_ba = pooled_gain("median_ba_batch_ns");
    const auto weaker = std::min({first, second, pooled_ab, pooled_ba});
    std::string reason = "qualified";
    if (identical) {
        reason = "identical-code";
    } else if (worst <= 0) {
        reason = std::ranges::max(gains) > 0 ? "inconsistent" : "no-gain";
    } else if (pooled <= 0) {
        reason = "no-pooled-gain";
    } else if (weaker <= 0) {
        reason = "order-sensitive";
    } else if (std::min({worst, weaker, pooled}) < minimum_gain) {
        reason = "below-threshold";
    }
    return {{"reason", reason},
            {"qualified", reason == "qualified"},
            {"round_gain_percent", std::move(raw)},
            {"pooled_gain_percent", pooled},
            {"pooled_ab_gain_percent", pooled_ab},
            {"pooled_ba_gain_percent", pooled_ba},
            {"median_gain_percent", median(std::move(gains))},
            {"worst_gain_percent", worst},
            {"ab_gain_percent", first},
            {"ba_gain_percent", second}};
}

// Compare the actual candidate in each executable with the candidate in
// trial zero. A profile also changes its own baseline and measurement code.
export auto selection(const Json& trials, int rounds, int minimum_gain) -> Json {
    validate_rounds(rounds, minimum_gain);
    Json report{{"reference_trial", 0},
                {"min_gain_percent", minimum_gain},
                {"status", "compared"},
                {"workloads", Json::array()},
                {"all_workloads", Json::array()}};
    if (trials.empty() || !trials[std::size_t{}].at("result").at("ok").get<bool>()) {
        report["status"] = "reference-failed";
        return report;
    }
    if (rounds == 1) {
        report["status"] = "single-round";
        return report;
    }
    const auto& reference = trials[std::size_t{}];
    const auto& rows = reference.at("result").at("benchmarks");
    std::vector<std::size_t> passes(trials.size());
    bool compared{};
    for (std::size_t test{}; test < rows.size(); ++test) {
        const auto& row = rows[test];
        if (row.at("round_medians").size() != static_cast<std::size_t>(rounds)) {
            throw std::invalid_argument("Incomplete reference rounds");
        }
        Json comparisons = Json::array();
        std::size_t preferred{}, bytes{};
        double margin{};
        for (std::size_t index = 1; index < trials.size(); ++index) {
            const auto& trial = trials[index];
            const auto& result = trial.at("result");
            if (!result.at("ok").get<bool>()) {
                continue;
            }
            if (result.at("benchmarks").size() != rows.size()) {
                throw std::invalid_argument("Incomplete trial workloads");
            }
            compared = true;
            const auto same = candidate(reference).at("code_sha256") == candidate(trial).at("code_sha256");
            auto item = compare_rounds(row, result.at("benchmarks")[test], same, minimum_gain);
            item["trial"] = index;
            if (item.at("qualified").get<bool>()) {
                ++passes[index];
                const auto worst = item.at("worst_gain_percent").get<double>();
                const auto size = candidate(trial).at("metrics").at("bytes").get<std::size_t>();
                if (!preferred || worst > margin || (worst == margin && size < bytes)) {
                    preferred = index;
                    margin = worst;
                    bytes = size;
                }
            }
            comparisons.push_back(std::move(item));
        }
        if (!comparisons.empty()) {
            report["workloads"].push_back(Json{{"id", row.at("id")},
                                               {"preferred_trial", preferred},
                                               {"comparisons", std::move(comparisons)}});
        }
    }
    if (!compared) {
        report["status"] = "no-alternatives";
    } else {
        for (std::size_t index = 1; index < trials.size(); ++index) {
            if (passes[index] == rows.size()) {
                report["all_workloads"].push_back(index);
            }
        }
    }
    return report;
}
}
