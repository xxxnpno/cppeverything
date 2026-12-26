export module cppe.disassembly;
import std;
import cppe.common;
import cppe.process;

export namespace cppe::assembly {
struct Symbol {
    std::string name;
    std::uint64_t size{}; // Zero means the symbol table gave no reliable extent.
    [[nodiscard]] auto record() const -> Json {
        return {{"name", name}, {"size", size ? Json(size) : Json(nullptr)}};
    }
};
struct Table {
    std::string format;
    std::vector<Symbol> symbols;
};

auto tool_path(std::string_view program) -> fs::path {
    const auto path = find_program(program, fs::current_path(), environment());
    if (!executable_file(path)) {
        throw std::invalid_argument("Tool not found: " + std::string(program));
    }
    return path;
}

auto tool_output(const Strings& args, double timeout, std::string_view input = {}) -> std::string {
    auto env = environment();
    for (const auto& [key, value] :
         std::array<std::pair<std::string, std::string>, 2>{{{"LC_ALL", "C"}, {"DEBUGINFOD_URLS", ""}}}) {
        std::erase_if(env, [&](const auto& item) { return environment_name_equal(key, item.first); });
        env[key] = value;
    }
    auto result = observe(args, fs::current_path(), input, timeout, 32 * 1024 * 1024, env);
    if (result.failure || result.returncode != 0 || !trim(result.err).empty()) {
        auto error = result.detail.empty() ? trim(result.err.substr(0, 2048)) : result.detail;
        error = utf8_encode(utf8_decode(error, true));
        const auto reason = result.failure.value_or("exit " + std::to_string(result.returncode.value_or(-1)));
        throw std::runtime_error(path_text(path_from(args.front()).filename()) + " (" + reason +
                                 "): " + error);
    }
    validate_utf8(result.out);
    return std::move(result.out);
}

auto unsigned_number(std::string_view text, int base = 10) -> std::uint64_t {
    std::uint64_t value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::invalid_argument("Expected an unsigned number, got '" + std::string(text.substr(0, 80)) +
                                    "'");
    }
    return value;
}
}

