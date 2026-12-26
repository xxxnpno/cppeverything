export module cppe.scaffold;
import std;
import cppe.common;
import cppe.catalog;

export namespace cppe {
auto copy_tree(const fs::path& source, const fs::path& destination) -> void {
    const SourceTree tree(source);
    constexpr std::array<std::string_view, 5> excluded{"__pycache__", "build", "gcm.cache", ".git", ".venv"};
    for (auto iterator = fs::recursive_directory_iterator(source);
         iterator != fs::recursive_directory_iterator{}; ++iterator) {
        const auto& entry = *iterator;
        const auto name = path_text(entry.path().filename());
        if (std::ranges::contains(excluded, name)) {
            iterator.disable_recursion_pending();
            continue;
        }
        const auto kind = entry_kind(entry);
        if (kind == EntryKind::directory) {
            continue;
        }
        iterator.disable_recursion_pending();
        if (kind == EntryKind::file && entry.path().extension() != ".pyc") {
            write_bytes(destination / entry.path().lexically_relative(source), tree.require(entry.path()));
        }
    }
}
auto install_skill(const Context& context, const fs::path& project, std::string_view agent) -> fs::path {
    const auto root = resolved(project);
    if (!fs::is_directory(root)) {
        throw std::invalid_argument("Project directory does not exist: " + path_text(root));
    }
    if (agent != "codex" && agent != "claude" && agent != "portable") {
        throw std::invalid_argument("Agent must be codex, claude or portable");
    }
    const auto target = root / (agent == "claude" ? ".claude/skills/cpp26" : ".agents/skills/cpp26");
    if (fs::exists(target) || fs::is_symlink(target)) {
        throw std::invalid_argument(
            "Skill already exists; inspect/remove it explicitly before reinstalling: " + path_text(target));
    }
    if (SourceTree(context.skill).contains(root)) {
        throw std::invalid_argument("Cannot install a skill into its own distribution tree");
    }
    if (!within(target, root)) {
        throw std::invalid_argument("Skill destination resolves outside the selected project");
    }
    fs::create_directories(target);
    copy_tree(context.skill, target);
    return target;
}
auto init_project(const Context& context, const fs::path& destination, std::string_view name,
                  const Strings& required, std::string_view implementation = "total") -> void {
    const bool valid_name = !name.empty() && name.size() <= 48 && name.front() >= 'a' &&
                            name.front() <= 'z' && std::ranges::all_of(name, [](char character) -> bool {
                                return (character >= 'a' && character <= 'z') ||
                                       (character >= '0' && character <= '9') || character == '_';
                            });
    if (!valid_name) {
        throw std::invalid_argument("Name must start with a lowercase letter and contain only a-z, 0-9 and "
                                    "underscores (48 characters max).");
    }
    const auto recipes = catalog(context);
    const auto flags = feature_flags(recipes, required);
    const auto root = resolved(destination);
    if (fs::exists(root) && (!fs::is_directory(root) || !fs::is_empty(root))) {
        throw std::invalid_argument("Destination must be empty; no files were changed: " + path_text(root));
    }
    const auto starter = context.skill / "assets/starter";
    const SourceTree tree(context.skill);
    if (!tree.contains(starter)) {
        throw std::invalid_argument("Starter resolves outside the skill");
    }
    std::map<fs::path, std::string> content;
    for (const auto& file : fs::recursive_directory_iterator(starter)) {
        const auto kind = entry_kind(file);
        if (kind == EntryKind::skip) {
            throw std::invalid_argument("Unexpected link or special file in the starter");
        }
        if (kind == EntryKind::file) {
            content[file.path().lexically_relative(starter)] =
                replace_all(normalize_text(tree.require(file.path())), "cppe_demo", name);
        }
    }
    // Alternate scaffolds provide their own interface, body, driver and behavior tests.
    // Keep the feature tests separate so changing the example cannot suppress them.
    if (implementation != "total") {
        for (const auto path : {"src/total.cpp", "src/total.cppm", "src/main.cpp", "tests/total_test.cpp"}) {
            content.erase(path);
        }
        auto& cmake = content.at("CMakeLists.txt");
        auto lines = split(cmake, '\n');
        std::erase_if(lines, [](std::string_view line) {
            return line.starts_with("add_test(NAME cli_smoke ") ||
                   line.starts_with("set_tests_properties(cli_smoke ") ||
                   line.starts_with("add_test(NAME cli_bad_input ") ||
                   line.starts_with("set_tests_properties(cli_bad_input ");
        });
        cmake = replace_all(join(lines, "\n"), "total", implementation);
    }
    auto feature_list = std::string("[");
    for (std::size_t index{}; index < required.size(); ++index) {
        if (index) {
            feature_list += ", ";
        }
        feature_list += Json(required[index]).dump();
    }
    feature_list += ']';
    content["cppe.toml"] =
        replace_all(content.at("cppe.toml"), "required_features = []", "required_features = " + feature_list);
    std::string tests;
    for (const auto& feature : unique(required, true)) {
        content[fs::path("tests/features") / (feature + ".cpp")] = read_text(
            context.skill / "assets/probes" / path_from(recipes.at(feature).at("recipe").get<std::string>()));
        const auto target = std::string(name) + "_feature_" + feature;
        tests += "add_executable(" + target + " tests/features/" + feature + ".cpp)\ntarget_link_libraries(" +
                 target + " PRIVATE " + std::string(name) + "_core)\nadd_test(NAME feature_" + feature +
                 " COMMAND " + target + ")\n";
        if (feature == "contracts") {
            const auto ignored = target + "_ignored";
            tests += "add_executable(" + ignored + " tests/features/contracts.cpp)\ntarget_link_libraries(" +
                     ignored + " PRIVATE " + std::string(name) + "_core)\ntarget_compile_options(" + ignored +
                     " PRIVATE -fcontract-evaluation-semantic=ignore)\nadd_test(NAME "
                     "feature_contracts_ignored COMMAND " +
                     ignored + ")\n";
        }
    }
    if (!tests.empty()) {
        tests.pop_back();
    }
    content["CMakeLists.txt"] =
        replace_all(content.at("CMakeLists.txt"), "# CPPE_FEATURE_TESTS",
                    tests.empty() ? "# No additional required feature tests." : tests);
    auto presets = parse_json(content.at("CMakePresets.json"));
    presets["configurePresets"][std::size_t{0}]["cacheVariables"]["CPPE_FEATURE_FLAGS"] = join(flags, ";");
    content["CMakePresets.json"] = presets.dump(2) + '\n';
    fs::create_directories(root);
    for (const auto& [path, text] : content) {
        write_bytes(root / path, text);
    }
}
}
