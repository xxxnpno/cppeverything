export module cppe.metrics;
import std;
import cppe.common;

export namespace cppe {
using Samples = std::vector<double>;

auto median(Samples values) -> double {
    if (values.empty()) {
        throw std::invalid_argument("No samples to summarize");
    }
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    if (values.size() % 2) {
        return *middle;
    }
    return std::midpoint(*middle, *std::max_element(values.begin(), middle));
}

auto paired_summary(Json& row, const Samples& baseline, const Samples& candidate, std::size_t per_round = 0)
    -> void {
    if (baseline.size() != candidate.size() || baseline.size() < 3) {
        throw std::invalid_argument("At least three complete pairs are required");
    }
    Samples ratios, ab, ba;
    std::size_t wins{};
    for (std::size_t index{}; index < baseline.size(); ++index) {
        if (!(baseline[index] > 0) || !(candidate[index] > 0)) {
            throw std::invalid_argument("Nonpositive timing");
        }
        ratios.push_back(baseline[index] / candidate[index]);
        const auto pair = per_round ? index % per_round : index;
        (pair % 2 ? ba : ab).push_back(ratios.back());
        wins += candidate[index] < baseline[index];
    }
    row["median_paired_ratio"] = median(ratios);
    const auto first = median(ab), second = median(ba);
    row["median_ratio_by_order"] = Json{{"AB", first}, {"BA", second}};
    row["order_reversal"] = std::min(first, second) < 1.0 && std::max(first, second) > 1.0;
    row["candidate_faster_pairs"] = wins;
}

auto elapsed_stats(const Samples& samples) -> Json {
    const auto center = median(samples);
    const auto count = static_cast<double>(samples.size());
    const auto mean = std::accumulate(samples.begin(), samples.end(), 0.0) / count;
    Samples deviations;
    double sum_squares{};
    Json raw = Json::array();
    for (const auto seconds : samples) {
        deviations.push_back(std::abs(seconds - center));
        const auto difference = seconds - mean;
        sum_squares += difference * difference;
        raw.push_back(seconds);
    }
    const auto deviation = count > 1 ? std::sqrt(sum_squares / (count - 1)) : 0.;
    const auto [low, high] = std::ranges::minmax(samples);
    return {{"samples_seconds", std::move(raw)},
            {"median_seconds", center},
            {"mean_seconds", mean},
            {"mad_seconds", median(std::move(deviations))},
            {"stdev_seconds", deviation},
            {"coefficient_of_variation", mean ? Json(deviation / mean) : Json(nullptr)},
            {"min_seconds", low},
            {"max_seconds", high}};
}

auto validate_schedule(int runs, int warmup) -> void {
    if (runs < 3 || runs > 1000 || warmup < 0 || warmup > 1000) {
        throw std::invalid_argument("Benchmark runs must be 3..1000 and warmup must be 0..1000");
    }
}

auto host_environment() -> Json {
    return {{"platform", platform_description()},
            {"machine", machine_description()},
            {"logical_cpus", std::thread::hardware_concurrency()},
            {"processor", processor_description()},
            {"python", nullptr},
            {"runner", "cppe C++26"}};
}
}
