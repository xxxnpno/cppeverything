import std;
import cppe.common;
import cppe.catalog;
import cppe.scaffold;
import cppe.lint;
import cppe.probes;
import cppe.verify;
import cppe.port;
import cppe.ledger;
import cppe.evaluation;

import cppe.arguments;
import cppe.asm_cli;

namespace {
using cppe::Arguments;
using cppe::integer_option;
using cppe::Json;
using cppe::parse;
using cppe::positive_timeout;

constexpr std::string_view version = "0.7.0";

auto help(const Arguments& args) -> void {
    std::cout << "cppeverything " << version << " | Native C++26 toolkit\n\n"
              << "Usage: cppe [--skill-root PATH] [--python EXE] COMMAND [OPTIONS]\n";
    const auto command = args.positional.empty() ? "" : args.positional.front();
    if (command.empty() || command == "asm") {
        std::cout << R"(
Assembly and performance
  asm list BINARY [--filter TEXT]
  asm inspect BINARY --symbol NAME [--baseline FILE] [--baseline-symbol NAME]
      [--require OP] [--forbid OP] [--sequence OP,OP] [--max-branches N]
      [--max-instructions N] [--max-bytes N] [--loop N --mca-cpu CPU [--llvm-mca EXE]]
  asm example PATH [--agent codex|claude|portable]
  asm bench PATH [--runs N] [--warmup N] [--cxx EXE] [--build-dir DIR]
  asm sweep PATH [--profile release|O2|O3|Os|unroll|native] [--variant FILE.cpp]
      [--source src/total.cpp] [--runs N] [--warmup N] [--cxx EXE]
      [--rounds N] [--min-gain PERCENT]
  Sweep defaults to 4 rounds and a 3% minimum time saving over trial zero.
  Supply at least two distinct source/profile combinations for a sweep.
  Use an even 4..20 rounds, or 1 for a quick run without a recommendation.
  Omit --min-gain with --rounds 1.
  Use GNU objdump on x86-64 ELF or PE/COFF. Select it with --objdump EXE.
  Instruction checks also apply before timing in bench and sweep. Repeat checks,
  profiles and variants as needed. Back edges are numbered from 1.
  Use --html NEW_FILE with inspect, bench or sweep for a standalone report.
  Benchmarks require 3..1000 pairs and 0..1000 warmups. Native ISA is opt-in.
)";
    }
    if (command.empty() || (command != "asm" && command != "port" && command != "eval")) {
        std::cout << R"(
Projects and toolchains
  features [QUERY] [--source]
  doctor [--cxx EXE] [--require FEATURE] [--required-only]
  compare --cxx EXE --cxx EXE [--require FEATURE] [--required-only]
  init PATH --name NAME [--require FEATURE] [--agent codex|claude|portable]
  install --project PATH [--agent codex|claude|portable]
  lint [PATH] [--strict]
  verify [PATH] [--cxx EXE] [--build-type Debug|Release] [--build-dir DIR] [--sanitize]
  Repeat --require for each capability. Run features for the available recipes.
)";
    }
    if (command.empty() || command == "port" || command == "eval") {
        std::cout << R"(
Behavioral ports and grading
  port example PATH [--library] [--agent codex|claude|portable]
  port check MANIFEST [--candidate EXE] [--html NEW_FILE]
  port bench MANIFEST [--candidate EXE] [--runs N] [--warmup N] [--html NEW_FILE]
  eval list
  eval prepare TASK PATH [--agent codex|claude|portable]
  eval grade TASK PATH [--cxx EXE] [--build-type Debug|Release] [--sanitize]
  The optional --python selects the interpreter for {python} manifest commands.
)";
    }
    std::cout << R"(
