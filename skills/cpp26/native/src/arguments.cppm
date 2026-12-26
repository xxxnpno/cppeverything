export module cppe.arguments;
import std;
import cppe.common;
import cppe.html;
import cppe.reports;

export namespace cppe {
struct Arguments {
    cppe::Strings positional;
    std::map<std::string, cppe::Strings, std::less<>> options;
    [[nodiscard]] auto has(std::string_view name) const -> bool { return options.contains(name); }
    [[nodiscard]] auto get(std::string_view name, std::string fallback = {}) const -> std::string {
        const auto found = options.find(name);
        return found == options.end() ? std::move(fallback) : found->second.back();
    }
    [[nodiscard]] auto many(std::string_view name) const -> cppe::Strings {
        const auto found = options.find(name);
        return found == options.end() ? cppe::Strings{} : found->second;
    }
    auto validate(const std::set<std::string>& allowed, std::size_t minimum, std::size_t maximum) const
        -> void {
        if (positional.size() < minimum || positional.size() > maximum) {
            throw std::invalid_argument("Invalid positional arguments; run cppe --help");
        }
        const std::set<std::string> repeatable{"--cxx",      "--require", "--forbid",
                                               "--sequence", "--profile", "--variant"};
        for (const auto& [name, values] : options) {
            if (!allowed.contains(name) && name != "--skill-root" && name != "--python") {
                throw std::invalid_argument("Unsupported option for this command: " + name);
            }
            if (values.size() > 1 && !repeatable.contains(name)) {
                throw std::invalid_argument("Option specified more than once: " + name);
            }
        }
    }
};
auto parse(const cppe::Strings& input) -> Arguments {
    const std::set<std::string> flags{"--json",    "--strict", "--sanitize", "--required-only",
                                      "--library", "--help",   "-h",         "--version"};
    const std::set<std::string> values{"--skill-root",   "--python",    "--output",
                                       "--name",         "--agent",     "--project",
                                       "--cxx",          "--require",   "--timeout",
                                       "--build-type",   "--build-dir", "--runs",
                                       "--warmup",       "--candidate", "--filter",
                                       "--symbol",       "--baseline",  "--baseline-symbol",
                                       "--forbid",       "--sequence",  "--max-instructions",
                                       "--max-branches", "--max-bytes", "--loop",
                                       "--mca-cpu",      "--llvm-mca",  "--objdump",
                                       "--source",       "--profile",   "--variant",
                                       "--rounds",       "--min-gain",  "--html"};
    Arguments result;
    bool literal{};
    for (std::size_t index = 1; index < input.size(); ++index) {
        const auto& argument = input[index];
        if (argument == "--" && !literal) {
            literal = true;
            continue;
        }
        if (!literal && argument.starts_with('-')) {
            const auto separator = argument.find('=');
            const auto name = argument.substr(0, separator);
            if (flags.contains(name) || (name == "--source" && !result.positional.empty() &&
                                         result.positional.front() == "features")) {
                if (separator != argument.npos) {
                    throw std::invalid_argument("Flag does not take a value: " + name);
                }
                result.options[name].push_back("true");
            } else if (values.contains(name)) {
                if (separator != argument.npos) {
                    result.options[name].push_back(argument.substr(separator + 1));
                } else {
                    if (index + 1 == input.size() || input[index + 1].starts_with("--")) {
                        throw std::invalid_argument("Missing option value: " + name);
                    }
                    result.options[name].push_back(input[++index]);
                }
            } else {
                throw std::invalid_argument("Unknown option: " + name);
            }
        } else {
            result.positional.push_back(argument);
        }
    }
    return result;
}
auto integer_option(const Arguments& arguments, std::string_view name, int fallback) -> int {
    if (!arguments.has(name)) {
        return fallback;
    }
    const auto text = arguments.get(name);
    int value{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        throw std::invalid_argument(std::string(name) + " must be an integer");
    }
    return value;
}
auto positive_timeout(const Arguments& arguments, int fallback) -> double {
    const int value = integer_option(arguments, "--timeout", fallback);
    if (value <= 0) {
        throw std::invalid_argument("--timeout must be a positive integer");
    }
    return value;
}

auto check_report_paths(const Arguments& args) -> void {
    std::optional<fs::path> build;
    if ((args.has("--output") || args.has("--html")) && !args.positional.empty()) {
        const auto& words = args.positional;
        const bool verify = words[0] == "verify";
        if (verify || (words.size() == 3 && words[0] == "asm" && words[1] == "bench")) {
            std::optional<fs::path> supplied;
            if (args.has("--build-dir")) {
                supplied = path_from(args.get("--build-dir"));
            }
            const auto directory = path_from(verify ? (words.size() > 1 ? words[1] : ".") : words[2]);
            build = build_folder(directory, verify ? args.get("--build-type", "Debug") : "Release",
                                 args.has("--sanitize"), supplied);
        }
    }
    for (const auto option : {"--output", "--html"}) {
        if (!args.has(option)) {
            continue;
        }
        const auto target = path_from(args.get(option));
        if (build) {
            check_build_destination(*build, target);
        }
        if (target.filename().empty() || fs::exists(target) || fs::is_symlink(target)) {
            throw std::invalid_argument("Choose a new report filename: " + path_text(target));
        }
    }
    if (args.has("--output") && args.has("--html")) {
        const auto json = resolved(path_from(args.get("--output")));
        const auto html = resolved(path_from(args.get("--html")));
        if (within_resolved(json, html) || within_resolved(html, json)) {
            throw std::invalid_argument("Use different filenames for JSON and HTML");
        }
    }
}

auto write_fresh(const fs::path& path, std::string_view contents) -> void {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }
    create_report(path, contents);
}

auto save_reports(const Context& context, const Arguments& args, const Json& result) -> void {
    if (args.has("--html")) {
        write_fresh(path_from(args.get("--html")), html::render(context, result));
    }
    if (args.has("--output")) {
        write_fresh(path_from(args.get("--output")), result.dump(2) + "\n");
    }
    if (args.has("--json")) {
        std::cout << result.dump(2) << '\n';
    }
}
}
