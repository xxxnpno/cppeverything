export module cppe.evaluation;
import std;
import cppe.common;
import cppe.scaffold;
import cppe.process;
import cppe.lint;
import cppe.verify;

export namespace cppe {
struct Task {
    std::string id;
    std::string unit;
    Strings features;
};

auto tasks() -> std::array<Task, 3> {
    return {{{"checked_total", "total", {}},
             {"bounded_queue", "queue", {"inplace_vector"}},
             {"ranked_selection", "selection", {"function_ref", "optional_reference", "deleted_reason"}}}};
}
auto select_task(std::string_view id) -> Task {
    for (const auto& task : tasks()) {
        if (task.id == id) {
            return task;
        }
    }
    throw std::invalid_argument("Unknown evaluation task: " + std::string(id));
}

// The three fixed interfaces use ordinary strings and identifiers. Keep literal
// content and operator spellings, ignoring comments, a UTF-8 BOM and spacing.
auto interface_tokens(std::string_view source) -> Strings {
    const auto text = sanitize_source(source, true).code;
    Strings tokens;
    for (std::size_t offset{}; offset < text.size();) {
        const auto start = offset;
        const auto first = text[offset++];
        if (std::string_view(" \t\r\n\v\f").contains(first)) {
            continue;
        }
        if (word_byte(first)) {
            while (offset < text.size() && word_byte(text[offset])) {
                ++offset;
            }
        } else if (first == '"' || first == '\'') {
            while (offset < text.size()) {
                const auto next = text[offset++];
                if (next == first) {
                    break;
                }
                if (next == '\\' && offset < text.size()) {
                    ++offset;
                }
            }
        } else if (offset < text.size()) {
            const auto pair = std::string_view(text).substr(start, 2);
            if (pair == "->" || pair == "::" || pair == "&&" || pair == "==" || pair == "<=" ||
                pair == ">=") {
                ++offset;
            }
        }
        tokens.push_back(text.substr(start, offset - start));
    }
    return tokens;
}
}