Reports and exits
  --json prints machine-readable evidence. --output NEW_FILE saves a JSON report.
  --timeout SECONDS bounds compiler or analysis steps. Ports use manifest limits.
  Exit 0 passed, 1 failed or no match, 2 invalid setup or unavailable tools.
)";
}
auto context(const Arguments& arguments) -> cppe::Context {
    cppe::Context result;
    result.executable = cppe::executable_path();
    std::string requested = arguments.get("--skill-root");
    std::string python = arguments.get("--python");
    for (const auto& [key, value] : cppe::environment()) {
        if (requested.empty() && cppe::environment_name_equal(key, "CPPE_SKILL_ROOT")) {
            requested = value;
        }
        if (python.empty() && cppe::environment_name_equal(key, "CPPE_PYTHON")) {
            python = value;
        }
    }
    result.python = python.empty() ? (cppe::windows() ? "python" : "python3") : python;
    const auto valid = [](const auto& root) -> bool {
        return cppe::fs::is_regular_file(root / "SKILL.md") &&
               cppe::fs::is_regular_file(root / "references/features.json");
    };
    if (!requested.empty()) {
        result.skill = cppe::resolved(cppe::path_from(requested));
    } else {
        for (const auto& start : {result.executable.parent_path(), cppe::fs::current_path()}) {
            for (auto root = start; !root.empty();) {
                if (valid(root)) {
                    result.skill = root;
                    break;
                }
                if (valid(root / "skills/cpp26")) {
                    result.skill = root / "skills/cpp26";
                    break;
                }
                const auto parent = root.parent_path();
                if (parent == root) {
                    break;
                }
                root = parent;
            }
            if (!result.skill.empty()) {
                break;
            }
        }
    }
    if (result.skill.empty() || !valid(result.skill)) {
        throw std::invalid_argument(
            "Cannot locate the cpp26 distribution. Pass --skill-root PATH or set CPPE_SKILL_ROOT.");
    }
    result.skill = cppe::resolved(result.skill);
    return result;
}
auto emit(const Arguments& arguments, const Json& report) -> void {
    if (arguments.has("--output")) {
        cppe::write_fresh(cppe::path_from(arguments.get("--output")), report.dump(2) + "\n");
    }
    if (arguments.has("--json")) {
        std::cout << report.dump(2) << '\n';
    }
}
auto show_doctor(const Json& report) -> void {
    std::cout << report.at("identity").get<std::string>() << '\n';
    for (const auto& [name, feature] : report.at("features").items()) {
        std::cout << (feature.at("supported").get<bool>() ? "PASS " : "FAIL ") << name << '\n';
    }
    std::cout << "Verified capabilities: " << report.at("capability_count").get<std::size_t>()
              << "; requested profile: " << (report.at("ok").get<bool>() ? "PASS" : "FAIL") << '\n';
}
auto run(const Arguments& arguments) -> int {
    if (arguments.has("--version")) {
        std::cout << version << '\n';
        return 0;
    }
    if (arguments.has("--help") || arguments.has("-h") || arguments.positional.empty()) {
        help(arguments);
        return 0;
    }
    cppe::check_report_paths(arguments);
    const auto current = context(arguments);
    const auto& command = arguments.positional.front();
    if (arguments.has("--agent") && arguments.get("--agent") != "codex" &&
        arguments.get("--agent") != "claude" && arguments.get("--agent") != "portable") {
        throw std::invalid_argument("Agent must be codex, claude or portable");
    }
    if ((command == "port" || command == "eval") && arguments.positional.size() < 2) {
        throw std::invalid_argument("Choose an action. See cppe " + command + " --help");
    }
    if (command == "asm") {
        return cppe::assembly_cli(current, arguments);
    }
    if (command == "eval") {
        const auto& action = arguments.positional.at(1);
        if (action == "list") {
            arguments.validate({"--json"}, 2, 2);
            Json records = Json::array();
            for (const auto& task : cppe::tasks()) {
                if (!arguments.has("--json")) {
                    std::cout << task.id << ": required features = " << Json(task.features).dump() << '\n';
                }
                records.push_back(Json{{"task", task.id}, {"required_features", task.features}});
            }
            emit(arguments, records);
            return 0;
        }
        if (action == "prepare") {
            arguments.validate({"--agent", "--json"}, 4, 4);
            const auto directory = cppe::path_from(arguments.positional[3]);
            std::cout << cppe::prepare(current, cppe::select_task(arguments.positional[2]), directory,
                                       arguments.get("--agent"))
                             .dump(2)
                      << '\n';
            if (!arguments.has("--json")) {
                std::cout << "Task: " << cppe::path_text(cppe::resolved(directory) / "TASK.md") << '\n';
            }
            return 0;
        }
        if (action != "grade") {
            throw std::invalid_argument("Expected eval list, prepare or grade");
        }
        arguments.validate({"--cxx", "--build-type", "--sanitize", "--timeout", "--json", "--output"}, 4, 4);
        if (arguments.many("--cxx").size() > 1) {
            throw std::invalid_argument("eval grade accepts one --cxx");
        }
        const auto output = [](std::string_view line) -> void { std::cout << line << '\n'; };
        const std::optional<cppe::Log> log =
            arguments.has("--json") ? std::optional<cppe::Log>{} : cppe::Log(output);
        const auto report = cppe::evaluate(
            current, cppe::select_task(arguments.positional[2]), cppe::path_from(arguments.positional[3]),
            arguments.get("--cxx", "g++"), arguments.get("--build-type", "Release"),
            arguments.has("--sanitize"), positive_timeout(arguments, 300), log);
        emit(arguments, report);
        if (!arguments.has("--json")) {
            std::cout << "Artifact evaluation: " << report.at("status").get<std::string>() << '\n';
        }
        return report.at("exit_code").get<int>();
    }
    if (command == "port") {
        const auto& action = arguments.positional[1];
        if (action == "example") {
            arguments.validate({"--agent", "--library"}, 3, 3);
            std::cout << cppe::ledger_example(current, cppe::path_from(arguments.positional[2]),
                                              arguments.has("--library"), arguments.get("--agent"))
                             .dump(2)
                      << '\n';
            return 0;
        }
        if (action == "check") {
            arguments.validate({"--json", "--output", "--html", "--candidate"}, 3, 3);
        } else if (action == "bench") {
            arguments.validate({"--json", "--output", "--html", "--candidate", "--runs", "--warmup"}, 3, 3);
        } else {
            throw std::invalid_argument("Expected port example, check or bench");
        }
        std::optional<cppe::fs::path> replacement;
        if (arguments.has("--candidate")) {
            replacement = cppe::path_from(arguments.get("--candidate"));
        }
        const auto report = cppe::run_port(current, cppe::path_from(arguments.positional[2]),
                                           action == "bench", integer_option(arguments, "--runs", 7),
                                           integer_option(arguments, "--warmup", 1), replacement);
        cppe::save_reports(current, arguments, report);
        if (!arguments.has("--json")) {
            for (const auto& test : report.at("cases").as_array()) {
                std::cout << test.at("id").get<std::string>() << ": " << test.at("status").get<std::string>()
                          << '\n';
            }
            for (const auto& test : report.at("benchmarks").as_array()) {
                if (const auto ratio = test.find("median_paired_ratio")) {
                    std::cout << test.at("id").get<std::string>() << " paired reference/candidate median "
                              << ratio->get<double>() << '\n';
                    if (test.at("order_reversal").get<bool>()) {
                        std::cout << "  AB and BA favor different implementations. Repeat before choosing.\n";
                    }
                }
            }
            std::cout << "Port evidence: " << report.at("status").get<std::string>() << '\n';
        }
        return report.at("exit_code").get<int>();
    }
    if (command == "verify") {
        arguments.validate(
            {"--cxx", "--build-type", "--build-dir", "--sanitize", "--timeout", "--json", "--output"}, 1, 2);
        if (arguments.many("--cxx").size() > 1) {
            throw std::invalid_argument("verify accepts one --cxx");
        }
        const auto output = [](std::string_view line) -> void { std::cout << line << '\n'; };
        const std::optional<cppe::Log> log =
            arguments.has("--json") ? std::optional<cppe::Log>{} : cppe::Log(output);
        const std::optional<cppe::fs::path> build =
            arguments.has("--build-dir") ? std::optional{cppe::path_from(arguments.get("--build-dir"))}
                                         : std::nullopt;
        const auto report = cppe::verify(
            current, cppe::path_from(arguments.positional.size() == 2 ? arguments.positional[1] : "."),
            arguments.get("--cxx", "g++"), arguments.get("--build-type", "Debug"),
            arguments.has("--sanitize"), build, positive_timeout(arguments, 300), log);
        emit(arguments, report);
        if (!arguments.has("--json")) {
            std::cout << "Evidence: " << report.at("build_dir").get<std::string>() << "/verification.json\n";
        }
        return report.at("exit_code").get<int>();
    }
    if (command == "doctor" || command == "compare") {
        arguments.validate({"--cxx", "--require", "--timeout", "--required-only", "--json", "--output"}, 1,
                           1);
        const auto timeout = positive_timeout(arguments, 180);
        auto compilers = arguments.many("--cxx");
        if (command == "doctor") {
            if (compilers.size() > 1) {
                throw std::invalid_argument("doctor accepts one --cxx");
            }
            const auto report =
                cppe::doctor(current, compilers.empty() ? "g++" : compilers.front(),
                             arguments.many("--require"), timeout, !arguments.has("--required-only"));
            emit(arguments, report);
            if (!arguments.has("--json")) {
                show_doctor(report);
            }
            return report.at("ok").get<bool>() ? 0 : 1;
        }
        if (compilers.size() < 2) {
            throw std::invalid_argument("compare requires at least two --cxx compiler paths");
        }
        Json reports = Json::array(), errors = Json::array();
        for (const auto& compiler : compilers) {
            try {
                reports.push_back(cppe::doctor(current, compiler, arguments.many("--require"), timeout,
                                               !arguments.has("--required-only")));
            } catch (const std::exception& error) {
                errors.push_back(Json{{"compiler", compiler}, {"error", error.what()}});
            }
        }
        auto ranked = cppe::rank_compilers(std::move(reports));
        const Json recommended = !ranked.empty() && ranked[std::size_t{0}].at("ok").get<bool>()
                                     ? ranked[std::size_t{0}].at("compiler")
                                     : Json(nullptr);
        const Json report{
            {"schema_version", 1}, {"recommended", recommended}, {"ranking", ranked}, {"errors", errors}};
        emit(arguments, report);
        if (!arguments.has("--json")) {
            for (const auto& compiler : ranked.as_array()) {
                show_doctor(compiler);
            }
            for (const auto& error : errors.as_array()) {
                std::cout << "UNAVAILABLE " << error.at("compiler").get<std::string>() << ": "
                          << error.at("error").get<std::string>() << '\n';
            }
            std::cout << "Recommended for the requested profile: "
                      << (recommended.is_null() ? "none" : recommended.get<std::string>()) << '\n';
        }
        return recommended.is_null() ? 1 : 0;
    }
    if (command == "features") {
        arguments.validate({"--source", "--json", "--output"}, 1, 2);
        const auto report =
            cppe::feature_search(current, arguments.positional.size() == 2 ? arguments.positional[1] : "",
                                 arguments.has("--source"));
        emit(arguments, report);
        if (!arguments.has("--json")) {
            for (const auto& item : report.at("features").as_array()) {
                std::cout << item.at("id").get<std::string>() << " (C++" << item.at("standard").get<int>()
                          << "): " << item.at("title").get<std::string>() << '\n'
                          << "  " << item.at("use_when").get<std::string>()
                          << "\n  Caveat: " << item.at("caveat").get<std::string>()
                          << "\n  Source: " << item.at("source_url").get<std::string>() << '\n';
                if (arguments.has("--source")) {
                    std::cout << item.at("source").get<std::string>();
                }
            }
        }
        return report.at("features").empty() ? 1 : 0;
    }
    if (command == "init") {
        arguments.validate({"--name", "--require", "--agent"}, 2, 2);
        if (!arguments.has("--name")) {
            throw std::invalid_argument("init requires --name NAME");
        }
        const auto root = cppe::path_from(arguments.positional[1]);
        auto required = arguments.many("--require");
        required.insert(required.begin(), "checked_add");
        cppe::init_project(current, root, arguments.get("--name"), cppe::unique(std::move(required)));
        if (arguments.has("--agent")) {
            cppe::install_skill(current, root, arguments.get("--agent"));
        }
        std::cout << "Created " << cppe::path_text(cppe::resolved(root))
                  << ". Run cppe verify <project> --cxx /path/to/g++.\n";
        return 0;
    }
    if (command == "install") {
        arguments.validate({"--project", "--agent"}, 1, 1);
        if (!arguments.has("--project")) {
            throw std::invalid_argument("install requires --project PATH");
        }
        std::cout << "Installed "
                  << cppe::path_text(cppe::install_skill(current, cppe::path_from(arguments.get("--project")),
                                                         arguments.get("--agent", "portable")))
                  << '\n';
        return 0;
    }
    if (command == "lint") {
        arguments.validate({"--strict", "--json", "--output"}, 1, 2);
        auto report =
            cppe::lint(cppe::path_from(arguments.positional.size() == 2 ? arguments.positional[1] : "."));
        if (arguments.has("--strict") && !report.at("findings").empty()) {
            report["ok"] = false;
        }
        emit(arguments, report);
        if (!arguments.has("--json")) {
            for (const auto& finding : report.at("findings").as_array()) {
                std::cout << finding.at("path").get<std::string>() << ':'
                          << finding.at("line").get<std::size_t>() << ": "
                          << finding.at("severity").get<std::string>() << ' '
                          << finding.at("rule").get<std::string>() << ": "
                          << finding.at("message").get<std::string>() << '\n';
            }
            std::cout << report.at("files_scanned").get<std::size_t>() << " source files scanned; "
                      << report.at("findings").size() << " findings; " << report.at("boundaries").size()
                      << " explicit boundary files.\n";
            if (!report.at("files_scanned").get<std::size_t>()) {
                std::cout << "No C++ files found; this is not a passing check.\n";
            }
        }
        return report.at("ok").get<bool>() ? 0 : 1;
    }
    throw std::invalid_argument("Unknown native command: " + command);
}
}

auto main(int argc, char* argv[]) -> int {
    if (!cppe::configure_binary_io()) {
        return 2;
    }
    try {
        return run(parse(cppe::native_arguments(argc, argv)));
    } catch (const std::exception& error) {
        std::cerr << "cppe: " << error.what() << '\n';
        return 2;
    }
}
