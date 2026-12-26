export module cppe.sweep;
import std;
import cppe.common;
import cppe.metrics;
import cppe.benchmark;
export import cppe.selection;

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
    const SourceTree tree(root);
    for (const auto& [name, digest] : snapshot.items()) {
        const auto relative = path_from(name);
        const auto target = trial / relative;
        const auto input = root / relative;
        const auto bytes =
            name == source && variant.file != input ? read_bytes(variant.file) : tree.require(input);
        if (sha256(bytes) != (name == source ? variant.digest : digest.get<std::string>())) {
            throw std::runtime_error("Input changed while preparing a trial: " + name);
        }
        write_bytes(target, bytes);
    }
    // Collect the defining object for each linked kernel in the isolated
    // build. Leave the user's CMake files and existing build tree alone.
    const auto cmake = trial / "CMakeLists.txt";
    auto text =
        read_bytes(cmake) +
        "\ntarget_link_options(cppe_bench PRIVATE \"LINKER:-Map=cppe-sweep.map,--cref,--demangle\")\n";
    if (!flags.empty()) {
        // Keep a single flag profile for the whole module graph, including import std.
        text += "string(APPEND CMAKE_CXX_FLAGS_RELEASE \" " + join(flags, " ") + "\")\n";
    }
    write_bytes(cmake, text);
}

export auto sweep(const Context& context, const fs::path& project, Options options, const std::string& source,
                  const Strings& variants, Strings profiles, int rounds, int minimum_gain) -> Json {
    validate_schedule(options.runs, options.warmup);
    validate_rounds(rounds, minimum_gain);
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
        // All variants are compiled at the same relative source path. Repeating
        // the same input under another filename must not buy another trial.
        const auto digest = file_hash(file);
        if (!std::ranges::contains(sources, digest, &Variant::digest)) {
            sources.push_back({file, digest});
        }
    }
    if (sources.size() == 1 && profiles.size() == 1) {
        throw std::invalid_argument("A sweep needs two distinct profiles or different implementation bytes");
    }
    const auto started = timestamp();
    const TemporaryDirectory workspace("cppe-sweep-");
    const auto directory = [&](std::size_t index) { return workspace.path() / std::to_string(index); };
    Json trials = Json::array(), groups = Json::object(), schedule = Json::array();
    std::vector<std::size_t> ready;
    // Finish compilation and disassembly for every build before starting any timers.
    for (const auto& variant : sources) {
        for (const auto& profile : profiles) {
            const auto path = directory(trials.size());
            options.profile_flags = profile_flags(profile);
            stage_trial(path, root, before, variant, source, options.profile_flags);
            auto result = prepare(context, path, options, &workspace);
            if (result.at("status").get<std::string>() == "ready") {
                ready.push_back(trials.size());
            }
            trials.push_back(Json{{"implementation", path_text(variant.file)},
                                  {"sha256", variant.digest},
                                  {"profile", profile},
                                  {"flags", options.profile_flags},
                                  {"result", std::move(result)}});
        }
    }

    std::vector<std::vector<Json>> samples(trials.size());
    for (int round{}; round < rounds; ++round) {
        Json order = Json::array();
        for (const auto index : trial_order(ready, round)) {
            auto& result = trials[index]["result"];
            if (result.contains("failed_round")) {
                continue;
            }
            order.push_back(index);
            measure(result, directory(index), options);
            if (!result.at("ok").get<bool>()) {
                result["failed_round"] = round + 1;
                samples[index].clear();
                continue;
            }
            samples[index].push_back(std::move(result["benchmarks"]));
            result["benchmarks"] = Json::array();
        }
        schedule.push_back(std::move(order));
    }
    int status{};
    for (std::size_t index{}; index < trials.size(); ++index) {
        auto& result = trials[index]["result"];
        status = std::max(status, result.at("exit_code").get<int>());
        if (!result.at("ok").get<bool>()) {
            continue;
        }
        result["benchmarks"] = pool_rounds(std::move(samples[index]));
        result["rounds"] = rounds;
        result["runs_per_round"] = options.runs;
        result["warmup_per_round"] = options.warmup;
        result["runs"] = rounds * options.runs;
        result["warmup"] = rounds * options.warmup;
        const auto digest = result.at("assembly").at("candidate").at("code_sha256").get<std::string>();
        if (!groups.contains(digest)) {
            groups[digest] = Json::array();
        }
        groups[digest].push_back(index);
    }
    if (before != inputs(root) || !std::ranges::all_of(sources, [](const Variant& item) {
            return file_hash(item.file) == item.digest;
        })) {
        throw std::runtime_error("Original benchmark inputs changed during the sweep");
    }
    auto choices = tradeoffs(trials);
    auto decisions = selection(trials, rounds, minimum_gain);
    return {{"schema_version", 1},
            {"kind", "assembly-sweep"},
            {"source", source},
            {"inputs", before},
            {"timestamp_utc", started},
            {"rounds", rounds},
            {"round_order", std::move(schedule)},
            {"selection", std::move(decisions)},
            {"tradeoffs", std::move(choices)},
            {"trials", std::move(trials)},
            {"code_groups", std::move(groups)},
            {"ok", status == 0},
            {"exit_code", status},
            {"scope", "Flags apply to the whole build. Each round measures separate processes. "
                      "Confirm the result on the deployment CPU and workload."}};
}
}
