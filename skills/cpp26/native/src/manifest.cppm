export module cppe.manifest;
import std;
import cppe.common;
import cppe.process;

export namespace cppe {
struct PortCommand {
    Strings argv;
    fs::path cwd;
    Environment env;
    std::vector<fs::path> artifacts;
    Json evidence;
};

struct PortCase {
    std::string id;
    Strings args;
    std::string input;
    int status{};
    std::optional<std::string> out;
    std::optional<std::string> err;
    bool benchmark{};
};

struct Manifest {
    std::string name;
    std::string hash;
    double timeout{};
    std::size_t limit{};
    std::array<PortCommand, 2> commands;
    std::vector<PortCase> cases;
    std::map<fs::path, std::string> fixtures;
};
}

namespace cppe {
auto fields(const Json& value, std::string_view where, const Strings& required, const Strings& optional)
    -> void {
    if (!value.is_object()) {
        throw std::invalid_argument(std::string(where) + " must be an object");
    }
    for (const auto& name : required) {
        if (!value.contains(name)) {
            throw std::invalid_argument("Missing " + std::string(where) + " field: " + name);
        }
    }
    for (const auto& [name, field] : value.items()) {
        if (!std::ranges::contains(required, name) && !std::ranges::contains(optional, name)) {
            throw std::invalid_argument("Unknown " + std::string(where) + " field: " + name);
        }
    }
}

auto no_nul(std::string value) -> std::string {
    if (value.contains('\0')) {
        throw std::invalid_argument("NUL in manifest path, argument or environment");
    }
    return value;
}

auto byte_field(const Json& item, const std::string& name, const fs::path& root, Manifest& manifest)
    -> std::optional<std::string> {
    constexpr std::size_t max_input = 64 * 1024 * 1024;
    std::optional<std::string> result;
    for (const auto& key : {name, name + "_base64", name + "_file"}) {
        if (!item.contains(key)) {
            continue;
        }
        if (result) {
            throw std::invalid_argument("Choose only one " + name + " representation");
        }
        const auto text = item.at(key).get<std::string>();
        if (key == name) {
            result = text;
        } else if (key.ends_with("_base64")) {
            result = base64_decode(text);
        } else {
            const auto path = root / path_from(no_nul(text));
            if (!fs::is_regular_file(path) || fs::file_size(path) > max_input) {
                throw std::invalid_argument("Expected a regular input file up to 64 MiB: " + path_text(path));
            }
            result = read_bytes(path);
            manifest.fixtures[path] = sha256(*result);
        }
        if (result->size() > max_input) {
            throw std::invalid_argument(key + " exceeds the 64 MiB input limit");
        }
    }
    return result;
}

// The v1 schema fingerprints sorted, ASCII-escaped JSON with spaces after
// separators. Preserve its exact bytes for comparisons with earlier reports.
auto quote_environment(std::string_view value) -> std::string {
    std::string result;
    for (const auto scalar : utf8_decode(Json(value).dump())) {
        if (scalar < 0x7f) {
            result += static_cast<char>(scalar);
        } else if (scalar <= 0xffff) {
            result += "\\u" + hex(scalar, 4);
        } else {
            const auto code = scalar - 0x10000U;
            result += "\\u" + hex(0xd800U + (code >> 10), 4) + "\\u" + hex(0xdc00U + (code & 0x3ffU), 4);
        }
    }
    return result;
}

auto port_command(const Context& context, const fs::path& root, const Json& value, std::string_view actor,
                  const std::optional<fs::path>& replacement) -> PortCommand {
    fields(value, actor, {"argv"}, {"cwd", "env", "artifacts"});
    const auto expand = [&](std::string text) -> std::string {
        return replace_all(replace_all(no_nul(std::move(text)), "{root}", path_text(root)), "{python}",
                           context.python);
    };
    PortCommand result;
    result.cwd = resolved(root / path_from(expand(value.value("cwd", "."))));
    if (!fs::is_directory(result.cwd)) {
        throw std::invalid_argument("Missing command directory: " + path_text(result.cwd));
    }
    result.env = environment();
    const auto overrides = value.value("env", Json::object());
    std::map<std::string, std::string> sorted;
    for (const auto& [key, entry] : overrides.items()) {
        if (key.empty() || key.contains('=') || key.contains('\0')) {
            throw std::invalid_argument("Invalid environment variable name");
        }
        std::erase_if(result.env, [&](const auto& pair) { return environment_name_equal(key, pair.first); });
        result.env[key] = no_nul(entry.get<std::string>());
        sorted[key] = result.env.at(key);
    }
    Strings names;
    Strings declared;
    for (const auto& [key, entry] : sorted) {
        names.push_back(key);
        declared.push_back(quote_environment(key) + ": " + quote_environment(entry));
    }
    result.argv = value.at("argv").get<Strings>();
    if (result.argv.empty() || result.argv.front().empty()) {
        throw std::invalid_argument("argv must include an executable");
    }
    for (auto& arg : result.argv) {
        arg = expand(std::move(arg));
    }
    const auto program = replacement ? fs::absolute(*replacement).lexically_normal()
                                     : find_program(result.argv.front(), result.cwd, result.env);
    result.argv.front() = path_text(program);
    result.artifacts.push_back(program);
    for (const auto& entry : value.value("artifacts", Strings{})) {
        const auto artifact = (root / path_from(expand(entry))).lexically_normal();
        if (!fs::is_regular_file(artifact)) {
            throw std::invalid_argument("Missing artifact: " + path_text(artifact));
        }
        result.artifacts.push_back(artifact);
    }
    result.evidence = Json{{"argv", result.argv},
                           {"cwd", path_text(result.cwd)},
                           {"environment_override_names", names},
                           {"environment_overrides_sha256", sha256("{" + join(declared, ", ") + "}")}};
    return result;
}

export auto load_manifest(const Context& context, const fs::path& path,
                          const std::optional<fs::path>& replacement = std::nullopt) -> Manifest {
    const auto root = resolved(path).parent_path();
    const auto bytes = read_bytes(path);
    const auto document = parse_json(bytes);
    fields(document, "manifest", {"schema_version", "name", "reference", "candidate", "cases"},
           {"description", "timeout_seconds", "output_limit_bytes"});
    if (document.at("schema_version").get<int>() != 1) {
        throw std::invalid_argument("Unsupported port schema_version");
    }
    Manifest manifest;
    manifest.name = document.at("name").get<std::string>();
    manifest.hash = sha256(bytes);
    if (trim(manifest.name).empty()) {
        throw std::invalid_argument("Manifest name must be nonempty");
    }
    static_cast<void>(document.value("description", ""));
    manifest.timeout = document.value("timeout_seconds", 10.0);
    manifest.limit = document.value<std::size_t>("output_limit_bytes", 8 * 1024 * 1024);
    if (manifest.timeout <= 0 || !manifest.limit) {
        throw std::invalid_argument("Timeout and output limit must be positive");
    }
    manifest.commands[0] = port_command(context, root, document.at("reference"), "reference", std::nullopt);
    manifest.commands[1] = port_command(context, root, document.at("candidate"), "candidate", replacement);
    std::set<std::string> names;
    for (const auto& item : document.at("cases").as_array()) {
        fields(item, "case", {"id", "expect"}, {"args", "stdin", "stdin_base64", "stdin_file", "benchmark"});
        const auto& expected = item.at("expect");
        fields(expected, "expect", {"returncode"}, {"stdout", "stdout_base64", "stderr", "stderr_base64"});
        PortCase test;
        test.id = item.at("id").get<std::string>();
        if (test.id.empty() || !names.insert(test.id).second) {
            throw std::invalid_argument("Expected unique nonempty case ids");
        }
        test.args = item.value("args", Strings{});
        for (const auto& arg : test.args) {
            no_nul(arg);
        }
        test.input = byte_field(item, "stdin", root, manifest).value_or("");
        test.status = expected.at("returncode").get<int>();
        if (test.status < 0 || test.status > 255) {
            throw std::invalid_argument("Expected returncode must be in 0..255");
        }
        test.out = byte_field(expected, "stdout", root, manifest);
        test.err = byte_field(expected, "stderr", root, manifest);
        test.benchmark = item.value("benchmark", false);
        manifest.cases.push_back(std::move(test));
    }
    if (manifest.cases.empty()) {
        throw std::invalid_argument("cases must be a nonempty array");
    }
    return manifest;
}
}