namespace cppe::assembly {
auto strip(std::string_view line) -> std::string_view {
    const auto begin = line.find_first_not_of(" \t\r\n");
    if (begin == line.npos) {
        return {};
    }
    return line.substr(begin, line.find_last_not_of(" \t\r\n") - begin + 1);
}
auto word(std::string_view& line) -> std::string_view {
    line = strip(line);
    const auto end = line.find_first_of(" \t");
    const auto token = line.substr(0, end);
    line.remove_prefix(token.size());
    return token;
}

auto elf_entry(std::string_view line) -> std::optional<Symbol> {
    // ELF flags span seven columns and the last is F for a function.
    const auto position = line.find(' ');
    if (position == line.npos || position + 8 >= line.size() || line[position + 7] != 'F') {
        return {};
    }
    if (line.substr(0, position).find_first_not_of("0123456789abcdef") != line.npos) {
        return {};
    }
    line.remove_prefix(position + 8);
    const auto section = word(line);
    if (section.empty() || section == "*UND*") {
        return {};
    }
    const auto size = unsigned_number(word(line), 16);
    line = strip(line);
    for (const auto visibility : {".hidden ", ".internal ", ".protected "}) {
        if (line.starts_with(visibility)) {
            word(line);
            line = strip(line);
            break;
        }
    }
    if (line.empty()) {
        return {};
    }
    return Symbol{std::string(line), size};
}

auto coff_entry(std::string_view line) -> std::optional<Symbol> {
    if (!line.starts_with('[')) {
        return {};
    }
    const auto field = [&](std::string_view key) -> std::string_view {
        const auto start = line.find(key);
        if (start == line.npos) {
            return {};
        }
        const auto end = line.find(')', start);
        if (end == line.npos) {
            return {};
        }
        return strip(line.substr(start + key.size(), end - start - key.size()));
    };
    const auto section = field("(sec ");
    if (section.empty() || section.front() < '1' || section.front() > '9' || field("(ty ") != "20") {
        return {};
    }
    const auto address = line.find(" 0x", line.find("(ty "));
    if (address == line.npos) {
        return {};
    }
    line.remove_prefix(address + 3);
    static_cast<void>(unsigned_number(word(line), 16));
    if (strip(line).empty()) {
        return {};
    }
    return Symbol{std::string(strip(line)), 0};
}

export auto symbol_table(std::string_view text) -> Table {
    Table result;
    for (auto line : text | std::views::split('\n')) {
        const auto row = strip(std::string_view(line));
        if (row.starts_with("In archive ")) {
            throw std::invalid_argument("Select a single object or linked binary, not an archive");
        }
        if (const auto start = row.find("file format ");
            start != row.npos && strip(row.substr(0, start)).ends_with(':')) {
            if (!result.format.empty()) {
                throw std::invalid_argument("Expected exactly one artifact");
            }
            result.format = strip(row.substr(start + 12));
            if (result.format != "elf64-x86-64" && result.format != "pe-x86-64" &&
                result.format != "pei-x86-64") {
                throw std::invalid_argument("Expected an x86-64 ELF or PE/COFF binary, got " + result.format);
            }
        } else if (!result.format.empty()) {
            auto entry = result.format == "elf64-x86-64" ? elf_entry(row) : coff_entry(row);
            if (entry) {
                result.symbols.push_back(std::move(*entry));
            }
        }
    }
    if (result.symbols.empty()) {
        throw std::invalid_argument("No function symbols. Use an unstripped x86-64 artifact.");
    }
    return result;
}

// GNU objdump -p prints linked x64 PE function ranges as virtual addresses.
// The COFF symbol table instead uses section-relative offsets. Match the
// disassembled entry address exactly, never the closest preceding record.
export struct RuntimeFunction {
    std::uint64_t begin{}, end{};
};
export auto pe_functions(std::string_view headers) -> std::vector<RuntimeFunction> {
    std::vector<RuntimeFunction> result;
    bool found{}, columns{};
    for (auto line : headers | std::views::split('\n')) {
        auto row = strip(std::string_view(line));
        if (!found) {
            found = row == "The Function Table (interpreted .pdata section contents)";
            continue;
        }
        if (!columns) {
            if (word(row) != "vma:" || word(row) != "BeginAddress" || word(row) != "EndAddress" ||
                word(row) != "UnwindData" || !strip(row).empty()) {
                throw std::invalid_argument("Unrecognized PE function table");
            }
            columns = true;
            continue;
        }
        if (row.empty() || row.starts_with("Dump of .xdata")) {
            break;
        }
        const auto address = word(row);
        if (!address.ends_with(':')) {
            throw std::invalid_argument("Invalid PE function record");
        }
        static_cast<void>(unsigned_number(address.substr(0, address.size() - 1), 16));
        const auto begin = unsigned_number(word(row), 16);
        const auto end = unsigned_number(word(row), 16);
        const auto unwind = unsigned_number(word(row), 16);
        if (end <= begin || !unwind || !strip(row).empty() ||
            (!result.empty() && begin < result.back().end)) {
            throw std::invalid_argument("Invalid or overlapping PE function ranges");
        }
        result.push_back({begin, end});
    }
    if (found && result.empty()) {
        throw std::invalid_argument("Missing PE function records");
    }
    return result;
}

// GCC can put unlikely paths of one function in a separate ELF symbol.
// Recognize only that partition convention. Other clones and overloads
// remain distinct functions and require an unambiguous selection.
auto cold_parent(std::string_view name) -> std::string_view {
    const bool clone = name.ends_with(']');
    if (clone) {
        name.remove_suffix(1);
    }
    const std::string_view marker = clone ? " [clone .cold" : ".cold";
    const auto position = name.rfind(marker);
    if (position == name.npos || position == 0) {
        return {};
    }
    const auto suffix = name.substr(position + marker.size());
    if (!suffix.empty() && (!suffix.starts_with('.') || suffix.size() == 1 ||
                            suffix.find_first_not_of("0123456789", 1) != suffix.npos)) {
        return {};
    }
    return name.substr(0, position);
}

export auto cold_parts(const Table& table, const Symbol& entry) -> std::vector<Symbol> {
    std::vector<Symbol> parts;
    if (table.format == "elf64-x86-64" && cold_parent(entry.name).empty()) {
        for (const auto& symbol : table.symbols) {
            if (cold_parent(symbol.name) == entry.name) {
                parts.push_back(symbol);
            }
        }
        std::ranges::sort(parts, {}, &Symbol::name);
        if (std::ranges::adjacent_find(parts, {}, &Symbol::name) != parts.end()) {
            throw std::invalid_argument("Ambiguous cold partition for " + entry.name);
        }
    }
    return parts;
}

export auto resolve_symbol(const Table& table, std::string_view query) -> Symbol {
    if (trim(query).empty()) {
        throw std::invalid_argument("Supply a nonempty symbol name");
    }
    for (const bool exact : {true, false}) {
        const Symbol* selected{};
        Strings names;
        std::size_t count{};
        for (const auto& symbol : table.symbols) {
            if (exact ? symbol.name == query : symbol.name.contains(query)) {
                if (!exact && table.format == "elf64-x86-64") {
                    const auto parent = cold_parent(symbol.name);
                    if (parent.contains(query) &&
                        std::ranges::contains(table.symbols, parent, &Symbol::name)) {
                        continue;
                    }
                }
                if (++count <= 8) {
                    names.push_back(symbol.name);
                }
                selected = &symbol;
            }
        }
        if (count > 1) {
            throw std::invalid_argument(
                "Ambiguous symbol '" + std::string(query) + "' (" + std::to_string(count) +
                " matches). Select a unique name or one object.\n  " + join(names, "\n  "));
        }
        if (selected) {
            return *selected;
        }
    }
    throw std::invalid_argument("No function matches '" + std::string(query) +
                                "'. Run asm list or inspect its caller if it was inlined or eliminated.");
}

export auto valid_mnemonic(std::string_view name) -> bool {
    return !name.empty() && name.front() >= 'a' && name.front() <= 'z' &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.") == name.npos;
}
auto instruction_kind(std::string_view name) -> std::string_view {
    if (name.empty()) {
        return "other";
    }
    // Keep the listing exact. Only compare the unsuffixed mnemonic for
    // control transfers that accept a word or quadword width.
    const auto bare = name.ends_with('w') || name.ends_with('q') ? name.substr(0, name.size() - 1) : name;
    switch (name.front()) {
    case 'j':
        return bare == "jmp" ? "jump" : "conditional";
    case 'l':
        if (name.starts_with("loop")) {
            return "conditional";
        }
        if (bare == "ljmp") {
            return "jump";
        }
        if (bare == "lcall") {
            return "call";
        }
        break;
    case 'c':
        if (bare == "call") {
            return "call";
        }
        break;
    case 'r':
        if (bare == "ret" || bare == "retf") {
            return "return";
        }
        if (name == "rsm") {
            return "system";
        }
        break;
    case 'i':
        if (bare == "iret" || name == "iretd") {
            return "return";
        }
        if (name == "int" || name == "int1" || name == "int3" || name == "into") {
            return "trap";
        }
        break;
    case 'u':
        if (name == "ud0" || name == "ud1" || name == "ud2") {
            return "trap";
        }
        break;
    case 'h':
        if (name == "hlt") {
            return "trap";
        }
        break;
    case 's':
        if (name == "syscall" || name == "sysenter" || name == "sysexit" || name == "sysexitq" ||
            name == "sysret" || name == "sysretd" || name == "sysretq") {
            return "system";
        }
        break;
    }
    return "other";
}

struct Instruction {
    std::uint64_t offset{};
    std::string bytes;
    std::string text;
    std::string mnemonic;
    std::string_view kind;
    std::optional<std::uint64_t> target;
};

auto instruction(std::string_view line, std::uint64_t start, std::string& code) -> Instruction {
    const auto colon = line.find(':');
    if (colon == line.npos || code.size() > std::numeric_limits<std::uint64_t>::max() - start ||
        unsigned_number(line.substr(0, colon), 16) != start + code.size()) {
        throw std::invalid_argument("Incomplete disassembly near " + std::string(line.substr(0, 120)));
    }
    line.remove_prefix(colon + 1);
    Instruction item;
    item.offset = code.size();
    while (!line.empty()) {
        const auto token = word(line);
        if (token.size() != 2 || token.find_first_not_of("0123456789abcdef") != token.npos) {
            item.text = token;
            break;
        }
        code += static_cast<char>(unsigned_number(token, 16));
        if (!item.bytes.empty()) {
            item.bytes += ' ';
        }
        item.bytes += token;
    }
    while (!line.empty()) {
        const auto token = word(line);
        if (!token.empty()) {
            item.text += ' ';
            item.text += token;
        }
    }
    auto operands = std::string_view(item.text);
    constexpr std::string_view prefixes[] = {
        "lock", "rep", "repz", "repnz", "repe",   "repne",  "bnd", "notrack",  "cs",      "ds",
        "es",   "fs",  "gs",   "ss",    "data16", "addr32", "rex", "xacquire", "xrelease"};
    do {
        item.mnemonic = word(operands);
    } while (std::ranges::contains(prefixes, item.mnemonic) || item.mnemonic.starts_with("rex."));
    if (!valid_mnemonic(item.mnemonic) || code.size() == item.offset || code.size() - item.offset > 15 ||
        code.size() - 1 > std::numeric_limits<std::uint64_t>::max() - start) {
        throw std::invalid_argument("Undecoded x86-64 instruction at +0x" + hex(item.offset, 1) + ": " +
                                    item.text.substr(0, 120));
    }
    item.kind = instruction_kind(item.mnemonic);
    if (item.kind == "jump" || item.kind == "conditional" || item.kind == "call") {
        const auto absolute = word(operands);
        if (!absolute.empty() && absolute.find_first_not_of("0123456789abcdef") == absolute.npos &&
            strip(operands).starts_with('<') && operands.ends_with('>')) {
            item.target = unsigned_number(absolute, 16);
        }
    }
    return item;
}

export auto decode(std::string_view text, const Symbol& symbol, std::string* concatenated = nullptr,
                   std::span<const Symbol> functions = {}, std::span<const RuntimeFunction> runtime = {})
    -> Json {
    std::optional<std::uint64_t> base;
    auto extent = symbol.size;
    std::uint64_t pe_end{};
    std::size_t padding{};
    bool pending_label{};
    std::vector<Instruction> instructions;
    std::size_t kept{};
    std::uint64_t furthest_branch{};
    const auto ends_in_transfer = [&] {
        return kept && (instructions[kept - 1].kind == "return" || instructions[kept - 1].kind == "jump");
    };
    std::string code;
    for (auto line : text | std::views::split('\n')) {
        const auto row = strip(std::string_view(line));
        if (row.empty()) {
            continue;
        }
        const auto label = row.find(" <");
        if (row.ends_with(">:") && label != row.npos &&
            row.substr(0, label).find_first_not_of("0123456789abcdef") == row.npos) {
            const auto name = row.substr(label + 2, row.size() - label - 4);
            const auto address = unsigned_number(row.substr(0, label), 16);
            if (!base) {
                if (name == symbol.name) {
                    base = address;
                    if (!extent && !runtime.empty()) {
                        const auto range =
                            std::ranges::lower_bound(runtime, address, {}, &RuntimeFunction::begin);
                        if (range != runtime.end() && range->begin == address) {
                            pe_end = range->end;
                            extent = pe_end - address;
                        }
                    }
                }
                continue;
            }
            // A named label can introduce another basic block of the selected
            // function. COFF frequently has no size, so consult the function
            // table before deciding which labels end the disassembly.
            if (extent && code.size() - padding == extent) {
                if (pe_end && !std::ranges::contains(functions, name, &Symbol::name) &&
                    !std::ranges::binary_search(runtime, address, {}, &RuntimeFunction::begin) &&
                    std::ranges::any_of(instructions, [&](const Instruction& item) {
                        return item.kind != "call" && item.target == address;
                    })) {
                    throw std::invalid_argument("Branch to an untyped label beyond the PE function range");
                }
                break;
            }
            if (address < *base || address - *base != code.size() || name == symbol.name ||
                (!extent && functions.empty())) {
                throw std::invalid_argument("Ambiguous label in disassembly of " + symbol.name);
            }
            if (std::ranges::contains(functions, name, &Symbol::name)) {
                break;
            }
            // Linkers can append untyped import thunks after a return and
            // alignment NOPs. Follow an unsized function across such a boundary
            // only when a branch reaches this block or a later one. A call to
            // the next symbol does not make the callee part of this function.
            if (!extent && ends_in_transfer()) {
                const auto next = kept < instructions.size() ? *base + instructions[kept].offset : address;
                if (furthest_branch < next) {
                    // A return on one path does not resolve an earlier indirect
                    // jump on another. Check the entire range before stopping.
                    const auto unresolved = [](const Instruction& item) {
                        return item.kind == "jump" && !item.target;
                    };
                    if (std::ranges::any_of(instructions, unresolved)) {
                        throw std::invalid_argument("Ambiguous label after indirect jump in " + symbol.name);
                    }
                    break;
                }
            }
            pending_label = true;
            continue;
        }
        if (!base) {
            continue;
        }
        if (row.starts_with("Disassembly of section ")) {
            break;
        }
        if (pe_end && code.size() >= extent) {
            // Objdump can continue across alignment up to an untyped import
            // thunk. In Intel syntax the two-byte NOP may be xchg ax,ax.
            const auto extra = instruction(row, *base, code);
            if (extra.mnemonic != "nop" && !(extra.mnemonic == "xchg" && extra.bytes == "66 90")) {
                throw std::invalid_argument("Unexpected code beyond the PE function range of " + symbol.name);
            }
            padding = code.size() - extent;
            continue;
        }
        instructions.push_back(instruction(row, *base, code));
        if (pe_end && code.size() > extent) {
            throw std::invalid_argument("PE function range ends inside an instruction of " + symbol.name);
        }
        const auto& item = instructions.back();
        if (item.mnemonic != "nop") {
            kept = instructions.size();
        }
        if (item.target && (item.kind == "conditional" || item.kind == "jump")) {
            furthest_branch = std::max(furthest_branch, *item.target);
        }
        pending_label = false;
    }
    if (!base || instructions.empty()) {
        throw std::invalid_argument("No disassembly for '" + symbol.name +
                                    "'. Inspect a non-LTO object or a linked image.");
    }
    if (pending_label) {
        throw std::invalid_argument("Missing instructions after local label in " + symbol.name);
    }
    if (padding) {
        if (std::ranges::any_of(instructions, [&](const Instruction& item) {
                return item.target && *item.target >= pe_end && *item.target - *base < code.size();
            })) {
            throw std::invalid_argument("Branch into padding beyond the PE function range");
        }
        code.resize(extent);
    }
    if (extent && extent != code.size()) {
        throw std::invalid_argument("Incomplete symbol " + symbol.name + ", expected " +
                                    std::to_string(extent) + " bytes, decoded " +
                                    std::to_string(code.size()));
    }

    // Infer padding only when neither symbol nor unwind information gives an extent.
    if (!extent && kept < instructions.size() && ends_in_transfer()) {
        const auto offset = instructions[kept].offset;
        const auto targeted = [&](const Instruction& item) {
            return item.target && *item.target >= *base && *item.target - *base >= offset &&
                   *item.target - *base < code.size();
        };
        if (std::ranges::none_of(instructions, targeted)) {
            padding = code.size() - offset;
            instructions.resize(kept);
            code.resize(offset);
        }
    }
    Json records = Json::array(), edges = Json::array(), histogram = Json::object();
    records.as_array().reserve(instructions.size());
    std::map<std::string, std::size_t> counts;
    // The decoder has already verified strictly increasing offsets. Search
    // that storage directly, then subtract prefix counts for overlapping
    // back edges without walking the same instructions for every edge.
    struct Totals {
        std::size_t calls{}, jumps{}, branches{};
    };
    std::vector<Totals> before;
    before.reserve(instructions.size());
    Totals totals;
    for (std::size_t index{}; index < instructions.size(); ++index) {
        const auto& item = instructions[index];
        before.push_back(totals);
        totals.calls += item.kind == "call";
        totals.jumps += item.kind == "jump";
        totals.branches += item.kind == "conditional";
        Json row{{"offset", item.offset},     {"bytes", item.bytes}, {"asm", item.text},
                 {"mnemonic", item.mnemonic}, {"kind", item.kind},   {"display", item.text}};
        if (item.target) {
            const auto offset = *item.target - *base;
            row["target_offset"] = std::bit_cast<std::int64_t>(offset);
            const auto target = std::ranges::lower_bound(instructions, offset, {}, &Instruction::offset);
            if (target != instructions.end() && target->offset == offset) {
                const auto before_symbol = item.text.substr(0, item.text.find(" <"));
                row["display"] = before_symbol.substr(0, before_symbol.rfind(' ')) + " +0x" + hex(offset, 1);
                if (offset <= item.offset && (item.kind == "conditional" || item.kind == "jump")) {
                    const auto first = static_cast<std::size_t>(target - instructions.begin());
                    const auto end =
                        index + 1 == instructions.size() ? code.size() : instructions[index + 1].offset;
                    Json metrics{{"instructions", index + 1 - first},
                                 {"bytes", end - offset},
                                 {"calls", totals.calls - before[first].calls},
                                 {"jumps", totals.jumps - before[first].jumps},
                                 {"conditional_branches", totals.branches - before[first].branches}};
                    edges.push_back(
                        Json{{"start", offset}, {"end", item.offset}, {"metrics", std::move(metrics)}});
                }
            }
        }
        ++counts[item.mnemonic];
        records.push_back(std::move(row));
    }
    for (const auto& [name, count] : counts) {
        histogram[name] = count;
    }
    if (concatenated) {
        concatenated->append(code);
    }
    return {{"symbol", symbol.name},
            {"address", "0x" + hex(*base, 1)},
            {"extent_source", pe_end        ? "pe-pdata"
                              : symbol.size ? "symbol-size"
                                            : "disassembly"},
            {"code_sha256", sha256(code)},
            {"trailing_nop_bytes", padding},
            {"back_edges", std::move(edges)},
            {"mnemonics", std::move(histogram)},
            {"metrics", Json{{"instructions", instructions.size()},
                             {"bytes", code.size()},
                             {"calls", totals.calls},
                             {"conditional_branches", totals.branches},
                             {"jumps", totals.jumps}}},
            {"instructions", std::move(records)}};
}
}
