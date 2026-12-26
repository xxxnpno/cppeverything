export module cppe.benchmark;
import std;
import cppe.common;
import cppe.verify;
import cppe.metrics;
import cppe.assembly;
import cppe.linkage;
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
    const SourceTree tree(root);
    std::vector<fs::path> paths;
    for (const auto name : {"workload.txt", "cppe.toml", "CMakeLists.txt", "benchmark.cmake"}) {
        paths.push_back(root / name);
    }
    for (const auto name : {"src", "tests"}) {
        if (!tree.contains(root / name)) {
            throw std::invalid_argument("Benchmark inputs must stay inside the project");
        }
        for (const auto& entry : fs::recursive_directory_iterator(root / name)) {
            const auto kind = entry_kind(entry);
            if (kind == EntryKind::skip) {
                throw std::invalid_argument("Expected a self-contained benchmark input: " +
                                            path_text(entry.path()));
            }
            if (kind == EntryKind::file) {
                paths.push_back(entry.path());
            }
        }
    }
    std::ranges::sort(paths);
    Json result = Json::object();
    for (const auto& path : paths) {
        result[path_text(path.lexically_relative(root))] = file_hash(path, &tree);
    }
    return result;
}

auto diagnostic(const Json& stage) -> std::string {
    const auto& details = stage.at("details");
    if (details.contains("error")) {
        return details.at("error").get<std::string>();
    }
    if (details.value("launch_error", false)) {
        return details.at("output").get<std::string>();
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

// Read the compilation database as data. Split before interpreting switches so
// a quoted "-O0" counts, but a directory or macro containing " -O0 " does not.
auto command_words(std::string_view command, bool win32) -> Strings {
    Strings words;
    std::string word;
    char quote{};
    bool started{};
    const auto finish = [&] {
        if (started) {
            words.push_back(std::move(word));
            word.clear();
            started = false;
        }
    };
    for (std::size_t index{}; index < command.size(); ++index) {
        const auto ch = command[index];
        if (!quote && std::string_view(" \t\r\n").contains(ch)) {
            finish();
            continue;
        }
        started = true;
        if (ch == '\\' && quote != '\'') {
            if (win32) {
                const auto begin = index;
                while (index + 1 < command.size() && command[index + 1] == '\\') {
                    ++index;
                }
                const auto count = index - begin + 1;
                if (index + 1 < command.size() && command[index + 1] == '"') {
                    word.append(count / 2, '\\');
                    if (count % 2) {
                        word.push_back(command[++index]);
                    }
                } else {
                    word.append(count, '\\');
                }
            } else {
                if (index + 1 == command.size()) {
                    throw std::invalid_argument("Incomplete escape in compiler command");
                }
                const auto next = command[index + 1];
                if (quote && !std::string_view("\\\"$`\n").contains(next)) {
                    word.push_back(ch);
                } else {
                    ++index;
                    if (next != '\n') {
                        word.push_back(next);
                    }
                }
            }
        } else if (quote && ch == quote) {
            quote = 0;
        } else if (!quote && (ch == '"' || (!win32 && ch == '\''))) {
            quote = ch;
        } else {
            word.push_back(ch);
        }
    }
    if (quote) {
        throw std::invalid_argument("Unclosed quote in compiler command");
    }
    finish();
    return words;
}

// GCC records the spelling supplied by CMake. Normalize the driver aliases
// relevant to timing before interpreting the last effective option.
auto gcc_switch(const std::string& word) -> std::string {
    constexpr std::string_view optimize = "--optimize=", machine = "--machine=";
    if (word == "-O" || word == "--optimize") {
        return "-O1";
    }
    if (word.starts_with(optimize)) {
        return "-O" + word.substr(optimize.size());
    }
    if (word.starts_with(machine) || word.starts_with("--machine-")) {
        return "-m" + word.substr(machine.size());
    }
    if (word == "--profile") {
        return "-p";
    }
    if (word == "--coverage") {
        return "-coverage";
    }
    if (word.starts_with("--")) {
        const auto name = std::string_view(word).substr(2);
        if (name == "lto" || name.starts_with("lto=") || name == "no-lto" || name == "unroll-loops" ||
            name == "no-unroll-loops" || name.starts_with("sanitize") || name.starts_with("profile-") ||
            name.starts_with("instrument-functions") || name.ends_with("-coverage")) {
            return "-f" + word.substr(2);
        }
    }
    return word;
}

auto build_flags(const Json& row) -> Strings {
    const auto words = row.contains("arguments")
                           ? row.at("arguments").get<Strings>()
                           : command_words(row.at("command").get<std::string>(), windows());
    if (words.empty()) {
        throw std::invalid_argument("Empty compiler command");
    }
    Strings flags;
    bool operand{};
    for (std::size_t index = 1; index < words.size(); ++index) {
        const auto& word = words[index];
        if (word.starts_with('@')) {
            throw std::invalid_argument("Cannot verify flags hidden in a compiler response file");
        }
        if (!operand && word.starts_with('-')) {
            if (word == "--machine") {
                if (++index == words.size() || words[index].starts_with('@')) {
                    throw std::invalid_argument("Missing explicit --machine compiler argument");
                }
                flags.push_back("-m" + words[index]);
                continue;
            }
            constexpr std::string_view takes_value[]{"-o",      "-x",       "-D",       "-U",       "-I",
                                                     "-iquote", "-isystem", "-include", "-imacros", "-MT",
                                                     "-MF",     "-MQ",      "-isysroot"};
            operand = std::ranges::contains(takes_value, std::string_view(word));
            flags.push_back(gcc_switch(word));
        } else {
            operand = false;
        }
    }
    return flags;
}

auto validate_commands(const Json& commands, const Options& options, const fs::path& root)
    -> std::optional<fs::path> {
    if (commands.as_array().empty()) {
        throw std::invalid_argument("Empty compilation database");
    }
    bool saw_driver{};
    std::optional<fs::path> source_object;
    for (const auto& row : commands.as_array()) {
        const auto directory = path_from(row.at("directory").get<std::string>());
        const auto file = directory / path_from(row.at("file").get<std::string>());
        const auto flags = build_flags(row);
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
            if (flag.starts_with("-fsanitize=") || flag.starts_with("-fsanitize-coverage=") ||
                flag == "-pg" || flag == "-p" || flag.starts_with("-fprofile-generate") ||
                flag == "-coverage" || flag == "-fprofile-arcs" || flag == "-fprofile-values" ||
                flag == "-fcondition-coverage" || flag == "-fpath-coverage" || flag == "-ftest-coverage" ||
                flag == "-finstrument-functions" || flag == "-finstrument-functions-once") {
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
            if (source_object) {
                throw std::invalid_argument(
                    "Multiple objects for the requested source. Select a unique unit.");
            }
            source_object = directory / path_from(row.at("output").get<std::string>());
        }
    }
    if (!saw_driver || (!options.source.empty() && !source_object)) {
        throw std::invalid_argument("The requested source or measurement driver was not compiled");
    }
    return source_object;
}

auto source_evidence(const fs::path& object, const Options& options, const Json& linked,
                     const fs::path& build, const Json& artifacts) -> Json {
    const auto name = linked.at("symbol").get<std::string>();
    const assembly::Artifact unit(object, options.objdump, options.timeout);
    const auto found = unit.list(name);
    const auto count = std::ranges::count_if(found.at("symbols").as_array(), [&](const Json& symbol) {
        return symbol.at("name").get<std::string>() == name;
    });
    if (count != 1) {
        throw std::invalid_argument("--source must define the measured candidate: " + name);
    }
    auto evidence = linked_definition(build, object, found.at("artifact"), artifacts, name, options.timeout);
    evidence["source"] = path_text(options.source);
    evidence["symbol"] = name;
    evidence["object"] = found.at("artifact");
    return evidence;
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

auto prepare(const Context& context, const fs::path& project, const Options& options,
             const TemporaryDirectory* scratch = nullptr) -> Json {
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
                {"processor", processor_description()},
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
    result["verification"] = verify(context, root, options.compiler, "Release", false, options.build,
                                    options.timeout, std::nullopt, &before, scratch);
    const auto& proof = result.at("verification");
    if (!proof.at("ok").get<bool>()) {
        for (const auto& stage : proof.at("stages").as_array()) {
            if (stage.at("status").get<std::string>() != "failed") {
                continue;
            }
            const auto name = stage.at("name").get<std::string>();
            const auto detail = diagnostic(stage);
            if (proof.at("exit_code").get<int>() != 2 &&
                (name == "test" || name == "source-policy" || name == "build")) {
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
        const auto object = validate_commands(result.at("compile_commands"), options, root);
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
        const auto& artifacts = result.at("verification").at("artifacts");
        if (object) {
            result["source_evidence"] =
                source_evidence(*object, options, comparison.at("candidate"), build, artifacts);
        }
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
        result["status"] = "ready";
    } catch (const std::exception& error) {
        result["error"] = error.what();
    }
    return result;
}

auto check_inputs(const Json& result, const fs::path& root, const fs::path& binary) -> void {
    const auto& artifacts = result.at("verification").at("artifacts");
    if (file_hash(binary) != artifacts.at("benchmark_sha256").get<std::string>() ||
        file_hash(binary.parent_path() / "compile_commands.json") !=
            artifacts.at("compile_commands_sha256").get<std::string>() ||
        (artifacts.contains("link_map_sha256") && file_hash(binary.parent_path() / "cppe-sweep.map") !=
                                                      artifacts.at("link_map_sha256").get<std::string>()) ||
        inputs(root) != result.at("inputs")) {
        throw std::runtime_error(
            "Binary, compiler commands, link map or project inputs changed since verification");
    }
}

// One process per round. Keep the executable checked by CTest and recheck
// its identity before and after each run, even if some other trial failed.
auto measure(Json& result, const fs::path& root, const Options& options) -> void {
    result["ok"] = false;
    result["exit_code"] = 2;
    result["status"] = "blocked";
    result["bindings"]["verified"] = false;
    result["benchmarks"] = Json::array();
    result.erase("execution");
    try {
        const auto command = result.at("command").get<Strings>();
        const auto binary = path_from(command.front());
        check_inputs(result, root, binary);
        const auto plan = read_plan(root / "workload.txt");
        const auto observed = observe(command, root, {}, options.timeout);
        const auto message = trim(utf8_encode(utf8_decode(observed.err.substr(0, 2000), true)));
        result["execution"] =
            Json{{"returncode", observed.returncode ? Json(*observed.returncode) : Json(nullptr)},
                 {"failure", observed.failure ? Json(*observed.failure) : Json(nullptr)},
                 {"stderr", message},
                 {"detail", observed.detail}};
        check_inputs(result, root, binary);
        if (observed.failure || observed.returncode != 0 || !observed.err.empty()) {
            if (observed.returncode == 1 && !observed.failure) {
                result["exit_code"] = 1;
                result["status"] = "failed";
            }
            result["error"] =
                observed.failure.value_or(message.empty() ? "Benchmark process failed" : message);
            return;
        }
        const auto& bindings = result.at("bindings");
        const auto signature = "binding " + bindings.at("baseline").get<std::string>() + " " +
                               bindings.at("candidate").get<std::string>();
        result["benchmarks"] = measurements(observed.out, plan, options.runs, options.warmup, signature);
        result["bindings"]["verified"] = true;
        result["status"] = "passed";
        result["ok"] = true;
        result["exit_code"] = 0;
    } catch (const std::exception& error) {
        result["error"] = error.what();
    }
}

auto run(const Context& context, const fs::path& project, const Options& options) -> Json {
    auto result = prepare(context, project, options);
    if (result.at("status").get<std::string>() == "ready") {
        measure(result, resolved(project), options);
    }
    return result;
}
}
