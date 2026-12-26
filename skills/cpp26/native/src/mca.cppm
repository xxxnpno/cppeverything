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

auto nonnegative(const Json& value) -> double {
    const auto number = value.get<double>();
    if (!std::isfinite(number) || number < 0.) {
        throw std::invalid_argument("Invalid llvm-mca scheduling metric");
    }
    return number;
}

auto instruction_metric(const Json& row, std::string_view key) -> Json {
    const auto field = row.find(key);
    if (!field || field->is_null()) {
        return nullptr;
    }
    // InstructionInfoView writes a missing reciprocal throughput as zero.
    // Zero latency, in contrast, is valid for instructions such as xor eax,eax.
    if (key == "RThroughput") {
        const auto cycles = nonnegative(*field);
        return cycles == 0. ? Json(nullptr) : Json(cycles);
    }
    const auto value = field->get<std::int64_t>();
    if (key == "Latency") {
        // A negative scheduling latency can reach the unsigned JSON field.
        if (value == -1 || value == std::numeric_limits<std::uint32_t>::max()) {
            return nullptr;
        }
        return field->get<std::uint32_t>();
    }
    // MCSchedClassDesc reserves the top two 13-bit values for variant
    // and invalid scheduling classes.
    if (value == 8190 || value == 8191) {
        return nullptr;
    }
    if (value < 0 || value > 8191) {
        throw std::invalid_argument("Invalid llvm-mca micro-op count");
    }
    return value;
}

auto resource_name(std::string name) -> std::string {
    // LLVM 19's PipelinePrinter appends a raw unit byte after the dot
    // for multi-unit resources, e.g. Zn4Load followed by ".\u0000".
    if (name.size() >= 3 && name[name.size() - 2] == '.' && static_cast<unsigned char>(name.back()) < 32) {
        const auto unit = static_cast<unsigned char>(name.back());
        name.pop_back();
        name += std::to_string(unit);
    }
    if (name.empty() ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") !=
            name.npos) {
        throw std::invalid_argument("Invalid llvm-mca resource name");
    }
    return name;
}

auto resource_totals(const Json& target, const Json& region, std::size_t count) -> Json {
    struct Resource {
        std::string name;
        double cycles{};
        bool used{};
    };
    std::vector<Resource> resources;
    std::set<std::string> names;
    for (const auto& raw : target.at("Resources").as_array()) {
        auto name = resource_name(raw.get<std::string>());
        if (!names.insert(name).second) {
            throw std::invalid_argument("Duplicate llvm-mca resource name");
        }
        resources.push_back({std::move(name)});
    }
    // ResourcePressureView emits a sparse matrix with one extra row.
    // Row count already contains the average cycles per iteration.
    std::set<std::pair<std::size_t, std::size_t>> seen;
    for (const auto& row : region.at("ResourcePressureView").at("ResourcePressureInfo").as_array()) {
        const auto index = row.at("InstructionIndex").get<std::size_t>();
        const auto unit = row.at("ResourceIndex").get<std::size_t>();
        const auto cycles = nonnegative(row.at("ResourceUsage"));
        if (index > count || unit >= resources.size() || !seen.emplace(index, unit).second) {
            throw std::invalid_argument("Invalid llvm-mca resource pressure index");
        }
        auto& resource = resources[unit];
        if (index == count) {
            resource.cycles = cycles;
        } else if (cycles > 0.) {
            resource.used = true;
        }
    }
    std::ranges::sort(resources, [](const Resource& a, const Resource& b) {
        return a.cycles == b.cycles ? a.name < b.name : a.cycles > b.cycles;
    });
    Json totals = Json::array();
    for (const auto& resource : resources) {
        if (resource.cycles > 0.) {
            totals.push_back(Json{{"name", resource.name}, {"cycles", resource.cycles}});
        } else if (resource.used) {
            throw std::invalid_argument("Missing llvm-mca resource pressure total");
        }
    }
    return totals;
}
}