namespace cppe {
auto task_assets(const Context& context, const Task& task) -> fs::path {
    return context.skill / "assets/evaluations" / task.id;
}

auto task_layout(const Context& context, const fs::path& root, const Task& task, bool grading) -> void {
    init_project(context, root, "candidate", task.features, task.unit);
    if (task.unit == "total") {
        return;
    }
    const auto source = task_assets(context, task);
    const auto tests = (!grading && task.id == "ranked_selection") ? "smoke.cpp" : "grader.cpp";
    write_bytes(root / "src" / (task.unit + ".cppm"), read_text(source / "interface.cppm"));
    write_bytes(root / "src/main.cpp", read_text(source / "main.cpp"));
    write_bytes(root / "tests" / (task.unit + "_test.cpp"), read_text(source / tests));
}

export auto prepare(const Context& context, const Task& task, const fs::path& destination,
                    std::string_view agent) -> Json {
    const auto root = resolved(destination);
    task_layout(context, root, task, false);
    const auto source = task_assets(context, task);
    write_bytes(root / "TASK.md", read_text(source / "TASK.md"));
    write_bytes(root / "src" / (task.unit + ".cpp"), read_text(source / "initial.cpp"));
    write_bytes(root / "AGENTS.md",
                "Read TASK.md and implement the requested behavior. Preserve unrelated files.\n");
    write_bytes(root / "README.md",
                "# " + task.id +
                    " evaluation workspace\n\n"
                    "Read TASK.md, preserve the module interface and complete the implementation. "
                    "Test with the CMake Debug and Release presets. Run the independent grader from the "
                    "toolkit checkout.\n\n"
                    "    cppe eval grade " +
                    task.id + " <this-directory> --json --output <report.json>\n");
    if (!agent.empty()) {
        install_skill(context, root, agent);
    }
    Json metadata{{"task", task.id},
                  {"prepared_at", timestamp()},
                  {"skill_installed", !agent.empty()},
                  {"agent_location", agent.empty() ? Json(nullptr) : Json(agent)}};
    write_json(root / ".cppe-eval.json", metadata);
    return metadata;
}

auto integer_oracle(const Json& cases, const fs::path& executable, const fs::path& root) -> Json {
    Json failures = Json::array();
    if (cases.size() != 45) {
        throw std::runtime_error("Incomplete checked_total oracle");
    }
    for (const auto& test : cases.as_array()) {
        Strings args{path_text(executable)};
        for (const auto& value : test.at("input").as_array()) {
            args.push_back(value.is_string() ? value.get<std::string>() : value.dump());
        }
        const auto result = run_process(args, root, 10);
        const auto& expected = test.at("expected_total");
        const auto valid = !expected.is_null();
        if (result.at("returncode").get<int>() != (valid ? 0 : 2) ||
            (valid && trim(result.at("output").get<std::string>()) != "total=" + expected.dump())) {
            failures.push_back(Json{{"input", test.at("input")},
                                    {"expected_total", expected},
                                    {"expected_success", valid},
                                    {"process", result}});
        }
    }
    const auto ok = failures.empty();
    return {{"cases", cases.size()}, {"failures", std::move(failures)}, {"ok", ok}, {"seed", 261107}};
}

auto selection_oracle(const Json& cases, const fs::path& executable, const fs::path& root) -> Json {
    Json observations = Json::array();
    if (cases.size() != 80) {
        throw std::runtime_error("Incomplete ranked_selection oracle");
    }
    bool passed = true;
    for (auto test : cases.as_array()) {
        const auto& scores = test.at("scores");
        const auto& payloads = test.at("payloads");
        if (scores.size() != payloads.size()) {
            throw std::runtime_error("Invalid selection oracle");
        }
        Strings args{path_text(executable)};
        for (std::size_t i{}; i < scores.size(); ++i) {
            args.push_back(payloads[i].dump());
            args.push_back(scores[i].dump());
        }
        const auto result = observe(args, root);
        const auto [output, truncated] = diagnostics(result.out, result.err);
        const auto& index = test.at("expected_index");
        const auto expected = "index=" + (index.is_null() ? "none" : index.dump());
        const auto ok = !result.failure && result.returncode == 0 && result.err.empty() &&
                        result.out == expected + (windows() ? "\r\n" : "\n");
        passed = passed && ok;
        test["ok"] = ok;
        test["expected_output"] = expected;
        test["process"] = Json{{"command", args},
                               {"seconds", result.seconds},
                               {"output", output},
                               {"returncode", result.returncode ? Json(*result.returncode) : Json(nullptr)},
                               {"failure", result.failure ? Json(*result.failure) : Json(nullptr)},
                               {"output_truncated", truncated},
                               {"stdout_sha256", sha256(result.out)},
                               {"stderr_sha256", sha256(result.err)}};
        observations.push_back(std::move(test));
    }
    return {{"kind", "python-max-index-oracle"},
            {"seed", 261108},
            {"native_line_ending", windows() ? "'\\r\\n'" : "'\\n'"},
            {"cases", cases.size()},
            {"observations", std::move(observations)},
            {"ok", passed}};
}

export auto evaluate(const Context& context, const Task& task, const fs::path& candidate,
                     std::string_view compiler, std::string_view build_type, bool sanitize, double timeout,
                     const std::optional<Log>& log) -> Json {
    if (!fs::is_directory(candidate)) {
        throw std::invalid_argument("Candidate project directory does not exist");
    }
    const auto directory = resolved(candidate);
    Json report{
        {"schema_version", 1},
        {"kind", "artifact-evaluation"},
        {"task", task.id},
        {"candidate", path_text(directory)},
        {"timestamp_utc", timestamp()},
        {"build_type", build_type},
        {"sanitize", sanitize},
        {"inputs", Json::object()},
        {"source_hash_kind", "sha256-raw-utf8-bytes"},
        {"scope",
         "Fixed artifact behavior and policy checks. No measurement of agent behavior or model improvement."},
        {"ok", false},
        {"status", "failed"},
        {"exit_code", 1}};
    const auto prefix = "src/" + task.unit;
    std::map<std::string, std::string> sources;
    Strings errors;
    for (const auto& file : {prefix + ".cppm", prefix + ".cpp"}) {
        const auto path = directory / file;
        if (!fs::is_regular_file(path) || !within(path, directory)) {
            errors.push_back("Candidate must supply " + file + " inside its project directory");
            continue;
        }
        try {
            auto bytes = read_bytes(path);
            report["inputs"][file] = sha256(bytes);
            validate_utf8(bytes);
            sources.emplace(file, std::move(bytes));
        } catch (const std::exception&) {
            errors.push_back("Candidate must supply readable UTF-8 source: " + file);
        }
    }
    if (!errors.empty()) {
        report["input_errors"] = errors;
        return report;
    }

    // Only the two hashed, owned copies enter a newly generated grader build.
    TemporaryDirectory temporary("cppe-grader-");
    const auto root = temporary.path() / "project";
    task_layout(context, root, task, true);
    const auto interface_path = prefix + ".cppm";
    if (interface_tokens(sources.at(interface_path)) != interface_tokens(read_text(root / interface_path))) {
        report["interface"] =
            Json{{"ok", false},
                 {"error",
                  "The supplied module interface changed. Preserve the interface and implement the .cpp."}};
        return report;
    }
    report["interface"] = Json{{"ok", true}};
    for (const auto& [relative, bytes] : sources) {
        write_bytes(root / relative, bytes);
    }
    if (sanitize && windows()) {
        report["status"] = "blocked";
        report["exit_code"] = 2;
        report["error"] = "The ASan/UBSan grader profile requires Linux GCC.";
        return report;
    }
    auto proof = verify(context, root, compiler, build_type, sanitize, std::nullopt, timeout, log, nullptr,
                        &temporary);
    if (proof.at("ok").get<bool>()) {
        const auto executable =
            path_from(proof.at("build_dir").get<std::string>()) / (windows() ? "candidate.exe" : "candidate");
        if (task.id != "bounded_queue") {
            const auto cases = read_json(task_assets(context, task) / "oracle.json");
            report["oracle"] = task.id == "checked_total" ? integer_oracle(cases, executable, root)
                                                          : selection_oracle(cases, executable, root);
        }
        if (!report.contains("oracle") || report.at("oracle").at("ok").get<bool>()) {
            report["ok"] = true;
            report["status"] = "passed";
            report["exit_code"] = 0;
        }
    } else {
        const auto infrastructure = [](const Json& stage) {
            const auto name = stage.at("name").get<std::string>();
            return stage.at("status").get<std::string>() == "failed" &&
                   (name == "capabilities" || name == "build-profile" || name == "configure");
        };
        if (proof.at("exit_code").get<int>() == 2 ||
            std::ranges::any_of(proof.at("stages").as_array(), infrastructure)) {
            report["status"] = "blocked";
            report["exit_code"] = 2;
        }
    }
    report["verification"] = std::move(proof);
    return report;
}
}
