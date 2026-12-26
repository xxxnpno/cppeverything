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
        if (code.value("extent_source", "") == "pe-pdata") {
            std::cout << "  Windows x64 unwind range (.pdata), " << code.at("trailing_nop_bytes").dump()
                      << " trailing alignment bytes excluded.\n";
        }
        if (const auto parts = code.find("cold_fragments")) {
            std::cout << "  Entry " << code.at("entry_metrics").at("bytes").dump()
                      << " bytes. Total includes " << parts->size() << " cold fragment(s).\n";
        }
    }
    if (listing) {
        if (const auto comparison = report.find("comparison")) {
            const auto diff = comparison->at("diff").get<Strings>();
            std::cout << (diff.empty() ? "No instruction text changes." : join(diff, "\n")) << '\n';
        } else {
            const auto print = [](const Json& part) {
                for (const auto& instruction : part.at("instructions").as_array()) {
                    std::cout << "  +0x" << hex(instruction.at("offset").get<std::uint64_t>(), 4) << "  "
                              << instruction.at("bytes").get<std::string>() << "\t"
                              << instruction.at("display").get<std::string>() << '\n';
                }
            };
            const auto& code = report.at("candidate");
            print(code);
            if (const auto parts = code.find("cold_fragments")) {
                for (const auto& part : parts->as_array()) {
                    std::cout << "  Cold fragment  " << part.at("symbol").get<std::string>() << '\n';
                    print(part);
                }
            }
        }
        int index{};
        for (const auto& edge : report.at("candidate").at("back_edges").as_array()) {
            const auto& span = edge.at("metrics");
            std::cout << "  back edge " << ++index << "  +0x" << hex(edge.at("end").get<std::uint64_t>(), 1)
                      << " -> +0x" << hex(edge.at("start").get<std::uint64_t>(), 1) << "  static span "
                      << span.at("instructions").dump() << " instructions, " << span.at("bytes").dump()
                      << " bytes, " << span.at("calls").dump() << " calls\n";
        }
    }
    for (const auto& check : report.at("checks").as_array()) {
        std::cout << (check.at("ok").get<bool>() ? "  PASS  " : "  FAIL  ")
                  << check.at("rule").get<std::string>() << ' '
                  << check.value("mnemonic", check.value("metric", "")) << " ("
                  << check.value("count", check.value("actual", 0)) << ")\n";
    }
    if (const auto model = report.find("model")) {
        const auto throughput = model->at("summary").at("BlockRThroughput").get<double>();
        std::cout << "  llvm-mca " << model->at("cpu").get<std::string>() << " loop "
                  << model->at("loop").dump() << ", modeled reciprocal throughput " << throughput
                  << (throughput == 1 ? " cycle" : " cycles") << " per iteration\n";
        std::cout << "  offset    uops   latency   cycles/op   instruction\n";
        for (const auto& item : model->at("instructions").as_array()) {
            const auto value = [&](std::string_view key) {
                return item.at(key).is_null() ? std::string("-") : item.at(key).dump();
            };
            std::cout << std::format(
                "  +0x{:<6} {:>5} {:>9} {:>11}   {}\n", hex(item.at("offset").get<std::uint64_t>(), 2),
                value("uops"), value("latency"), value("throughput"), item.at("asm").get<std::string>());
        }
        if (!model->at("resources").empty()) {
            std::cout << "  Modeled resource pressure in cycles per iteration\n";
            for (const auto& resource : model->at("resources").as_array()) {
                std::cout << "    " << resource.at("name").get<std::string>() << "  "
                          << resource.at("cycles").get<double>() << '\n';
            }
        }
        std::cout << "  " << model->at("scope").get<std::string>() << '\n';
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

auto trial_name(const Json& trials, std::size_t index, bool full_path = false) -> std::string {
    const auto& trial = trials[index];
    const auto file = path_from(trial.at("implementation").get<std::string>());
    return "Trial " + std::to_string(index) + "  " + path_text(full_path ? file : file.filename()) + " / " +
           trial.at("profile").get<std::string>();
}

auto show_selection(const Json& report) -> void {
    const auto& selection = report.at("selection");
    const auto& trials = report.at("trials");
    const auto rounds = report.at("rounds").get<int>();
    std::cout << "\nComparison over " << rounds << (rounds == 1 ? " round\n" : " rounds\n");
    if (selection.at("status").get<std::string>() != "compared") {
        std::cout << "No recommendation (" << selection.at("status").get<std::string>() << ").\n";
        return;
    }
    const auto minimum = selection.at("min_gain_percent").get<int>();
    const auto threshold =
        minimum ? "save at least " + std::to_string(minimum) + "%" : "reduce time per call";
    std::cout
        << "Original  " << trial_name(trials, 0) << ". A change must " << threshold
        << " in every round and across all samples.\n"
        << "Each call order must pass on both median round and pooled savings before display rounding.\n";
    for (const auto& row : selection.at("workloads").as_array()) {
        const auto choice = row.at("preferred_trial").get<std::size_t>();
        std::cout << row.at("id").get<std::string>() << "  "
                  << (choice ? "prefer " + trial_name(trials, choice) : "keep original") << '\n';
        for (const auto& item : row.at("comparisons").as_array()) {
            std::cout << "  " << trial_name(trials, item.at("trial").get<std::size_t>()) << "  "
                      << item.at("reason").get<std::string>() << ", pooled saving "
                      << item.at("pooled_gain_percent").get<double>() << "%, median round "
                      << item.at("median_gain_percent").get<double>() << "%, worst round "
                      << item.at("worst_gain_percent").get<double>() << "%, median AB/BA "
                      << item.at("ab_gain_percent").get<double>() << "%/"
                      << item.at("ba_gain_percent").get<double>() << "%, pooled AB/BA "
                      << item.at("pooled_ab_gain_percent").get<double>() << "%/"
                      << item.at("pooled_ba_gain_percent").get<double>() << "%\n";
        }
    }
    if (selection.at("all_workloads").empty()) {
        std::cout << "No change qualified on every workload.\n";
    }
    for (const auto& index : selection.at("all_workloads").as_array()) {
        std::cout << "Qualified on every workload  " << trial_name(trials, index.get<std::size_t>()) << '\n';
    }
}

export auto assembly_cli(const Context& context, const Arguments& args) -> int {
    if (args.positional.size() != 3) {
        throw std::invalid_argument("Expected asm ACTION PATH. See cppe asm --help");
    }
    const auto& action = args.positional[1];
    const auto path = path_from(args.positional[2]);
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
            allowed.insert({"--profile", "--variant", "--source", "--rounds", "--min-gain"});
            if (args.has("--min-gain") && integer_option(args, "--rounds", 4) == 1) {
                throw std::invalid_argument("--min-gain requires a repeated sweep");
            }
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
        result =
            action == "bench"
                ? bench::run(context, path, options)
                : bench::sweep(context, path, options, args.get("--source", "src/total.cpp"),
                               args.many("--variant"), args.many("--profile"),
                               integer_option(args, "--rounds", 4), integer_option(args, "--min-gain", 3));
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
        const auto& trials = result.at("trials");
        for (std::size_t index{}; index < trials.size(); ++index) {
            const auto& measurement = trials[index].at("result");
            std::cout << '\n' << trial_name(trials, index, true) << '\n';
            if (measurement.contains("failed_round")) {
                std::cout << "Timing stopped in round " << measurement.at("failed_round").dump() << ".\n";
            }
            show_benchmark(measurement);
        }
        for (const auto& row : result.at("tradeoffs").as_array()) {
            std::cout << "\nSize and time tradeoffs for " << row.at("id").get<std::string>() << '\n';
            for (const auto& point : row.at("frontier").as_array()) {
                std::cout << "  " << trial_name(trials, point.at("trial").get<std::size_t>()) << "  "
                          << point.at("bytes").dump() << " bytes, "
                          << point.at("median_ns_per_call").get<double>() << " ns/call, MAD "
                          << point.at("mad_ns_per_call").get<double>() << " ns\n";
            }
        }
        show_selection(result);
        std::cout << result.at("code_groups").size() << " distinct successful code hashes. "
                  << result.at("scope").get<std::string>() << '\n';
    }
    return result.at("exit_code").get<int>();
}
}
