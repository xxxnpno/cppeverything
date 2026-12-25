export module cppe.sweep;
import std;
import cppe.common;
import cppe.metrics;
import cppe.benchmark;

namespace cppe::bench {
auto profile_flags(std::string_view profile) -> Strings {
    if (profile == "release") {
        return {};
    }
    if (profile == "O2" || profile == "O3" || profile == "Os") {
        return {"-" + std::string(profile)};
    }
    if (profile == "unroll") {
        return {"-O3", "-funroll-loops"};
    }
    if (profile == "native") {
        return {"-O3", "-march=native", "-mtune=native"};
    }
    throw std::invalid_argument("Unknown GCC profile. Use release, O2, O3, Os, unroll or native.");
}

struct Variant {
    fs::path file;
    std::string digest;
};

// Keep a point when no other passing build is as small and as fast with
// at least one strict improvement. Never mix workloads or add the metrics.
export auto tradeoffs(const Json& trials) -> Json {
    struct Point {
        std::size_t trial, bytes;
        double time, mad;
    };
    std::map<std::string, std::vector<Point>> workloads;
    for (std::size_t index{}; index < trials.size(); ++index) {
        const auto& result = trials[index].at("result");
        if (!result.at("ok").get<bool>()) {
            continue;
        }
        const auto bytes = result.at("assembly").at("candidate").at("metrics").at("bytes").get<std::size_t>();
        for (const auto& test : result.at("benchmarks").as_array()) {
            const auto& values = test.at("candidate");
            workloads[test.at("id").get<std::string>()].push_back(
                {index, bytes, values.at("median_ns_per_call").get<double>(),
                 values.at("mad_ns_per_call").get<double>()});
        }
    }
    Json rows = Json::array();
    for (auto& [id, points] : workloads) {
        std::ranges::sort(points, [](const Point& a, const Point& b) {
            return std::tie(a.bytes, a.time, a.trial) < std::tie(b.bytes, b.time, b.trial);
        });
        Json frontier = Json::array();
        const Point* best{};
        for (const auto& point : points) {
            if (best &&
                (point.time > best->time || (point.time == best->time && point.bytes > best->bytes))) {
                continue;
            }
            frontier.push_back(Json{{"trial", point.trial},
                                    {"bytes", point.bytes},
                                    {"median_ns_per_call", point.time},
                                    {"mad_ns_per_call", point.mad}});
            best = &point;
        }
        rows.push_back(Json{{"id", id}, {"frontier", std::move(frontier)}});
    }
    return rows;
}

auto stage_trial(const fs::path& trial, const fs::path& root, const Json& snapshot, const Variant& variant,
                 const std::string& source, const Strings& flags) -> void {
    for (const auto& [name, digest] : snapshot.items()) {
        const auto relative = path_from(name);
        const auto target = trial / relative;
        const auto bytes = read_bytes(name == source ? variant.file : root / relative);
        if (sha256(bytes) != (name == source ? variant.digest : digest.get<std::string>())) {
            throw std::runtime_error("Input changed while preparing a trial: " + name);
        }
        write_bytes(target, bytes);
    }
    if (!flags.empty()) {
        // Keep a single flag profile for the whole module graph, including import std.
        const auto cmake = trial / "CMakeLists.txt";
        write_bytes(cmake, read_bytes(cmake) + "\nstring(APPEND CMAKE_CXX_FLAGS_RELEASE \" " +
                               join(flags, " ") + "\")\n");
    }
}

export auto sweep(const Context& context, const fs::path& project, Options options, const std::string& source,
                  const Strings& variants, Strings profiles) -> Json {
    validate_schedule(options.runs, options.warmup);
    const auto root = resolved(project);
    const auto before = inputs(root);
    if (!source.starts_with("src/") || !source.ends_with(".cpp") || !before.contains(source) ||
        source == "src/baseline.cpp" || source == "src/measure.cpp" || source == "src/main.cpp") {
        throw std::invalid_argument("Select an existing candidate with --source src/name.cpp");
    }
    options.source = path_from(source);
    if (profiles.empty()) {
        profiles = variants.empty() ? Strings{"O2", "O3", "Os", "unroll"} : Strings{"release"};
    }
    profiles = unique(std::move(profiles));
    for (const auto& profile : profiles) {
        static_cast<void>(profile_flags(profile));
    }
    std::vector<Variant> sources{{root / options.source, before.at(source).get<std::string>()}};
    for (const auto& path : variants) {
        const auto file = resolved(path_from(path));
        if (!fs::is_regular_file(file) || file.extension() != ".cpp") {
            throw std::invalid_argument("Expected a candidate .cpp file: " + path);
        }
        if (std::ranges::none_of(sources,
                                 [&](const Variant& item) { return fs::equivalent(item.file, file); })) {
            sources.push_back({file, file_hash(file)});
        }
    }
    if (sources.size() == 1 && profiles.size() == 1) {
        throw std::invalid_argument("A sweep needs two profiles or implementations");
    }
    Json trials = Json::array(), groups = Json::object();
    const auto started = timestamp();
    int status{};
    for (const auto& variant : sources) {
        for (const auto& profile : profiles) {
            TemporaryDirectory trial("cppe-sweep-");
            options.profile_flags = profile_flags(profile);
            stage_trial(trial.path(), root, before, variant, source, options.profile_flags);
            auto result = run(context, trial.path(), options);
            if (result.at("ok").get<bool>()) {
                const auto digest =
                    result.at("assembly").at("candidate").at("code_sha256").get<std::string>();
                if (!groups.contains(digest)) {
                    groups[digest] = Json::array();
                }
                groups[digest].push_back(trials.size());
            }
            status = std::max(status, result.at("exit_code").get<int>());
            trials.push_back(Json{{"implementation", path_text(variant.file)},
                                  {"sha256", variant.digest},
                                  {"profile", profile},
                                  {"flags", options.profile_flags},
                                  {"result", std::move(result)}});
        }
    }
    if (before != inputs(root) || !std::ranges::all_of(sources, [](const Variant& item) {
            return file_hash(item.file) == item.digest;
        })) {
        throw std::runtime_error("Original benchmark inputs changed during the sweep");
    }
    auto choices = tradeoffs(trials);
    return {{"schema_version", 1},
            {"kind", "assembly-sweep"},
            {"source", source},
            {"inputs", before},
            {"timestamp_utc", started},
            {"tradeoffs", std::move(choices)},
            {"trials", std::move(trials)},
            {"code_groups", std::move(groups)},
            {"ok", status == 0},
            {"exit_code", status},
            {"scope", "Flags apply to the whole build. Trials run separately. Observed medians can vary with "
                      "noise. Repeat close results on the deployment CPU."}};
}
}
