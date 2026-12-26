export module cppe.verify;
import std;
import cppe.common;
import cppe.catalog;
import cppe.lint;
import cppe.probes;
import cppe.reports;
import cppe.process;

namespace cppe {
// Ninja checks timestamps. Only reuse previous outputs when the last successful
// verification also describes the current sources and measured artifacts.
auto benchmark_files(const fs::path& build) -> Json {
    const auto binary = build / (windows() ? "cppe_bench.exe" : "cppe_bench");
    // A partial build can replace objects or an archive without relinking the
    // benchmark. Compare the last post-build log at entry, before reconfigure.
    Json files{{"benchmark_sha256", file_hash(binary)},
               {"ninja_log_sha256", file_hash(build / ".ninja_log")},
               {"compile_commands_sha256", file_hash(build / "compile_commands.json")}};
    if (const auto map = build / "cppe-sweep.map"; fs::is_regular_file(map)) {
        files["link_map_sha256"] = file_hash(map);
    }
    return files;
}

auto reusable_build(const fs::path& build, const std::string& digest, bool benchmark) -> bool {
    try {
        const auto previous = read_json(build / "verification.json");
        return previous.value("ok", false) && previous.value("inputs_sha256", "") == digest &&
               (!benchmark || previous.at("artifacts") == benchmark_files(build));
    } catch (const std::exception&) {
        // An older, missing or incomplete record cannot vouch for the outputs.
        return false;
    }
}

auto test_evidence(const Json& summary, bool benchmark) -> std::string {
    const auto tests = summary.at("tests").get<std::uint64_t>();
    const auto skipped = summary.at("skipped").get<std::uint64_t>();
    const auto disabled = summary.at("disabled").get<std::uint64_t>();
    if (disabled >= tests || skipped >= tests - disabled) {
        return "CTest ran no active tests";
    }
    if (summary.at("failures").get<std::uint64_t>() || summary.at("errors").get<std::uint64_t>()) {
        return "CTest reported failures or errors";
    }
    if (benchmark && (skipped || disabled || summary.at("required_passes").get<int>() != 1)) {
        return "Timing requires one passing kernel_contract and no skipped or disabled tests";
    }
    return {};
}
}

