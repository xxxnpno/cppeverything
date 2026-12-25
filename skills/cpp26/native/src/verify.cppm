export module cppe.verify;
import std;
import cppe.common;
import cppe.catalog;
import cppe.lint;
import cppe.probes;
import cppe.process;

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
    return saved == current;
}

auto verify(const Context& context, const fs::path& directory, std::string_view compiler = "g++",
            std::string_view build_type = "Debug", bool sanitize = false,
            const std::optional<fs::path>& build_directory = std::nullopt, double timeout = 300,
            const std::optional<Log>& log = std::nullopt) -> Json {
    const auto root = resolved(directory);
    if (!fs::is_directory(root)) {
        throw std::invalid_argument("Project directory does not exist: " + path_text(root));
    }
    if (build_type != "Debug" && build_type != "Release") {
        throw std::invalid_argument("Build type must be Debug or Release");
    }
    const auto suffix = lower(std::string(build_type)) + (sanitize ? "-sanitize" : "");
    const auto build = build_directory ? resolved(*build_directory) : root / "build" / suffix;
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
        write_json(build / "verification.json", report);
        return Json(std::move(report));
    };
    const auto policy = lint(root);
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
    write_json(build / "capabilities.json", probe);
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
    write_json(profile_path, profile);
    stage("build-profile", true, profile);
    const std::vector<std::pair<std::string, Strings>> commands{
        {"configure",
         {"cmake", "-S", path_text(root), "-B", path_text(build), "-G", "Ninja",
          "-DCMAKE_CXX_COMPILER=" + probe.at("compiler").get<std::string>(),
          "-DCMAKE_BUILD_TYPE=" + std::string(build_type), "-DCPPE_FEATURE_FLAGS=" + join(flags, ";"),
          "-DCPPE_SANITIZE=" + std::string(sanitize ? "ON" : "OFF")}},
        {"build", {"cmake", "--build", path_text(build), "--parallel", "2"}},
        {"test",
         {"ctest", "--test-dir", path_text(build), "--output-on-failure", "--no-tests=error",
          "--output-junit", path_text(build / "ctest.xml")}}};
    for (const auto& [name, command] : commands) {
        const auto step = run_process(command, root, timeout);
        stage(name, success(step), step);
        if (name == "test" && fs::is_regular_file(build / "ctest.xml")) {
            report["tests"] = junit_summary(read_bytes(build / "ctest.xml"));
        }
        if (!success(step)) {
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
