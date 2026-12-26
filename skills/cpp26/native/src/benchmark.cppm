export module cppe.benchmark;
import std;
import cppe.common;
import cppe.verify;
import cppe.metrics;
import cppe.assembly;
export import cppe.workload;

export namespace cppe::bench {
struct Options {
    std::string compiler = "g++";
    std::string objdump = "objdump";
    double timeout = 300;
    int runs = 11;
    int warmup = 2;
    std::optional<fs::path> build;
    Strings profile_flags;
    fs::path source;
    assembly::Checks checks;
};

auto inputs(const fs::path& root) -> Json {
    std::vector<fs::path> paths;
    for (const auto name : {"workload.txt", "cppe.toml", "CMakeLists.txt", "benchmark.cmake"}) {
        paths.push_back(root / name);
    }
    for (const auto name : {"src", "tests"}) {
        for (const auto& entry : fs::recursive_directory_iterator(root / name)) {
            if (entry.is_regular_file()) {
                paths.push_back(entry.path());
            }
        }
    }
    std::ranges::sort(paths);
    Json result = Json::object();
    for (const auto& path : paths) {
        if (!within(path, root)) {
            throw std::invalid_argument("Benchmark inputs must stay inside the project");
        }
        result[path_text(path.lexically_relative(root))] = file_hash(path);
    }
    return result;
}

auto diagnostic(const Json& stage) -> std::string {
    const auto& details = stage.at("details");
    if (details.contains("error")) {
        return details.at("error").get<std::string>();
    }
    if (const auto findings = details.find("findings"); findings && !findings->empty()) {
        const auto& item = (*findings)[std::size_t{}];
        return item.at("path").get<std::string>() + ":" + item.at("line").dump() + " " +
               item.at("message").get<std::string>();
    }
    const auto lines = split(details.value("output", ""), '\n');
    for (const auto token :
         {"mismatch on", "malformed workload", "fatal error", "error:", "cmake error", "failed"}) {
        for (const auto& line : lines) {
            if (lower(line).contains(token)) {
                return utf8_encode(utf8_decode(trim(line).substr(0, 500), true));
            }
        }
    }
    return {};
}

auto build_flags(const std::string& command) -> Strings {
    // Read only the standalone compiler switches. No command in this file is executed.
    Strings flags;
    std::istringstream terms(command);
    for (std::string term; terms >> term;) {
        if (term.starts_with('-')) {
            flags.push_back(term);
        }
    }
    return flags;
}

auto validate_commands(const Json& commands, const Options& options, const fs::path& root) -> void {
    if (commands.as_array().empty()) {
        throw std::invalid_argument("Empty compilation database");
    }
    bool saw_driver{}, saw_source = options.source.empty();
    for (const auto& row : commands.as_array()) {
        const auto file = path_from(row.at("file").get<std::string>());
        const auto flags = build_flags(row.at("command").get<std::string>());
        std::string optimization, architecture, tuning;
        bool lto{}, unroll{};
        for (const auto& flag : flags) {
            if (flag.starts_with("-O")) {
                optimization = flag;
            }
            if (flag.starts_with("-march=")) {
                architecture = flag;
            }
            if (flag.starts_with("-mtune=")) {
                tuning = flag;
            }
            if (flag == "-flto" || flag.starts_with("-flto=")) {
                lto = true;
            }
            if (flag == "-fno-lto") {
                lto = false;
            }
            if (flag == "-funroll-loops") {
                unroll = true;
            }
            if (flag == "-fno-unroll-loops") {
                unroll = false;
            }
            if (flag.starts_with("-fsanitize=") || flag == "-pg" || flag.starts_with("-fprofile-generate") ||
                flag == "--coverage" || flag == "-fprofile-arcs" || flag == "-finstrument-functions") {
                throw std::invalid_argument("Timing requires an uninstrumented Release build");
            }
        }
        if (optimization != "-O1" && optimization != "-O2" && optimization != "-O3" &&
            optimization != "-Os" && optimization != "-Oz" && optimization != "-Ofast") {
            throw std::invalid_argument(
                "Missing a verified optimization level in the Release compilation database");
        }
        if (!options.profile_flags.empty() &&
            (options.profile_flags.front() != optimization ||
             (std::ranges::contains(options.profile_flags, std::string_view{"-funroll-loops"}) && !unroll) ||
             (std::ranges::contains(options.profile_flags, std::string_view{"-march=native"}) &&
              (architecture != "-march=native" || tuning != "-mtune=native")))) {
            throw std::invalid_argument("Compiler commands do not match the requested optimization profile");
        }
        if (lto) {
            throw std::invalid_argument("Disable LTO to preserve independently callable kernels");
        }
        if (fs::equivalent(file, root / "src/measure.cpp")) {
            saw_driver = true;
        }
        if (!options.source.empty() && fs::equivalent(file, root / options.source)) {
            saw_source = true;
        }
    }
    if (!saw_driver || !saw_source) {
        throw std::invalid_argument("The requested source or measurement driver was not compiled");
    }
}

auto vectorizer(const fs::path& build) -> Json {
    auto evidence = Json::object();
    for (const auto& entry : fs::directory_iterator(build)) {
        const auto name = path_text(entry.path().filename());
        if (!entry.is_regular_file() || !name.ends_with(".vec.txt")) {
            continue;
        }
        std::ifstream input(entry.path(), std::ios::binary);
        std::array<char, 32768> buffer;
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        auto lines = split(
            utf8_encode(utf8_decode({buffer.data(), static_cast<std::size_t>(input.gcount())}, true)), '\n');
        if (lines.size() > 100) {
            lines.resize(100);
        }
        evidence[name] = lines;
    }
    return evidence;
}

auto kernel_address(const Json& function) -> std::uint64_t {
    const auto address = function.at("address").get<std::string>();
    return assembly::unsigned_number(std::string_view(address).substr(2), 16);
}

auto run(const Context& context, const fs::path& project, const Options& options) -> Json {
    validate_schedule(options.runs, options.warmup);
    const auto root = resolved(project);
    const auto before = inputs(root);
    const auto settings = config(root).value("benchmark", Json::object());
    const auto baseline = trim(settings.value("baseline_symbol", ""));
    const auto candidate = trim(settings.value("candidate_symbol", ""));
    if (baseline.empty() || candidate.empty() || baseline == candidate) {
        throw std::invalid_argument(
            "Set two distinct [benchmark] symbols in cppe.toml. Start with asm example.");
    }
    const auto plan = read_plan(root / "workload.txt");
    Json result{{"schema_version", 1},
                {"kind", "kernel-benchmark"},
                {"timestamp_utc", timestamp()},
                {"system", platform_description()},
                {"machine", machine_description()},
                {"processor", ""},
                {"inputs", before},
                {"cases", plan.checked},
                {"runs", options.runs},
                {"warmup", options.warmup},
                {"ok", false},
                {"exit_code", 2},
                {"status", "blocked"},
                {"benchmarks", Json::array()},
                {"scope", "Steady-clock batches include calls and result stores. Paired medians describe "
                          "this host and these inputs."}};
    const auto failed = [&] {
        result["exit_code"] = 1;
        result["status"] = "failed";
    };
    result["verification"] =
        verify(context, root, options.compiler, "Release", false, options.build, options.timeout, std::nullopt,
               &before);
    const auto& proof = result.at("verification");
    if (!proof.at("ok").get<bool>()) {
        for (const auto& stage : proof.at("stages").as_array()) {
            if (stage.at("status").get<std::string>() != "failed") {
                continue;
            }
            const auto name = stage.at("name").get<std::string>();
            const auto detail = diagnostic(stage);
            if (name == "test" || name == "source-policy" || name == "build") {
                failed();
            }
            result["error"] =
                "Release verification failed at " + name + (detail.empty() ? "" : " — " + detail);
            break;
        }
        return result;
    }
    const auto build = path_from(proof.at("build_dir").get<std::string>());
    const auto binary = build / (windows() ? "cppe_bench.exe" : "cppe_bench");
    try {
        const auto database = build / "compile_commands.json";
        const auto raw = read_bytes(database);
        result["compile_commands"] = parse_json(raw);
        validate_commands(result.at("compile_commands"), options, root);
        result["vectorizer"] = vectorizer(build);
        const assembly::Artifact image(binary, options.objdump, options.timeout);
        auto comparison = assembly::report(image, candidate, options.checks, nullptr, baseline);
        if (!comparison.at("ok").get<bool>()) {
            failed();
            result["error"] = "Linked candidate failed the requested instruction checks. Timing withheld.";
            result["assembly"] = std::move(comparison);
            return result;
        }
        const auto digest = comparison.at("candidate").at("artifact").at("sha256").get<std::string>();
        const auto& artifacts = proof.at("artifacts");
        if (artifacts.at("benchmark_sha256").get<std::string>() != digest ||
            artifacts.at("compile_commands_sha256").get<std::string>() != sha256(raw)) {
            throw std::runtime_error("Benchmark or compiler commands changed after CTest");
        }
        const auto anchor = kernel_address(image.inspect("cppe_bench_anchor"));
        const auto offset_a = kernel_address(comparison.at("baseline")) - anchor;
        const auto offset_b = kernel_address(comparison.at("candidate")) - anchor;
        if (offset_a == offset_b || !offset_a || !offset_b) {
            throw std::invalid_argument("Choose two distinct kernels");
        }
        result["assembly"] = std::move(comparison);
        const auto a = std::to_string(offset_a), b = std::to_string(offset_b);
        result["bindings"] =
            Json{{"anchor", "cppe_bench_anchor"}, {"baseline", a}, {"candidate", b}, {"verified", false}};
        const Strings command{path_text(binary), std::to_string(options.runs), std::to_string(options.warmup),
                              a, b};
        result["command"] = command;
        if (inputs(root) != before) {
            throw std::runtime_error("Project inputs changed during verification");
        }
        const auto observed = observe(command, root, {}, options.timeout);
        const auto message = trim(utf8_encode(utf8_decode(observed.err.substr(0, 2000), true)));
        result["execution"] =
            Json{{"returncode", observed.returncode ? Json(*observed.returncode) : Json(nullptr)},
                 {"failure", observed.failure ? Json(*observed.failure) : Json(nullptr)},
                 {"stderr", message},
                 {"detail", observed.detail}};
        if (file_hash(binary) != digest || inputs(root) != before || read_bytes(database) != raw) {
            throw std::runtime_error("Binary, compiler commands or project inputs changed during timing");
        }
        if (observed.failure || observed.returncode != 0 || !observed.err.empty()) {
            if (observed.returncode == 1 && !observed.failure) {
                failed();
            }
            result["error"] =
                observed.failure.value_or(message.empty() ? "Benchmark process failed" : message);
            return result;
        }
        result["benchmarks"] =
            measurements(observed.out, plan, options.runs, options.warmup, "binding " + a + " " + b);
        result["bindings"]["verified"] = true;
        result["status"] = "passed";
        result["ok"] = true;
        result["exit_code"] = 0;
    } catch (const std::exception& error) {
        result["error"] = error.what();
    }
    return result;
}
}