export namespace cppe {
using Log = std::function_ref<void(std::string_view)>;
auto same_profile(Json saved, const Json& current) -> bool {
    // The original native probe kept the CR from the first line of g++ --version on Windows.
    // Ignore exactly that terminator. All paths, flags and hashed artifacts must still match.
    if (const auto identity = saved.find("identity"); identity && identity->is_string()) {
        auto text = identity->get<std::string>();
        if (text.ends_with('\r')) {
            text.pop_back();
            saved["identity"] = std::move(text);
        }
    }
    if (const auto source = saved.find("source"); source && source->is_string()) {
        const auto location = current.find("source");
        if (location && location->is_string() &&
            same_directory(path_from(source->get<std::string>()), path_from(location->get<std::string>()))) {
            saved["source"] = *location;
        }
    }
    return saved == current;
}

auto verify(const Context& context, const fs::path& directory, std::string_view compiler = "g++",
            std::string_view build_type = "Debug", bool sanitize = false,
            const std::optional<fs::path>& build_directory = std::nullopt, double timeout = 300,
            const std::optional<Log>& log = std::nullopt, const Json* benchmark_inputs = nullptr,
            const TemporaryDirectory* scratch = nullptr) -> Json {
    const auto root = resolved(directory);
    if (!fs::is_directory(root)) {
        throw std::invalid_argument("Project directory does not exist: " + path_text(root));
    }
    if (build_type != "Debug" && build_type != "Release") {
        throw std::invalid_argument("Build type must be Debug or Release");
    }
    const auto build = build_folder(root, build_type, sanitize, build_directory);
    if (benchmark_inputs) {
        // A benchmark snapshots every file in these directories. Writing
        // even one generated file there would invalidate that snapshot.
        auto parent = build;
        while (parent.has_relative_path() && !fs::exists(parent)) {
            parent = parent.parent_path();
        }
        for (const auto name : {"src", "tests"}) {
            if (SourceTree(root / name).contains(parent)) {
                throw std::invalid_argument("Choose a build directory outside the benchmark inputs: " +
                                            path_text(root / name));
            }
        }
    }
    BuildReports files(root, build, scratch);
    Json report{{"schema_version", 1},
                {"kind", "verification"},
                {"project", path_text(root)},
                {"timestamp_utc", timestamp()},
                {"build_dir", path_text(build)},
                {"build_type", build_type},
                {"sanitize", sanitize},
                {"ok", false},
                {"exit_code", 1},
                {"stages", Json::array()},
                {"capabilities", nullptr}};
    const auto started = std::chrono::steady_clock::now();
    const Strings names{"source-policy", "capabilities", "build-profile", "configure", "build", "test"};
    const auto stage = [&](std::string_view name, bool ok, Json details) -> void {
        if (log) {
            (*log)(std::string(name) + ": " + (ok ? "PASS" : "FAIL"));
            if (!ok) {
                if (const auto error = details.find("error")) {
                    (*log)(error->get<std::string>());
                } else if (const auto findings = details.find("findings"); findings && !findings->empty()) {
                    const auto& item = findings->as_array().front();
                    (*log)(item.at("path").get<std::string>() + ":" + item.at("line").dump() + " " +
                           item.at("rule").get<std::string>() + " " + item.at("message").get<std::string>());
                } else if (name == "source-policy") {
                    (*log)("No C++ sources found in the configured scan roots.");
                }
            }
            if (const auto output = details.find("output");
                output && output->is_string() && !output->empty()) {
                (*log)(output->get<std::string>());
            }
        }
        report["stages"].push_back(
            Json{{"name", name}, {"status", ok ? "passed" : "failed"}, {"details", std::move(details)}});
    };
    const auto finish = [&]() -> Json {
        for (const auto& name : names) {
            if (!std::ranges::any_of(report.at("stages").as_array(), [&](const auto& entry) -> bool {
                    return entry.at("name").template get<std::string>() == name;
                })) {
                report["stages"].push_back(
                    Json{{"name", name}, {"status", "skipped"}, {"details", Json::object()}});
            }
        }
        report["seconds"] = std::round(seconds_since(started) * 1000) / 1000;
        files.save(report);
        return Json(std::move(report));
    };
    Json stamps = benchmark_inputs ? *benchmark_inputs : Json::object();
    const SourceTree sources(root);
    for (const auto name : {"cppe.toml", "CMakeLists.txt", "benchmark.cmake", "cmake/native.cmake"}) {
        if (fs::is_regular_file(root / name) && !stamps.contains(name)) {
            stamps[name] = file_hash(root / name, &sources);
        }
    }
    const auto policy = lint(root, &stamps, &build);
    const auto digest = sha256(stamps.dump());
    report["inputs_sha256"] = digest;
    // Decide reuse before recording any new compiler or test results.
    const bool existing = fs::exists(build / "build.ninja") || fs::exists(build / ".ninja_log") ||
                          fs::exists(build / "CMakeFiles") || fs::exists(build / "CMakeCache.txt");
    const bool clean = existing && !reusable_build(build, digest, benchmark_inputs != nullptr);
    const bool policy_ok = policy.at("ok").get<bool>() && policy.at("findings").empty();
    stage("source-policy", policy_ok, policy);
    if (!policy_ok) {
        return finish();
    }
    const auto toolchain = config(root).value("toolchain", Json::object());
    const auto required_values = toolchain.value("required_features", Json::array());
    if (!toolchain.is_object() || !required_values.is_array() ||
        !std::ranges::all_of(required_values.as_array(),
                             [](const auto& value) -> bool { return value.is_string(); })) {
        throw std::invalid_argument(
            "toolchain.required_features must contain known feature names; see features");
    }
    const auto required = required_values.get<Strings>();
    static_cast<void>(feature_flags(catalog(context), required));
    Json probe;
    try {
        probe = doctor(context, compiler, required, timeout, false);
    } catch (const std::exception& error) {
        stage("capabilities", false, Json{{"error", error.what()}});
        report["exit_code"] = 2;
        return finish();
    }
    report["capabilities"] = probe;
    stage("capabilities", probe.at("ok").get<bool>(),
          Json{{"required", probe.at("required")}, {"scope", probe.at("scope")}});
    files.publish(report, "capabilities.json", probe.dump(2) + "\n");
    if (!probe.at("ok").get<bool>()) {
        return finish();
    }
    const auto flags = probe.at("profile_flags").get<Strings>();
    Json profile = Json::object();
    for (const auto key : {"compiler", "identity", "version", "target", "artifacts"}) {
        profile[key] = probe.at(key);
    }
    profile["flags"] = flags;
    profile["sanitize"] = sanitize;
    profile["build_type"] = build_type;
    profile["source"] = path_text(root);
    const auto profile_path = build / "cppe-profile.json";
    if (fs::exists(profile_path) && !same_profile(read_json(profile_path), profile)) {
        stage("build-profile", false,
              Json{{"error", "Compiler/flags/artifacts changed. Choose a fresh --build-dir."}});
        return finish();
    }
    files.publish(report, "cppe-profile.json", profile.dump(2) + "\n");
    stage("build-profile", true, profile);
    report["clean_first"] = clean;
    // In a reusable tree leave an unsuccessful record if this process stops during the build.
    files.checkpoint(report);
    Strings build_command{"cmake", "--build", path_text(build), "--parallel", "2"};
    if (clean) {
        build_command.push_back("--clean-first");
    }
    const TemporaryDirectory test_output("cppe-junit-");
    const auto xml = test_output.path() / "ctest.xml";
    const std::vector<std::pair<std::string, Strings>> commands{
        {"configure",
         {"cmake", "-S", path_text(root), "-B", path_text(build), "-G", "Ninja",
          "-DCMAKE_CXX_COMPILER=" + probe.at("compiler").get<std::string>(),
          "-DCMAKE_BUILD_TYPE=" + std::string(build_type), "-DCPPE_FEATURE_FLAGS=" + join(flags, ";"),
          "-DCPPE_SANITIZE=" + std::string(sanitize ? "ON" : "OFF")}},
        {"build", std::move(build_command)},
        {"test",
         {"ctest", "--test-dir", path_text(build), "--output-on-failure", "--no-tests=error",
          "--output-junit", path_text(xml)}}};
    for (const auto& [name, command] : commands) {
        auto step = run_process(command, root, timeout);
        bool passed = success(step);
        try {
            if (passed && name == "build" && benchmark_inputs) {
                report["artifacts"] = benchmark_files(build);
            }
            if (name == "test") {
                if (fs::is_regular_file(xml)) {
                    const auto bytes = read_bytes(xml);
                    report["tests"] = junit_summary(bytes, benchmark_inputs ? "kernel_contract" : nullptr);
                    files.publish(report, "ctest.xml", bytes);
                    if (passed) {
                        const auto reason = test_evidence(report.at("tests"), benchmark_inputs != nullptr);
                        if (!reason.empty()) {
                            throw std::runtime_error(reason);
                        }
                    }
                } else if (passed) {
                    throw std::runtime_error("Missing CTest results for this run");
                }
                if (passed && benchmark_inputs && report.at("artifacts") != benchmark_files(build)) {
                    throw std::runtime_error("Benchmark or compiler commands changed during CTest");
                }
                if (passed) {
                    for (const auto& [path, hash] : stamps.items()) {
                        if (file_hash(root / path_from(path), &sources) != hash.get<std::string>()) {
                            throw std::runtime_error("Input changed during verification: " + path);
                        }
                    }
                }
            }
        } catch (const std::exception& error) {
            step["error"] = error.what();
            passed = false;
        }
        stage(name, passed, step);
        if (!passed) {
            if (step.value("launch_error", false)) {
                report["exit_code"] = 2;
            }
            return finish();
        }
    }
    report["ok"] = true;
    report["exit_code"] = 0;
    return finish();
}
}
