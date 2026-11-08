export module cppe.lint;
import std;
import cppe.common;
import cppe.regex;

export namespace cppe {
struct Lexed { std::string code; std::vector<std::size_t> lines; };
auto word_byte(char character) -> bool {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') || character == '_' || static_cast<unsigned char>(character) >= 128;
}
auto sanitize_source(std::string_view source, bool keep_strings = false) -> Lexed {
    if (source.starts_with("\xef\xbb\xbf")) { source.remove_prefix(3); }
    Lexed result;
    std::size_t line = 1;
    for (std::size_t index{}; index < source.size(); ++index) {
        if (source[index] == '\\' && index + 1 < source.size() && (source[index + 1] == '\n' || source[index + 1] == '\r')) {
            ++index; if (source[index] == '\r' && index + 1 < source.size() && source[index + 1] == '\n') { ++index; } ++line; continue;
        }
        result.code += source[index]; result.lines.push_back(line); if (source[index] == '\n') { ++line; }
    }
    auto& code = result.code;
    const auto mask = [&](std::size_t start, std::size_t end) -> void { for (auto index = start; index < end; ++index) { if (code[index] != '\n') { code[index] = ' '; } } };
    for (std::size_t index{}; index < code.size();) {
        const auto start = index;
        if (code.compare(index, 2, "//") == 0) { const auto end = code.find('\n', index); index = end == code.npos ? code.size() : end; mask(start, index); continue; }
        if (code.compare(index, 2, "/*") == 0) { const auto end = code.find("*/", index + 2); if (end != code.npos) { index = end + 2; mask(start, index); continue; } }
        std::size_t raw = code.npos;
        for (const auto prefix : {"u8R\"", "uR\"", "UR\"", "LR\"", "R\""}) { if (code.compare(index, std::char_traits<char>::length(prefix), prefix) == 0) { raw = index + std::char_traits<char>::length(prefix); break; } }
        if (raw != code.npos) {
            const auto open = code.find('(', raw);
            if (open != code.npos && open - raw <= 16 && code.substr(raw, open - raw).find_first_of(" ()\\\t\r\n") == code.npos) {
                const auto close = ")" + code.substr(raw, open - raw) + '"';
                const auto end = code.find(close, open + 1);
                if (end != code.npos) { index = end + close.size(); if (!keep_strings) { mask(start, index); } continue; }
            }
        }
        std::size_t quote = index;
        for (const auto prefix : {"u8", "u", "U", "L"}) { const auto length = std::char_traits<char>::length(prefix); if (code.compare(index, length, prefix) == 0 && index + length < code.size() && (code[index + length] == '"' || code[index + length] == '\'')) { quote = index + length; break; } }
        if (code[quote] == '"' || (code[quote] == '\'' && (start == 0 || (!word_byte(code[start - 1]) && code[start - 1] != '\'')))) {
            const auto delimiter = code[quote];
            std::size_t end = quote + 1;
            for (; end < code.size(); ++end) {
                if (code[end] == '\\' && end + 1 < code.size()) { ++end; continue; }
                if (code[end] == '\n' && delimiter == '\'') { break; }
                if (code[end] == delimiter) { ++end; index = end; if (!keep_strings) { mask(start, index); } break; }
            }
            if (index != start) { continue; }
        }
        ++index;
    }
    return result;
}

auto glob_match(std::string_view raw_text, std::string_view raw_pattern) -> bool {
    // fnmatchcase semantics: '*' includes separators; backslash is literal.
    const auto text = utf8_decode(raw_text), pattern = utf8_decode(raw_pattern);
    std::map<std::pair<std::size_t, std::size_t>, bool> memo;
    const auto match = [&](this auto&& self, std::size_t value, std::size_t token) -> bool {
        const auto key = std::pair{value, token};
        if (const auto found = memo.find(key); found != memo.end()) { return found->second; }
        bool result{};
        if (token == pattern.size()) { result = value == text.size(); }
        else if (pattern[token] == '*') { result = self(value, token + 1) || (value < text.size() && self(value + 1, token)); }
        else if (value < text.size()) {
            if (pattern[token] == '?') { result = self(value + 1, token + 1); }
            else if (pattern[token] == '[') {
                auto end = token + 1;
                const bool negate = end < pattern.size() && pattern[end] == '!'; if (negate) { ++end; }
                if (end < pattern.size() && pattern[end] == ']') { ++end; }
                end = pattern.find(']', end);
                if (end == pattern.npos) { result = text[value] == '[' && self(value + 1, token + 1); }
                else {
                    bool included{};
                    for (auto index = token + 1 + static_cast<std::size_t>(negate); index < end; ++index) {
                        if (index + 2 < end && pattern[index + 1] == '-') { included = included || (text[value] >= pattern[index] && text[value] <= pattern[index + 2]); index += 2; }
                        else { included = included || text[value] == pattern[index]; }
                    }
                    result = included != negate && self(value + 1, end + 1);
                }
            } else { result = text[value] == pattern[token] && self(value + 1, token + 1); }
        }
        memo[key] = result; return result;
    };
    return match(0, 0);
}
auto check_source(std::string_view path, std::string_view source, bool allowed = false) -> Json {
    const auto lexed = sanitize_source(source);
    const auto& code = lexed.code;
    Json findings = Json::array();
    const auto add = [&](std::size_t position, std::string_view rule, std::string_view severity, std::string message) -> void {
        findings.push_back(Json{{"path",path},{"line",position < lexed.lines.size() ? lexed.lines[position] : 1},{"rule",rule},{"severity",severity},{"message",std::move(message)}});
    };
    const auto matches = [&](std::string_view expression, std::function_ref<void(const TextMatch&)> action) -> void {
        for (const auto& match : regex_matches(code,expression)) { action(match); }
    };
    const auto extension = lower(path_text(path_from(path).extension()));
    if (!allowed && (extension == ".h" || extension == ".hpp" || extension == ".hxx" || extension == ".hh")) { add(0,"CPPE002","error","Use a named module interface (.cppm) instead of a project header."); }
    if (!allowed) { matches(R"(^[ \t]*(?:#|%:))", [&](const auto& match) -> void { add(static_cast<std::size_t>(match.position()),"CPPE001","error","Preprocessor directive in application code; use modules/constexpr or an explicit platform boundary."); }); }
    struct Rule { const char* expression; const char* code; const char* severity; const char* message; };
    constexpr std::array rules{
        Rule{R"(\busing\s+namespace\s+std\s*;)","CPPE003","warning","Keep std names qualified, especially in module interfaces."},
        Rule{R"(\b(?:new|delete|malloc|calloc|realloc|free)\b)","CPPE004","warning","Review manual allocation/ownership; prefer values, containers and RAII. Placement new may be intentional."},
        Rule{R"(\bstd\s*::\s*endl\b)","CPPE005","warning","Use a newline unless flushing on every write is required."},
        Rule{R"(\breinterpret_cast\s*<)","CPPE006","warning","Review representation, alignment and lifetime; isolate low-level boundaries."},
        Rule{R"(\b(?:export\s+)?import\s*<)","CPPE007","error","Use import std or a named module; this CMake profile does not support header units."},
        Rule{R"(\bint\s+main\s*\()","CPPE010","warning","Use the project convention auto main(...) -> int; int remains the required result type."},
        Rule{R"(\breturn\s+std\s*::\s*move\s*\(\s*[A-Za-z_]\w*\s*\)\s*;)","CPPE011","warning","Review return std::move(name): a returned local normally benefits from elision/implicit move; do not rewrite intentional transfers blindly."},
        Rule{R"(\bNULL\b)","CPPE012","warning","Use nullptr for a null pointer value in new C++ code."},
        Rule{R"(\bstd\s*::\s*enable_if(?:_t)?\b)","CPPE013","warning","Prefer an appropriate standard concept/requires clause for new C++26 interfaces; preserve necessary legacy interoperation."}};
    for (const auto& rule : rules) {
        matches(rule.expression, [&](const auto& match) -> void {
            const auto position = static_cast<std::size_t>(match.position());
            if (std::string_view(rule.code) == "CPPE004" && match.str() == "delete" && trim(std::string_view(code).substr(0, position)).ends_with('=')) { return; }
            add(position, rule.code, rule.severity, rule.message);
        });
    }
    matches(R"(\btemplate\s*<)", [&](const auto& match) -> void {
        const auto start = static_cast<std::size_t>(match.position() + match.length());
        auto end = start; int depth = 1;
        while (end < code.size() && depth) { depth += (code[end] == '<') - (code[end] == '>'); ++end; }
        if (depth) { return; }
        const auto parameters = code.substr(start, end - start - 1);
        for (const auto& parameter : regex_matches(parameters,R"(\b(?:typename|class)\s*(?:\.\.\.\s*)?)")) {
            const auto begin = parameter.position() + parameter.length();
            auto stop = begin; while (stop < parameters.size() && word_byte(parameters[stop])) { ++stop; }
            const auto name = parameters.substr(begin, stop - begin);
            if (regex_full_match(name,"[A-Za-z](s|[0-9]+)?")) { add(start + begin,"CPPE009","warning","Name template parameter '" + name + "' by its role, such as Element, Range, Enum or ValueTypes."); }
        }
    });
    if ((extension == ".cppm" || extension == ".ixx") && regex_matches(code,R"(\bexport\s+module\s+[a-zA-Z_])").empty()) { add(0,"CPPE008","error","Module interface must declare export module <name> (including interface partitions)."); }
    std::ranges::stable_sort(findings.as_array(), [](const auto& left, const auto& right) -> bool {
        const auto first = left.at("line").template get<std::size_t>(), second = right.at("line").template get<std::size_t>();
        return first != second ? first < second : left.at("rule").template get<std::string>() < right.at("rule").template get<std::string>();
    });
    return findings;
}
auto lint(const fs::path& directory) -> Json {
    const auto root = resolved(directory);
    if (!fs::is_directory(root)) { throw std::invalid_argument("Project directory does not exist: " + path_text(root)); }
    const auto settings = config(root);
    const auto policy = settings.value("policy",Json::object());
    const auto scan = settings.value("scan",Json::object());
    if (!policy.is_object() || !scan.is_object()) { throw std::invalid_argument("policy and scan must be TOML tables"); }
    const auto patterns = policy.value("allow_preprocessor",Json::array());
    const auto roots = scan.value("roots",Json(Strings{"."}));
    const auto strings = [](const Json& values) -> bool { return values.is_array() && std::ranges::all_of(values.as_array(), [](const auto& value) -> bool { return value.is_string(); }); };
    if (!strings(patterns)) { throw std::invalid_argument("policy.allow_preprocessor must be an array of relative glob strings"); }
    if (!strings(roots) || roots.empty()) { throw std::invalid_argument("scan.roots must be a nonempty array of relative directory strings"); }
    const std::set<std::string> suffixes{".cpp",".cppm",".cc",".cxx",".ixx",".h",".hpp",".hxx",".hh"};
    const std::set<std::string> ignored{".git",".venv","__pycache__","gcm.cache","build","vendor","third_party"};
    std::set<fs::path> files;
    for (const auto& value : roots.as_array()) {
        const auto folder = resolved(root / path_from(value.get<std::string>()));
        if (!within(folder,root) || !fs::is_directory(folder)) { throw std::invalid_argument("Scan directory must exist inside the project: " + value.get<std::string>()); }
        for (auto iterator = fs::recursive_directory_iterator(folder); iterator != fs::recursive_directory_iterator{}; ++iterator) {
            const auto& file = *iterator;
            const auto relative = file.path().lexically_relative(root);
            const bool skip = std::ranges::any_of(relative, [&](const auto& component) -> bool { return ignored.contains(path_text(component)); });
            if (skip) { if (file.is_directory()) { iterator.disable_recursion_pending(); } continue; }
            if (file.is_regular_file() && suffixes.contains(lower(path_text(file.path().extension()))) && within(file.path(),root)) { files.insert(file.path()); }
        }
    }
    Json findings = Json::array(), boundaries = Json::array();
    bool ok = !files.empty();
    for (const auto& file : files) {
        const auto path = path_text(file.lexically_relative(root));
        const bool allowed = std::ranges::any_of(patterns.as_array(), [&](const auto& pattern) -> bool { return glob_match(path,pattern.template get<std::string>()); });
        if (allowed) { boundaries.push_back(path); }
        for (auto& finding : check_source(path,read_text(file),allowed).as_array()) { if (finding.at("severity").get<std::string>() == "error") { ok = false; } findings.push_back(std::move(finding)); }
    }
    return {{"schema_version",1},{"files_scanned",files.size()},{"boundaries",std::move(boundaries)},{"findings",std::move(findings)},{"ok",ok}};
}
}
