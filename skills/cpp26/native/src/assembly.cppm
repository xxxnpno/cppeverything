export module cppe.assembly;
import std;
import cppe.common;
export import cppe.disassembly;

export namespace cppe::assembly {
// Totals cover the complete function. Keep addresses, offsets and loop edges
// local to each physical range, since the linker may place them far apart.
auto include_cold_parts(Json& entry, Json parts, std::string_view bytes) -> void {
    if (parts.empty()) {
        return;
    }
    entry["entry_metrics"] = Json(entry.at("metrics"));
    entry["entry_code_sha256"] = Json(entry.at("code_sha256"));
    for (const auto& part : parts.as_array()) {
        for (const auto key : {"metrics", "mnemonics"}) {
            auto& totals = entry[key];
            for (const auto& [name, count] : part.at(key).items()) {
                totals[name] = totals.value(name, std::uint64_t{}) + count.get<std::uint64_t>();
            }
        }
    }
    if (entry.at("metrics").at("bytes").get<std::size_t>() != bytes.size()) {
        throw std::invalid_argument("Incomplete byte range in split function");
    }
    entry["code_sha256"] = sha256(bytes);
    entry["cold_fragments"] = std::move(parts);
}

class Artifact {
    fs::path path_;
    std::string tool_;
    double timeout_;
    std::string digest_;
    std::string version_;
    Table table_;
    std::vector<RuntimeFunction> runtime_;

