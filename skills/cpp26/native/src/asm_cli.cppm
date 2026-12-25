export module cppe.asm_cli;
import std;
import cppe.common;
import cppe.arguments;
import cppe.assembly;
import cppe.mca;
import cppe.benchmark;
import cppe.sweep;

namespace cppe {
auto show_code(const Json& report, bool listing) -> void {
    for (const auto side : {"baseline", "candidate"}) {
        if (!report.contains(side)) {
            continue;
        }
        const auto& code = report.at(side);
        const auto& metrics = code.at("metrics");
        std::cout << side << "  " << code.at("symbol").get<std::string>() << "\n  "
                  << metrics.at("instructions").dump() << " instructions, " << metrics.at("bytes").dump()
                  << " bytes, " << metrics.at("calls").dump() << " calls, "
                  << metrics.at("conditional_branches").dump() << " conditional branches\n";
    }
    if (listing) {
        if (const auto comparison = report.find("comparison")) {
            const auto diff = comparison->at("diff").get<Strings>();
            std::cout << (diff.empty() ? "No instruction text changes." : join(diff, "\n")) << '\n';
        } else {
            for (const auto& instruction : report.at("candidate").at("instructions").as_array()) {
                std::cout << "  +0x" << hex(instruction.at("offset").get<std::uint64_t>(), 4) << "  "
                          << instruction.at("bytes").get<std::string>() << "\t"
                          << instruction.at("display").get<std::string>() << '\n';
            }
        }
        int index{};
        for (const auto& edge : report.at("candidate").at("back_edges").as_array()) {
            std::cout << "  back edge " << ++index << "  +0x" << hex(edge.at("end").get<std::uint64_t>(), 1)
                      << " -> +0x" << hex(edge.at("start").get<std::uint64_t>(), 1) << '\n';
        }
    }
    for (const auto& check : report.at("checks").as_array()) {
        std::cout << (check.at("ok").get<bool>() ? "  PASS  " : "  FAIL  ")
                  << check.at("rule").get<std::string>() << ' '
                  << check.value("mnemonic", check.value("metric", "")) << " ("
                  << check.value("count", check.value("actual", 0)) << ")\n";
    }
    if (const auto model = report.find("model")) {
        std::cout << "  llvm-mca " << model->at("cpu").get<std::string>() << " loop "
                  << model->at("loop").dump() << ", modeled reciprocal throughput "
                  << model->at("summary").at("BlockRThroughput").dump() << " cycles per iteration\n";
    }
    if (listing) {
        std::cout << "Static instruction counts do not measure elapsed time.\n";
    }
}

auto code_checks(const Arguments& args) -> assembly::Checks {
    assembly::Checks checks{args.many("--require"), args.many("--forbid"), args.many("--sequence"), {}};
    for (const auto& [flag, metric] : std::array<std::pair<std::string_view, std::string_view>, 3>{
             {{"--max-instructions", "instructions"},
              {"--max-branches", "conditional_branches"},
              {"--max-bytes", "bytes"}}}) {
        if (args.has(flag)) {
            checks.limits[std::string(metric)] = integer_option(args, flag, 0);
        }
    }
    return checks;
}

auto inspect_binary(const Arguments& args, const fs::path& path) -> Json {
    const auto objdump = args.get("--objdump", "objdump");
    const auto timeout = positive_timeout(args, 30);
    if (args.positional[1] == "list") {
        args.validate({"--objdump", "--timeout", "--json", "--output", "--filter"}, 3, 3);
        return assembly::Artifact(path, objdump, timeout).list(args.get("--filter"));
    }
    args.validate({"--objdump", "--timeout", "--json", "--output", "--symbol", "--baseline",
                   "--baseline-symbol", "--require", "--forbid", "--sequence", "--max-bytes",
                   "--max-instructions", "--max-branches", "--loop", "--mca-cpu", "--llvm-mca", "--html"},
                  3, 3);
    if (!args.has("--symbol")) {
        throw std::invalid_argument("asm inspect requires --symbol");
    }
    if (args.has("--loop") != args.has("--mca-cpu") || (args.has("--llvm-mca") && !args.has("--loop"))) {
        throw std::invalid_argument("Supply both --loop and --mca-cpu for llvm-mca modeling");
    }
    const auto checks = code_checks(args);
    const assembly::Artifact image(path, objdump, timeout);
    std::optional<assembly::Artifact> other;
    if (args.has("--baseline")) {
        other.emplace(path_from(args.get("--baseline")), objdump, timeout);
    }
    auto report = assembly::report(image, args.get("--symbol"), checks, other ? &*other : nullptr,
                                   args.get("--baseline-symbol"));
    if (args.has("--loop")) {
        report["model"] =
            assembly::model_loop(report.at("candidate"), integer_option(args, "--loop", 0),
                                 args.get("--mca-cpu"), args.get("--llvm-mca", "llvm-mca"), timeout);
    }
    return report;
}

auto show_benchmark(const Json& report) -> void {
    if (!report.at("ok").get<bool>()) {
        if (const auto assembly = report.find("assembly")) {
            show_code(*assembly, false);
        }
        std::cout << report.value("error", "Benchmark blocked") << '\n';
        return;
    }
    show_code(report.at("assembly"), false);
    std::cout << report.at("cases").dump() << " checked cases. All timed results validated.\n";
    for (const auto& test : report.at("benchmarks").as_array()) {
        std::cout << test.at("id").get<std::string>() << "  " << std::setprecision(5)
                  << test.at("baseline").at("median_ns_per_call").get<double>() << " -> "
                  << test.at("candidate").at("median_ns_per_call").get<double>() << " ns/call, paired "
                  << test.at("median_paired_ratio").get<double>() << "x, faster in "
                  << test.at("candidate_faster_pairs").dump() << '/' << report.at("runs").dump() << '\n';
        if (test.at("order_reversal").get<bool>()) {
            std::cout << "  AB and BA favor different implementations. Repeat before choosing.\n";
        }
    }
    std::cout << report.at("scope").get<std::string>() << '\n';
}

export auto assembly_cli(const Context& context, const Arguments& args) -> int {
    if (args.positional.size() != 3) {
        throw std::invalid_argument("Expected asm ACTION PATH. See cppe asm --help");
    }
    const auto& action = args.positional[1];
    const auto path = path_from(args.positional[2]);
    check_report_paths(args);
    Json result;
    if (action == "example") {
        args.validate({"--agent", "--json"}, 3, 3);
        std::cout << bench::example(context, path, args.get("--agent")).dump(2) << '\n';
        return 0;
    } else if (action == "list" || action == "inspect") {
        result = inspect_binary(args, path);
    } else if (action == "bench" || action == "sweep") {
        std::set<std::string> allowed{"--cxx",
                                      "--objdump",
                                      "--timeout",
                                      "--runs",
                                      "--warmup",
                                      "--output",
                                      "--json",
                                      "--html",
                                      "--require",
                                      "--forbid",
                                      "--sequence",
                                      "--max-bytes",
                                      "--max-instructions",
                                      "--max-branches"};
        if (action == "sweep") {
            allowed.insert({"--profile", "--variant", "--source"});
        } else {
            allowed.insert("--build-dir");
        }
        args.validate(allowed, 3, 3);
        if (args.many("--cxx").size() > 1) {
            throw std::invalid_argument("Select one --cxx per benchmark");
        }
        bench::Options options;
        options.checks = code_checks(args);
        options.compiler = args.get("--cxx", "g++");
        options.objdump = args.get("--objdump", "objdump");
        options.timeout = positive_timeout(args, 300);
        options.runs = integer_option(args, "--runs", 11);
        options.warmup = integer_option(args, "--warmup", 2);
        if (args.has("--build-dir")) {
            options.build = path_from(args.get("--build-dir"));
        }
        result = action == "bench"
                     ? bench::run(context, path, options)
                     : bench::sweep(context, path, options, args.get("--source", "src/total.cpp"),
                                    args.many("--variant"), args.many("--profile"));
    } else {
        throw std::invalid_argument("Unknown asm action: " + action);
    }
    save_reports(context, args, result);
    if (args.has("--json")) {
        return result.at("exit_code").get<int>();
    }
    if (action == "list") {
        const auto& entries = result.at("symbols").as_array();
        for (const auto& item : entries) {
            std::cout << item.at("name").get<std::string>() << '\n';
        }
        std::cout << entries.size() << " matching functions\n";
    } else if (action == "inspect") {
        show_code(result, true);
    } else if (action == "bench") {
        show_benchmark(result);
    } else {
        for (const auto& trial : result.at("trials").as_array()) {
            std::cout << '\n'
                      << trial.at("implementation").get<std::string>() << " / "
                      << trial.at("profile").get<std::string>() << '\n';
            show_benchmark(trial.at("result"));
        }
        for (const auto& row : result.at("tradeoffs").as_array()) {
            std::cout << "\nSize and time tradeoffs for " << row.at("id").get<std::string>() << '\n';
            for (const auto& point : row.at("frontier").as_array()) {
                const auto& trial = result.at("trials")[point.at("trial").get<std::size_t>()];
                std::cout << "  " << trial.at("implementation").get<std::string>() << " / "
                          << trial.at("profile").get<std::string>() << "  " << point.at("bytes").dump()
                          << " bytes, " << point.at("median_ns_per_call").get<double>() << " ns/call, MAD "
                          << point.at("mad_ns_per_call").get<double>() << " ns\n";
            }
        }
        std::cout << result.at("code_groups").size() << " distinct successful code hashes. "
                  << result.at("scope").get<std::string>() << '\n';
    }
    return result.at("exit_code").get<int>();
}
}
