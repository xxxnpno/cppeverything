export module cppe.probes;
import std;
import cppe.common;
import cppe.catalog;
import cppe.process;

export namespace cppe {
auto success(const Json& process) -> bool {
    return process.at("returncode").get<std::int64_t>() == 0;
}
auto find_compiler(std::string_view value) -> std::string {
    const auto found = find_program(value, fs::current_path(), environment());
    if (!executable_file(found)) {
        throw std::invalid_argument("Compiler not found: " + std::string(value) +
                                    ". Pass --cxx /absolute/path/to/g++.");
    }
    return path_text(resolved(found));
}
auto artifact_fingerprint(const std::string& compiler, double timeout) -> Json {
    Json files{{"driver", compiler}};
    const std::array<std::pair<std::string_view, std::string_view>, 3> queries{
        {{"frontend", "-print-prog-name=cc1plus"},
         {"stdlib_archive", "-print-file-name=libstdc++.a"},
         {"stdlib_modules", "-print-file-name=libstdc++.modules.json"}}};
    for (const auto& [name, option] : queries) {
        const auto result = run_process({compiler, std::string(option)}, fs::current_path(), timeout);
        const auto path = path_from(trim(result.at("output").get<std::string>()));
        if (success(result) && fs::is_regular_file(path)) {
            files[name] = path_text(resolved(path));
        }
    }
    Json result = Json::object();
    for (const auto& [name, value] : files.items()) {
        const auto path = path_from(value.get<std::string>());
        result[name] = Json{{"path", path_text(path)}, {"sha256", file_hash(path)}};
    }
    return result;
}
struct ProbeProfile {
    fs::path directory;
    Json bootstrap;
};
auto compile_probe(const std::string& compiler, const fs::path& root, std::string_view name,
                   const Strings& flags, std::string_view source, const Strings& link_flags, double timeout,
                   std::map<Strings, ProbeProfile>& profiles) -> Json {
    if (!profiles.contains(flags)) {
        const auto folder = root / ("profile-" + decimal(static_cast<std::uint64_t>(profiles.size())));
        fs::create_directory(folder);
        const auto bootstrap = folder / "bootstrap.cpp";
        write_bytes(bootstrap, "import std;\nauto main() -> int {}\n");
        Strings command{compiler, "-std=c++26", "-fmodules"};
        command.insert(command.end(), flags.begin(), flags.end());
        const Strings tail{"--compile-std-module", "-c", path_text(bootstrap), "-o", "bootstrap.o"};
        command.insert(command.end(), tail.begin(), tail.end());
        profiles.emplace(flags, ProbeProfile{folder, run_process(std::move(command), folder, timeout)});
    }
    const auto& profile = profiles.at(flags);
    if (!success(profile.bootstrap)) {
        return {{"supported", false},
                {"flags", flags},
                {"stage", "std-module"},
                {"steps", Json::array({profile.bootstrap})}};
    }
    const auto source_path = profile.directory / (std::string(name) + ".cpp");
    const auto executable = profile.directory / (std::string(name) + (windows() ? ".exe" : ""));
    write_bytes(source_path, source);
    Strings command{compiler, "-std=c++26", "-fmodules"};
    command.insert(command.end(), flags.begin(), flags.end());
    command.push_back(path_text(source_path));
    command.insert(command.end(), link_flags.begin(), link_flags.end());
    command.push_back("-o");
    command.push_back(path_text(executable));
    auto compiled = run_process(std::move(command), profile.directory, timeout);
    Json steps = Json::array({compiled});
    if (success(compiled)) {
        steps.push_back(run_process({path_text(executable)}, profile.directory, std::min(timeout, 15.0)));
    }
    const bool supported = std::ranges::all_of(steps.as_array(), success);
    return {{"supported", supported},
            {"flags", flags},
            {"stage", steps.size() == 2 ? "run" : "compile-link"},
            {"steps", std::move(steps)}};
}
auto doctor(const Context& context, std::string_view requested_compiler, const Strings& required,
            double timeout = 180, bool full = true) -> Json {
    const auto recipes = catalog(context);
    const auto common_flags = feature_flags(recipes, required);
    const auto compiler = find_compiler(requested_compiler);
    const auto identity = run_process({compiler, "--version"}, fs::current_path(), timeout);
    const auto identity_text = identity.at("output").get<std::string>();
    if (!success(identity) || (identity_text.find("Free Software Foundation") == identity_text.npos &&
                               identity_text.find("GCC") == identity_text.npos)) {
        throw std::invalid_argument(
            "This release probes GCC/g++ only. Other compilers need their own module adapters.");
    }
    const auto version = run_process({compiler, "-dumpfullversion"}, fs::current_path(), timeout);
    const auto machine = run_process({compiler, "-dumpmachine"}, fs::current_path(), timeout);
    const auto library =
        run_process({compiler, "-print-file-name=libstdc++exp.a"}, fs::current_path(), timeout);
    Strings link_flags;
    if (fs::is_regular_file(path_from(trim(library.at("output").get<std::string>())))) {
        link_flags.push_back("-lstdc++exp");
    }
    Strings selected;
    if (full) {
        for (const auto& [name, recipe] : recipes.items()) {
            static_cast<void>(recipe);
            selected.push_back(name);
        }
    } else {
        selected = {"expected", "print"};
        selected.insert(selected.end(), required.begin(), required.end());
        selected = unique(std::move(selected));
    }
    Strings required_all{"modules", "expected", "print"};
    required_all.insert(required_all.end(), required.begin(), required.end());
    required_all = unique(std::move(required_all));
    Json report{{"schema_version", 1},
                {"timestamp_utc", timestamp()},
                {"compiler", compiler},
                {"identity", trim(identity_text.substr(0, identity_text.find('\n')))},
                {"version", trim(version.at("output").get<std::string>())},
                {"target", trim(machine.at("output").get<std::string>())},
                {"link_flags", link_flags},
                {"profile_flags", common_flags},
                {"artifacts", artifact_fingerprint(compiler, timeout)},
                {"scope", full ? "catalog" : "required"},
                {"required", required_all},
                {"features", Json::object()}};
    TemporaryDirectory temporary("cppe-probes-");
    const auto& root = temporary.path();
    std::map<Strings, ProbeProfile> profiles;
    auto base = compile_probe(compiler, root, "import_std", common_flags,
                              "import std;\nauto main() -> int { std::vector<int> v{1}; return v[0] - 1; }\n",
                              link_flags, timeout, profiles);
    report["features"]["import_std"] = base;
    if (base.at("supported").get<bool>()) {
        const auto& folder = profiles.at(common_flags).directory;
        write_bytes(folder / "sample.cppm", "export module cppe_probe;\nimport std;\nexport auto answer() -> "
                                            "int { return std::vector<int>{42}[0]; }\n");
        Strings command{compiler, "-std=c++26", "-fmodules"};
        command.insert(command.end(), common_flags.begin(), common_flags.end());
        const Strings tail{"-c", "sample.cppm", "-o", "sample.o"};
        command.insert(command.end(), tail.begin(), tail.end());
        auto step = run_process(std::move(command), folder, timeout);
        Json steps = Json::array({step});
        write_bytes(folder / "consumer.cpp",
                    "import cppe_probe;\nauto main() -> int { return answer() == 42 ? 0 : 1; }\n");
        if (success(step)) {
            const auto executable = folder / (windows() ? "consumer.exe" : "consumer");
            command = {compiler, "-std=c++26", "-fmodules"};
            command.insert(command.end(), common_flags.begin(), common_flags.end());
            command.push_back("consumer.cpp");
            command.push_back("sample.o");
            command.insert(command.end(), link_flags.begin(), link_flags.end());
            command.push_back("-o");
            command.push_back(path_text(executable));
            step = run_process(std::move(command), folder, timeout);
            steps.push_back(step);
            if (success(step)) {
                steps.push_back(run_process({path_text(executable)}, folder, std::min(timeout, 15.0)));
            }
        }
        report["features"]["modules"] =
            Json{{"supported", steps.size() == 3 && std::ranges::all_of(steps.as_array(), success)},
                 {"steps", std::move(steps)},
                 {"flags", Json::array()}};
        for (const auto& name : selected) {
            auto flags = common_flags;
            const auto extra = recipes.at(name).at("flags").get<Strings>();
            flags.insert(flags.end(), extra.begin(), extra.end());
            flags = unique(std::move(flags), true);
            const auto source = read_text(context.skill / "assets/probes" /
                                          path_from(recipes.at(name).at("recipe").get<std::string>()));
            auto result = compile_probe(compiler, root, name, flags, source, link_flags, timeout, profiles);
            result["recipe_sha256"] = sha256(source);
            result["source_url"] = recipes.at(name).at("source_url");
            report["features"][name] = std::move(result);
        }
    } else {
        selected.insert(selected.begin(), "modules");
        for (const auto& name : selected) {
            report["features"][name] = Json{{"supported", false},
                                            {"stage", "blocked-by-import-std"},
                                            {"steps", Json::array()},
                                            {"flags", Json::array()}};
        }
    }
    report["ok"] = std::ranges::all_of(required_all, [&](const auto& name) -> bool {
        return report.at("features").at(name).at("supported").template get<bool>();
    });
    std::size_t count{};
    for (const auto& [name, feature] : report.at("features").items()) {
        static_cast<void>(name);
        count += feature.at("supported").get<bool>();
    }
    report["capability_count"] = count;
    return report;
}
auto version_numbers(std::string_view version) -> std::array<unsigned, 3> {
    std::array<unsigned, 3> result{};
    std::size_t index{}, component{};
    while (index < version.size() && component < result.size()) {
        if (version[index] < '0' || version[index] > '9') {
            ++index;
            continue;
        }
        const auto start = index;
        while (index < version.size() && version[index] >= '0' && version[index] <= '9') {
            ++index;
        }
        const auto parsed =
            std::from_chars(version.data() + start, version.data() + index, result[component++]);
        if (parsed.ec != std::errc{}) {
            throw std::invalid_argument("Invalid compiler version");
        }
    }
    return result;
}
auto rank_compilers(Json reports) -> Json {
    std::ranges::stable_sort(reports.as_array(), [](const auto& left, const auto& right) -> bool {
        const auto key = [](const Json& report) -> auto {
            return std::tuple{report.at("ok").get<bool>(), report.at("capability_count").get<std::size_t>(),
                              version_numbers(report.at("version").get<std::string>())};
        };
        return key(left) > key(right);
    });
    return reports;
}
}