export namespace cppe::assembly {
auto loop_source(const Json& code, int loop, Json* selected = nullptr)
    -> std::pair<std::string, std::size_t> {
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
        if (selected) {
            auto display = item.at("display").get<std::string>();
            display = trim(display.substr(0, display.find_first_of("#<")));
            selected->push_back(Json{{"offset", item.at("offset")}, {"asm", std::move(display)}});
        }
        ++count;
    }
    if (!count) {
        throw std::invalid_argument("Selected loop contains no instructions");
    }
    return {source + ".Lexit:\n", count};
}

auto model_estimates(const Json& data, std::string_view cpu, Json selected) -> Json {
    const auto& regions = data.at("CodeRegions").as_array();
    if (regions.size() != 1) {
        throw std::invalid_argument("Expected one llvm-mca region");
    }
    const auto& region = regions.front();
    const auto& target = data.at("TargetInfo");
    const auto& summary = region.at("SummaryView");
    const auto& instructions = region.at("Instructions").as_array();
    const auto& info = region.at("InstructionInfoView").at("InstructionList").as_array();
    const auto count = selected.as_array().size();
    if (!count || target.at("CPUName").get<std::string>() != cpu ||
        summary.at("Iterations").get<int>() != 100 || instructions.size() != count || info.size() != count ||
        summary.at("Instructions").get<std::size_t>() != count * 100 ||
        nonnegative(summary.at("BlockRThroughput")) == 0.) {
        throw std::invalid_argument("llvm-mca did not model the requested CPU and complete instruction path");
    }
    for (std::size_t i{}; i < count; ++i) {
        const auto& row = info[i];
        if (row.at("Instruction").get<std::size_t>() != i ||
            trim(instructions[i].get<std::string>()).empty()) {
            throw std::invalid_argument("Invalid llvm-mca instruction index or text");
        }
        auto& item = selected[i];
        item["uops"] = instruction_metric(row, "NumMicroOpcodes");
        item["latency"] = instruction_metric(row, "Latency");
        item["throughput"] = instruction_metric(row, "RThroughput");
        item["may_load"] = row.at("mayLoad").get<bool>();
        item["may_store"] = row.at("mayStore").get<bool>();
        item["side_effects"] = row.at("hasUnmodeledSideEffects").get<bool>();
    }
    return {{"summary", summary},
            {"instructions", std::move(selected)},
            {"resources", resource_totals(target, region, count)}};
}

auto model_loop(const Json& code, int loop, const std::string& cpu, std::string_view program, double timeout)
    -> Json {
    if (cpu.empty() || cpu == "native" || cpu == "help" || cpu.starts_with('-') || cpu.starts_with('_') ||
        cpu.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
            cpu.npos) {
        throw std::invalid_argument("Specify an explicit LLVM scheduling model such as skylake");
    }
    auto selected = Json::array();
    const auto source = loop_source(code, loop, &selected).first;
    const auto tool = path_text(tool_path(program));
    std::string version = "unknown";
    for (const auto& line : split(tool_output({tool, "--version"}, timeout), '\n')) {
        if (line.contains("version")) {
            version = trim(line);
            break;
        }
    }
    const Strings args{tool,    "-mtriple=x86_64",       "-mcpu=" + cpu,           "-iterations=100",
                       "-json", "-output-asm-variant=1", "-instruction-info=true", "-resource-pressure=true"};
    auto result = model_estimates(parse_json(tool_output(args, timeout, source)), cpu, std::move(selected));
    result["tool"] = tool;
    result["version"] = version;
    result["command"] = args;
    result["cpu"] = cpu;
    result["loop"] = loop;
    result["input"] = source;
    result["scope"] = "Scheduling estimate for one fall-through path with exits not taken. Excludes real "
                      "branch prediction, cache misses and wall time. Verify ISA support separately.";
    return result;
}
}
