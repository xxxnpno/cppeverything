export module cppe.mca;
import std;
import cppe.common;
import cppe.disassembly;

namespace cppe::assembly {
auto repeated_string(std::string_view bytes) -> bool {
    // F2 and F3 can also be mandatory SIMD prefixes. Inspect the first
    // opcode after legacy and REX prefixes, never an operand or displacement.
    constexpr std::string_view prefixes[]{"26", "2e", "36", "3e", "64", "65", "66", "67", "f0"};
    constexpr std::string_view strings[]{"6c", "6d", "6e", "6f", "a4", "a5", "a6",
                                         "a7", "aa", "ab", "ac", "ad", "ae", "af"};
    bool repeat{};
    for (auto part : bytes | std::views::split(' ')) {
        const auto byte = std::string_view(part);
        if (byte == "f2" || byte == "f3") {
            repeat = true;
        } else if (!byte.starts_with('4') && !std::ranges::contains(prefixes, byte)) {
            return repeat && std::ranges::contains(strings, byte);
        }
    }
    return false;
}
}

export namespace cppe::assembly {
auto loop_source(const Json& code, int loop) -> std::pair<std::string, std::size_t> {
    const auto& edges = code.at("back_edges");
    if (loop < 1 || static_cast<std::size_t>(loop) > edges.size()) {
        throw std::invalid_argument("Select a back edge from 1 through " + std::to_string(edges.size()) +
                                    " from asm inspect");
    }
    const auto& edge = edges[static_cast<std::size_t>(loop - 1)];
    const auto start = edge.at("start").get<std::int64_t>(), end = edge.at("end").get<std::int64_t>();
    std::string source = ".intel_syntax noprefix\n.Lrepeat:\n";
    std::size_t count{};
    for (const auto& item : code.at("instructions").as_array()) {
        const auto offset = item.at("offset").get<std::int64_t>();
        if (offset < start || offset > end) {
            continue;
        }
        auto line = item.at("asm").get<std::string>();
        line = trim(line.substr(0, line.find('#')));
        const auto kind = item.at("kind").get<std::string>();
        const auto mnemonic = item.at("mnemonic").get<std::string>();
        if (repeated_string(item.at("bytes").get<std::string>())) {
            throw std::invalid_argument("Cannot model the implicit repetitions of a string instruction");
        }
        if ((kind == "conditional" || kind == "jump") && !line.starts_with(mnemonic + " ")) {
            // Rewriting e.g. addr32 loop would change which counter register is used.
            throw std::invalid_argument("Cannot preserve a prefixed branch in the selected loop");
        }
        if (offset == end) {
            line = mnemonic + " .Lrepeat";
        } else if (kind == "conditional" && item.contains("target_offset")) {
            const auto target = item.at("target_offset").get<std::int64_t>();
            if (start <= target && target <= end) {
                throw std::invalid_argument(
                    "Region contains internal control flow. Select a simple inner loop.");
            }
            line = mnemonic + " .Lexit";
        } else if (kind != "other") {
            throw std::invalid_argument("Cannot model " + mnemonic + " inside a linear path");
        }
        // Never send symbol text, comments or arbitrary directives to the assembler.
        constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
        if (line.empty() || !letters.contains(line.front()) ||
            line.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_., +*[]{}:-") != line.npos) {
            throw std::invalid_argument("Unsupported operand in selected loop: " + line.substr(0, 120));
        }
        source += line + '\n';
        ++count;
    }
    if (!count) {
        throw std::invalid_argument("Selected loop contains no instructions");
    }
    return {source + ".Lexit:\n", count};
}

auto model_loop(const Json& code, int loop, const std::string& cpu, std::string_view program, double timeout)
    -> Json {
    if (cpu.empty() || cpu == "native" || cpu == "help" || cpu.starts_with('-') || cpu.starts_with('_') ||
        cpu.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
            cpu.npos) {
        throw std::invalid_argument("Specify an explicit LLVM scheduling model such as skylake");
    }
    const auto [source, count] = loop_source(code, loop);
    const auto tool = path_text(tool_path(program));
    std::string version = "unknown";
    for (const auto& line : split(tool_output({tool, "--version"}, timeout), '\n')) {
        if (line.contains("version")) {
            version = trim(line);
            break;
        }
    }
    const Strings args{tool,
                       "-mtriple=x86_64",
                       "-mcpu=" + cpu,
                       "-iterations=100",
                       "-json",
                       "-output-asm-variant=1",
                       "-instruction-info=false",
                       "-resource-pressure=false"};
    const auto data = parse_json(tool_output(args, timeout, source));
    const auto& regions = data.at("CodeRegions").as_array();
    if (regions.size() != 1) {
        throw std::invalid_argument("Expected one llvm-mca region");
    }
    const auto& region = regions.front();
    const auto& summary = region.at("SummaryView");
    if (data.at("TargetInfo").at("CPUName").get<std::string>() != cpu ||
        summary.at("Iterations").get<int>() != 100 || region.at("Instructions").as_array().size() != count ||
        summary.at("Instructions").get<std::size_t>() != count * 100 ||
        summary.at("BlockRThroughput").get<double>() <= 0.) {
        throw std::invalid_argument("llvm-mca did not model the requested CPU and complete instruction path");
    }
    return {{"tool", tool},
            {"version", version},
            {"command", args},
            {"cpu", cpu},
            {"loop", loop},
            {"input", source},
            {"summary", summary},
            {"scope", "Scheduling estimate for one fall-through path with exits not taken. Excludes real "
                      "branch prediction, cache misses and wall time."}};
}
}