    [[nodiscard]] auto read(Strings options) const -> std::string {
        Strings args{tool_, "-C", "-w"};
        args.insert(args.end(), options.begin(), options.end());
        args.push_back(path_text(path_));
        return tool_output(args, timeout_);
    }

public:
    Artifact(const fs::path& path, std::string_view objdump, double timeout)
        : path_(resolved(path)), tool_(path_text(tool_path(objdump))), timeout_(timeout) {
        if (!fs::is_regular_file(path_)) {
            throw std::invalid_argument("Not a binary file: " + path_text(path_));
        }
        digest_ = file_hash(path_);
        version_ = trim(split(tool_output({tool_, "--version"}, timeout_), '\n').front());
        if (!version_.contains("GNU objdump")) {
            throw std::invalid_argument("Use GNU objdump from binutils");
        }
        table_ = symbol_table(read({"-f", "-t"}));
        if (table_.format == "pei-x86-64") {
            runtime_ = pe_functions(read({"-p"}));
        }
    }
    [[nodiscard]] auto metadata() const -> Json {
        if (file_hash(path_) != digest_) {
            throw std::runtime_error("Artifact changed during inspection: " + path_text(path_));
        }
        return {{"path", path_text(path_)},
                {"sha256", digest_},
                {"format", table_.format},
                {"objdump", tool_},
                {"version", version_}};
    }
    [[nodiscard]] auto list(std::string_view filter) const -> Json {
        Json entries = Json::array();
        for (const auto& entry : table_.symbols) {
            if (entry.name.contains(filter)) {
                entries.push_back(entry.record());
            }
        }
        const auto ok = !entries.empty();
        return {{"schema_version", 1},           {"kind", "symbols"}, {"artifact", metadata()},
                {"symbols", std::move(entries)}, {"ok", ok},          {"exit_code", ok ? 0 : 1}};
    }
    [[nodiscard]] auto inspect(std::string_view query) const -> Json {
        const auto symbol = resolve_symbol(table_, query);
        const auto cold = cold_parts(table_, symbol);
        std::string bytes;
        const auto disassemble = [&](const Symbol& part) {
            const auto raw = read(
                {"-M", "intel", "--insn-width=16", "--disassemble-zeroes", "--disassemble=" + part.name});
            return decode(raw, part, cold.empty() ? nullptr : &bytes, table_.symbols, runtime_);
        };
        auto result = disassemble(symbol);
        if (!cold.empty()) {
            Json parts = Json::array();
            for (const auto& part : cold) {
                parts.push_back(disassemble(part));
            }
            include_cold_parts(result, std::move(parts), bytes);
        }
        result["artifact"] = metadata();
        return result;
    }
};

struct Checks {
    Strings required;
    Strings forbidden;
    Strings sequences;
    std::map<std::string, int> limits;
};

auto check_code(const Json& code, const Checks& requests) -> Json {
    Json checks = Json::array();
    for (const bool require : {true, false}) {
        for (const auto& name : require ? requests.required : requests.forbidden) {
            if (!valid_mnemonic(name)) {
                throw std::invalid_argument("Expected a single lowercase mnemonic, got " + name);
            }
            // A no-call or no-jump constraint covers explicit-width and far
            // forms too. Positive requirements and ordered sequences stay exact.
            const auto count = !require && name == "call"  ? code.at("metrics").at("calls").get<int>()
                               : !require && name == "jmp" ? code.at("metrics").at("jumps").get<int>()
                                                           : code.at("mnemonics").value(name, 0);
            checks.push_back(Json{{"rule", require ? "require" : "forbid"},
                                  {"mnemonic", name},
                                  {"count", count},
                                  {"ok", require == (count > 0)}});
        }
    }
    for (const auto& expression : requests.sequences) {
        const auto sequence = split(expression, ',');
        if (sequence.size() < 2 || !std::ranges::all_of(sequence, valid_mnemonic)) {
            throw std::invalid_argument("Use comma-separated adjacent mnemonics such as add,jo");
        }
        Json hits = Json::array(), cold_hits = Json::array();
        const auto scan = [&](const Json& part, bool cold) {
            const auto& instructions = part.at("instructions").as_array();
            for (std::size_t start{}; start + sequence.size() <= instructions.size(); ++start) {
                std::size_t index{};
                while (index < sequence.size() &&
                       instructions[start + index].at("mnemonic").get<std::string>() == sequence[index]) {
                    ++index;
                }
                if (index == sequence.size()) {
                    const auto& offset = instructions[start].at("offset");
                    if (cold) {
                        cold_hits.push_back(Json{{"symbol", part.at("symbol")}, {"offset", offset}});
                    } else {
                        hits.push_back(offset);
                    }
                }
            }
        };
        scan(code, false);
        if (const auto parts = code.find("cold_fragments")) {
            for (const auto& part : parts->as_array()) {
                scan(part, true);
            }
        }
        const auto count = hits.size() + cold_hits.size();
        checks.push_back(Json{{"rule", "sequence"},
                              {"mnemonic", expression},
                              {"count", count},
                              {"ok", count != 0},
                              {"cold_hits", std::move(cold_hits)},
                              {"offsets", std::move(hits)}});
    }
    for (const auto& [metric, limit] : requests.limits) {
        if (limit < 0) {
            throw std::invalid_argument("Instruction, branch and size limits must be nonnegative");
        }
        const auto actual = code.at("metrics").at(metric).get<int>();
        checks.push_back(Json{{"rule", "maximum"},
                              {"metric", metric},
                              {"limit", limit},
                              {"actual", actual},
                              {"ok", actual <= limit}});
    }
    return checks;
}

auto listing(const Json& code) -> Strings {
    Strings result;
    for (const auto& row : code.at("instructions").as_array()) {
        result.push_back(row.at("display").get<std::string>());
    }
    if (const auto parts = code.find("cold_fragments")) {
        for (const auto& part : parts->as_array()) {
            for (const auto& row : part.at("instructions").as_array()) {
                result.push_back("[cold] " + row.at("display").get<std::string>());
            }
        }
    }
    return result;
}

struct InstructionDiff {
    Strings lines;
    bool complete;
};

// Match the common ends before allocating the alignment table. Keep them
// in the output so listing indices still refer to the full functions.
auto instruction_diff(const Strings& before, const Strings& after) -> InstructionDiff {
    const auto overlap = std::min(before.size(), after.size());
    std::size_t prefix{}, suffix{};
    while (prefix < overlap && before[prefix] == after[prefix]) {
        ++prefix;
    }
    if (prefix == before.size() && prefix == after.size()) {
        return {{}, true};
    }
    while (suffix < overlap - prefix &&
           before[before.size() - 1 - suffix] == after[after.size() - 1 - suffix]) {
        ++suffix;
    }
    const auto left = std::span(before).subspan(prefix, before.size() - prefix - suffix);
    const auto right = std::span(after).subspan(prefix, after.size() - prefix - suffix);
    const auto height = left.size() + 1, width = right.size() + 1;
    const bool align = !left.empty() && !right.empty();
    if (align && height > 4'000'000 / width) {
        return {{"Instruction text differs. After matching " + std::to_string(prefix) + " leading and " +
                 std::to_string(suffix) + " trailing instructions, the remaining " +
                 std::to_string(left.size()) + " baseline and " + std::to_string(right.size()) +
                 " candidate instructions exceed the alignment limit. No line-by-line diff is available."},
                false};
    }
    Strings result{"--- baseline", "+++ candidate",
                   "@@ -1," + std::to_string(before.size()) + " +1," + std::to_string(after.size()) + " @@"};
    result.reserve(3 + std::max(before.size(), after.size()));
    for (const auto& line : std::span(before).first(prefix)) {
        result.push_back(" " + line);
    }
    // Pure insertions and deletions need no table, regardless of length.
    std::vector<std::uint32_t> lengths(align ? height * width : 0);
    const auto length = [&](std::size_t i, std::size_t j) -> std::uint32_t& {
        return lengths[i * width + j];
    };
    for (auto i = left.size(); i-- > 0;) {
        for (auto j = right.size(); j-- > 0;) {
            length(i, j) =
                left[i] == right[j] ? 1 + length(i + 1, j + 1) : std::max(length(i + 1, j), length(i, j + 1));
        }
    }
    std::size_t i{}, j{};
    while (i < left.size() || j < right.size()) {
        if (i < left.size() && j < right.size() && left[i] == right[j]) {
            result.push_back(" " + left[i++]);
            ++j;
        } else if (j == right.size() || (i < left.size() && length(i + 1, j) >= length(i, j + 1))) {
            result.push_back("-" + left[i++]);
        } else {
            result.push_back("+" + right[j++]);
        }
    }
    for (const auto& line : std::span(before).last(suffix)) {
        result.push_back(" " + line);
    }
    return {std::move(result), true};
}

auto compare(const Json& baseline, const Json& candidate) -> Json {
    Json delta = Json::object();
    for (const auto& [key, value] : candidate.at("metrics").items()) {
        delta[key] = value.get<std::int64_t>() - baseline.at("metrics").at(key).get<std::int64_t>();
    }
    const auto diff = instruction_diff(listing(baseline), listing(candidate));
    return {{"delta", std::move(delta)},
            {"identical_bytes", baseline.at("code_sha256") == candidate.at("code_sha256")},
            {"diff_complete", diff.complete},
            {"diff", diff.lines}};
}

auto report(const Artifact& image, std::string_view query, const Checks& checks = {},
            const Artifact* baseline = nullptr, std::string_view baseline_symbol = {}) -> Json {
    auto code = image.inspect(query);
    auto guards = check_code(code, checks);
    const auto ok =
        std::ranges::all_of(guards.as_array(), [](const Json& check) { return check.at("ok").get<bool>(); });
    Json result{{"schema_version", 1},         {"kind", "assembly"}, {"timestamp_utc", timestamp()},
                {"checks", std::move(guards)}, {"ok", ok},           {"exit_code", ok ? 0 : 1}};
    if (baseline || !baseline_symbol.empty()) {
        auto other =
            (baseline ? *baseline : image).inspect(baseline_symbol.empty() ? query : baseline_symbol);
        result["comparison"] = compare(other, code);
        result["baseline"] = std::move(other);
        if (baseline) {
            static_cast<void>(image.metadata());
        }
    }
    result["candidate"] = std::move(code);
    return result;
}
}
