export module cppe.process;
import std;
import cppe.common;

export namespace cppe {
auto env_value(const Environment& values, std::string_view name, std::string fallback = {}) -> std::string {
    for (const auto& [key, value] : values) {
        if (environment_name_equal(key, name)) {
            return value;
        }
    }
    return fallback;
}
auto find_program(std::string_view name, const fs::path& cwd, const Environment& variables) -> fs::path {
    std::vector<fs::path> directories;
    if (name.find_first_of("/\\") != name.npos) {
        directories.push_back(cwd);
    } else {
        if (windows()) {
            directories.push_back(cwd);
        }
        for (const auto& directory :
             split(env_value(variables, "PATH", windows() ? ".;C:\\bin" : "/bin:/usr/bin"),
                   windows() ? ';' : ':')) {
            directories.push_back(cwd / path_from(directory));
        }
    }
    Strings extensions{""};
    if (windows() && !path_from(name).has_extension()) {
        for (auto extension : split(env_value(variables, "PATHEXT", ".COM;.EXE;.BAT;.CMD"), ';')) {
            if (!extension.empty()) {
                extensions.push_back(lower(std::move(extension)));
            }
        }
    }
    for (const auto& directory : directories) {
        for (const auto& extension : extensions) {
            const auto candidate = directory / path_from(std::string(name) + extension);
            if (executable_file(candidate)) {
                return fs::absolute(candidate).lexically_normal();
            }
        }
    }
    return fs::absolute(cwd / path_from(name)).lexically_normal();
}
auto diagnostics(std::string_view stdout_text, std::string_view stderr_text, std::size_t limit = 16000)
    -> std::pair<std::string, bool> {
    const auto output = utf8_decode(stdout_text, true), error = utf8_decode(stderr_text, true);
    if (output.size() + error.size() <= limit) {
        return {utf8_encode(output + error), false};
    }
    const auto clip = [](const std::u32string& text, std::size_t budget) -> std::u32string {
        if (text.size() <= budget) {
            return text;
        }
        const auto head = budget * 3 / 4;
        return text.substr(0, head) + U"\n... output truncated ...\n" +
               text.substr(text.size() - (budget - head));
    };
    const auto output_budget = error.empty() ? limit : std::min(output.size(), limit / 4);
    return {utf8_encode(clip(output, output_budget) + clip(error, limit - output_budget)), true};
}
auto run_process(Strings command, const fs::path& cwd, double timeout = 180,
                 std::size_t output_limit = 8 * 1024 * 1024) -> Json {
    if (command.empty()) {
        throw std::invalid_argument("Empty process command");
    }
    const auto observed = observe(command, cwd, {}, timeout, output_limit);
    const auto [output, truncated] = diagnostics(observed.out, observed.err);
    Json result{{"command", command},
                {"returncode", observed.failure      ? Json(-1)
                               : observed.returncode ? Json(*observed.returncode)
                                                     : Json(nullptr)},
                {"output", output},
                {"output_truncated", truncated || observed.failure == "output_limit"},
                {"seconds", std::round(observed.seconds * 1000) / 1000}};
    if (observed.failure == "launch") {
        result["output"] = observed.detail;
        result["launch_error"] = true;
    } else if (observed.failure == "timeout") {
        result["output"] = output + "\nTimed out after " + decimal(timeout) + "s";
        result["timed_out"] = true;
    } else if (observed.failure == "output_limit") {
        result["output"] = output + "\nProcess exceeded " +
                           decimal(static_cast<std::uint64_t>(output_limit)) + " bytes of stdout/stderr";
        result["output_limit_exceeded"] = true;
    } else if (observed.failure) {
        result["output"] = output + "\nExecution failure: " + *observed.failure;
        result["execution_error"] = true;
    }
    return result;
}
}
