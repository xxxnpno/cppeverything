import std;
import cppe.common;
import cppe.catalog;
import cppe.scaffold;
import cppe.lint;
import cppe.probes;
import cppe.verify;

namespace {
using cppe::Json;
struct Arguments {
    cppe::Strings positional;
    std::map<std::string, cppe::Strings> options;
    [[nodiscard]] auto has(std::string_view name) const -> bool { return options.contains(std::string(name)); }
    [[nodiscard]] auto get(std::string_view name, std::string fallback = {}) const -> std::string { const auto found = options.find(std::string(name)); return found == options.end() ? std::move(fallback) : found->second.back(); }
    [[nodiscard]] auto many(std::string_view name) const -> cppe::Strings { const auto found = options.find(std::string(name)); return found == options.end() ? cppe::Strings{} : found->second; }
    auto validate(const std::set<std::string>& allowed, std::size_t minimum, std::size_t maximum) const -> void {
        if (positional.size() < minimum || positional.size() > maximum) { throw std::invalid_argument("Invalid positional arguments; run cppe --help"); }
        for (const auto& [name, values] : options) {
            if (!allowed.contains(name) && name != "--skill-root" && name != "--python") { throw std::invalid_argument("Unsupported option for this command: " + name); }
            if (values.size() > 1 && name != "--cxx" && name != "--require") { throw std::invalid_argument("Option specified more than once: " + name); }
        }
    }
};
auto parse(const cppe::Strings& input) -> Arguments {
    const std::set<std::string> flags{"--json","--source","--strict","--sanitize","--required-only","--library","--help","-h","--version"};
    const std::set<std::string> values{"--skill-root","--python","--output","--name","--agent","--project","--cxx","--require","--timeout","--build-type","--build-dir","--runs","--warmup","--candidate"};
    Arguments result;
    bool literal{};
    for (std::size_t index = 1; index < input.size(); ++index) {
        const auto& argument = input[index];
        if (argument == "--" && !literal) { literal = true; continue; }
        if (!literal && argument.starts_with('-')) {
            const auto separator = argument.find('=');
            const auto name = argument.substr(0, separator);
            if (flags.contains(name)) {
                if (separator != argument.npos) { throw std::invalid_argument("Flag does not take a value: " + name); }
                result.options[name].push_back("true");
            } else if (values.contains(name)) {
                if (separator != argument.npos) { result.options[name].push_back(argument.substr(separator + 1)); }
                else { if (index + 1 == input.size() || input[index + 1].starts_with("--")) { throw std::invalid_argument("Missing option value: " + name); } result.options[name].push_back(input[++index]); }
            } else { throw std::invalid_argument("Unknown option: " + name); }
        } else { result.positional.push_back(argument); }
    }
    return result;
}
auto help() -> void {
    std::cout << "cppeverything 0.6.0-dev — native C++26 toolkit\n\n"
        "Usage: cppe [--skill-root PATH] COMMAND [OPTIONS]\n\n"
        "  features [QUERY] [--source] [--json] [--output FILE]\n"
        "  init PATH --name NAME [--require FEATURE] [--agent codex|claude|portable]\n"
        "  install --project PATH [--agent codex|claude|portable]\n"
        "  lint [PATH] [--strict] [--json] [--output FILE]\n\n"
        "  doctor [--cxx COMPILER] [--require FEATURE] [--required-only]\n"
        "  compare --cxx COMPILER --cxx COMPILER [--require FEATURE]\n\n"
        "  verify [PATH] [--cxx COMPILER] [--build-type Debug|Release] [--sanitize]\n\n"
        "The native migration is in progress. The remaining commands are being ported.\n";
}
auto context(const Arguments& arguments) -> cppe::Context {
    cppe::Context result;
    result.executable = cppe::executable_path();
    std::string requested = arguments.get("--skill-root");
    std::string python = arguments.get("--python");
    for (const auto& [key,value] : cppe::environment()) {
        if (requested.empty() && cppe::environment_name_equal(key,"CPPE_SKILL_ROOT")) { requested = value; }
        if (python.empty() && cppe::environment_name_equal(key,"CPPE_PYTHON")) { python = value; }
    }
    result.python = python.empty() ? (cppe::windows() ? "python" : "python3") : python;
    const auto valid = [](const auto& root) -> bool { return cppe::fs::is_regular_file(root / "SKILL.md") && cppe::fs::is_regular_file(root / "references/features.json"); };
    if (!requested.empty()) { result.skill = cppe::resolved(cppe::path_from(requested)); }
    else {
        for (const auto& start : {result.executable.parent_path(), cppe::fs::current_path()}) {
            for (auto root = start; !root.empty();) {
                if (valid(root)) { result.skill = root; break; }
                if (valid(root / "skills/cpp26")) { result.skill = root / "skills/cpp26"; break; }
                const auto parent = root.parent_path(); if (parent == root) { break; } root = parent;
            }
            if (!result.skill.empty()) { break; }
        }
    }
    if (result.skill.empty() || !valid(result.skill)) { throw std::invalid_argument("Cannot locate the cpp26 distribution. Pass --skill-root PATH or set CPPE_SKILL_ROOT."); }
    result.skill = cppe::resolved(result.skill);
    return result;
}
auto emit(const Arguments& arguments, const Json& report) -> void {
    if (arguments.has("--output")) { cppe::write_json(cppe::path_from(arguments.get("--output")), report); }
    if (arguments.has("--json")) { std::cout << report.dump(2) << '\n'; }
}
auto positive_timeout(const Arguments& arguments, double fallback) -> double {
    if (!arguments.has("--timeout")) { return fallback; }
    const auto text = arguments.get("--timeout");
    int value{}; const auto parsed = std::from_chars(text.data(),text.data() + text.size(),value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value <= 0) { throw std::invalid_argument("--timeout must be a positive integer"); }
    return value;
}
auto show_doctor(const Json& report) -> void {
    std::cout << report.at("identity").get<std::string>() << '\n';
    for (const auto& [name,feature] : report.at("features").items()) { std::cout << (feature.at("supported").get<bool>() ? "PASS " : "FAIL ") << name << '\n'; }
    std::cout << "Verified capabilities: " << report.at("capability_count").get<std::size_t>() << "; requested profile: " << (report.at("ok").get<bool>() ? "PASS" : "FAIL") << '\n';
}
auto run(const Arguments& arguments) -> int {
    if (arguments.has("--version")) { std::cout << "0.6.0-dev\n"; return 0; }
    if (arguments.has("--help") || arguments.has("-h") || arguments.positional.empty()) { help(); return 0; }
    const auto current = context(arguments);
    const auto& command = arguments.positional.front();
    if (command == "verify") {
        arguments.validate({"--cxx","--build-type","--build-dir","--sanitize","--timeout","--json","--output"},1,2);
        if (arguments.many("--cxx").size() > 1) { throw std::invalid_argument("verify accepts one --cxx"); }
        const auto output = [](std::string_view line) -> void { std::cout << line << '\n'; };
        const std::optional<cppe::Log> log = arguments.has("--json") ? std::optional<cppe::Log>{} : cppe::Log(output);
        const std::optional<cppe::fs::path> build = arguments.has("--build-dir") ? std::optional{cppe::path_from(arguments.get("--build-dir"))} : std::nullopt;
        const auto report = cppe::verify(current,cppe::path_from(arguments.positional.size() == 2 ? arguments.positional[1] : "."),arguments.get("--cxx","g++"),arguments.get("--build-type","Debug"),arguments.has("--sanitize"),build,positive_timeout(arguments,300),log);
        emit(arguments,report);
        if (!arguments.has("--json")) { std::cout << "Evidence: " << report.at("build_dir").get<std::string>() << "/verification.json\n"; }
        return report.at("exit_code").get<int>();
    }
    if (command == "doctor" || command == "compare") {
        arguments.validate({"--cxx","--require","--timeout","--required-only","--json","--output"},1,1);
        const auto timeout = positive_timeout(arguments,180);
        auto compilers = arguments.many("--cxx");
        if (command == "doctor") {
            if (compilers.size() > 1) { throw std::invalid_argument("doctor accepts one --cxx"); }
            const auto report = cppe::doctor(current,compilers.empty() ? "g++" : compilers.front(),arguments.many("--require"),timeout,!arguments.has("--required-only"));
            emit(arguments,report); if (!arguments.has("--json")) { show_doctor(report); }
            return report.at("ok").get<bool>() ? 0 : 1;
        }
        if (compilers.size() < 2) { throw std::invalid_argument("compare requires at least two --cxx compiler paths"); }
        Json reports = Json::array(), errors = Json::array();
        for (const auto& compiler : compilers) {
            try { reports.push_back(cppe::doctor(current,compiler,arguments.many("--require"),timeout,!arguments.has("--required-only"))); }
            catch (const std::exception& error) { errors.push_back(Json{{"compiler",compiler},{"error",error.what()}}); }
        }
        auto ranked = cppe::rank_compilers(std::move(reports));
        const Json recommended = !ranked.empty() && ranked[std::size_t{0}].at("ok").get<bool>() ? ranked[std::size_t{0}].at("compiler") : Json(nullptr);
        const Json report{{"schema_version",1},{"recommended",recommended},{"ranking",ranked},{"errors",errors}};
        emit(arguments,report);
        if (!arguments.has("--json")) {
            for (const auto& compiler : ranked.as_array()) { show_doctor(compiler); }
            for (const auto& error : errors.as_array()) { std::cout << "UNAVAILABLE " << error.at("compiler").get<std::string>() << ": " << error.at("error").get<std::string>() << '\n'; }
            std::cout << "Recommended for the requested profile: " << (recommended.is_null() ? "none" : recommended.get<std::string>()) << '\n';
        }
        return recommended.is_null() ? 1 : 0;
    }
    if (command == "features") {
        arguments.validate({"--source","--json","--output"},1,2);
        const auto report = cppe::feature_search(current,arguments.positional.size() == 2 ? arguments.positional[1] : "",arguments.has("--source"));
        emit(arguments,report);
        if (!arguments.has("--json")) {
            for (const auto& item : report.at("features").as_array()) {
                std::cout << item.at("id").get<std::string>() << " (C++" << item.at("standard").get<int>() << "): " << item.at("title").get<std::string>() << '\n'
                    << "  " << item.at("use_when").get<std::string>() << "\n  Caveat: " << item.at("caveat").get<std::string>() << "\n  Source: " << item.at("source_url").get<std::string>() << '\n';
                if (arguments.has("--source")) { std::cout << item.at("source").get<std::string>(); }
            }
        }
        return report.at("features").empty() ? 1 : 0;
    }
    if (command == "init") {
        arguments.validate({"--name","--require","--agent"},2,2);
        if (!arguments.has("--name")) { throw std::invalid_argument("init requires --name NAME"); }
        const auto root = cppe::path_from(arguments.positional[1]);
        if (arguments.has("--agent") && arguments.get("--agent") != "codex" && arguments.get("--agent") != "claude" && arguments.get("--agent") != "portable") { throw std::invalid_argument("Agent must be codex, claude or portable"); }
        auto required = arguments.many("--require");
        required.insert(required.begin(), "checked_add");
        cppe::init_project(current,root,arguments.get("--name"),cppe::unique(std::move(required)));
        if (arguments.has("--agent")) { cppe::install_skill(current,root,arguments.get("--agent")); }
        std::cout << "Created " << cppe::path_text(cppe::resolved(root)) << ". Run cppe verify <project> --cxx /path/to/g++.\n";
        return 0;
    }
    if (command == "install") {
        arguments.validate({"--project","--agent"},1,1);
        if (!arguments.has("--project")) { throw std::invalid_argument("install requires --project PATH"); }
        std::cout << "Installed " << cppe::path_text(cppe::install_skill(current,cppe::path_from(arguments.get("--project")),arguments.get("--agent","portable"))) << '\n';
        return 0;
    }
    if (command == "lint") {
        arguments.validate({"--strict","--json","--output"},1,2);
        auto report = cppe::lint(cppe::path_from(arguments.positional.size() == 2 ? arguments.positional[1] : "."));
        if (arguments.has("--strict") && !report.at("findings").empty()) { report["ok"] = false; }
        emit(arguments,report);
        if (!arguments.has("--json")) {
            for (const auto& finding : report.at("findings").as_array()) {
                std::cout << finding.at("path").get<std::string>() << ':' << finding.at("line").get<std::size_t>() << ": " << finding.at("severity").get<std::string>() << ' ' << finding.at("rule").get<std::string>() << ": " << finding.at("message").get<std::string>() << '\n';
            }
            std::cout << report.at("files_scanned").get<std::size_t>() << " source files scanned; " << report.at("findings").size() << " findings; " << report.at("boundaries").size() << " explicit boundary files.\n";
            if (!report.at("files_scanned").get<std::size_t>()) { std::cout << "No C++ files found; this is not a passing check.\n"; }
        }
        return report.at("ok").get<bool>() ? 0 : 1;
    }
    throw std::invalid_argument("Unknown native command: " + command);
}
}

auto main(int argc, char* argv[]) -> int {
    if (!cppe::configure_binary_io()) { return 2; }
    try { return run(parse(cppe::native_arguments(argc,argv))); }
    catch (const std::exception& error) { std::cerr << "cppe: " << error.what() << '\n'; return 2; }
}
