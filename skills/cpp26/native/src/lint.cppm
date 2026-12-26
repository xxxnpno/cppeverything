export module cppe.lint;
import std;
import cppe.common;

export namespace cppe {
struct Lexed {
    std::string code;
    // Multiple spliced lines can start at the same logical offset.
    std::vector<std::size_t> starts{0};
    [[nodiscard]] auto line_at(std::size_t position) const -> std::size_t {
        return static_cast<std::size_t>(std::ranges::upper_bound(starts, position) - starts.begin());
    }
};

// Keep one byte of classification per possible input byte. The high bit of
// UTF-8 bytes counts as a word continuation for the digit-separator check.
constexpr auto byte_kinds = [] {
    std::array<unsigned char, 256> kinds{};
    for (std::size_t i{}; i < kinds.size(); ++i) {
        if ((i >= 'a' && i <= 'z') || (i >= 'A' && i <= 'Z') || (i >= '0' && i <= '9') || i == '_' ||
            i >= 128) {
            kinds[i] = 1;
        }
    }
    for (const char c : std::string_view("/\"'RuUL")) {
        kinds[static_cast<unsigned char>(c)] |= 2;
    }
    return kinds;
}();

auto word_byte(char character) -> bool {
    return (byte_kinds[static_cast<unsigned char>(character)] & 1) != 0;
}
auto sanitize_source(std::string_view source, bool keep_strings = false) -> Lexed {
    if (source.starts_with("\xef\xbb\xbf")) {
        source.remove_prefix(3);
    }
    Lexed result;
    result.code.reserve(source.size());
    for (std::size_t index{}; index < source.size(); ++index) {
        if (source[index] == '\\' && index + 1 < source.size() &&
            (source[index + 1] == '\n' || source[index + 1] == '\r')) {
            ++index;
            if (source[index] == '\r' && index + 1 < source.size() && source[index + 1] == '\n') {
                ++index;
            }
            result.starts.push_back(result.code.size());
            continue;
        }
        result.code += source[index];
        if (source[index] == '\n') {
            result.starts.push_back(result.code.size());
        }
    }
    auto& code = result.code;
    const auto mask = [&](std::size_t start, std::size_t end) -> void {
        for (auto index = start; index < end; ++index) {
            if (code[index] != '\n') {
                code[index] = ' ';
            }
        }
    };
    for (std::size_t index{}; index < code.size();) {
        if (!(byte_kinds[static_cast<unsigned char>(code[index])] & 2)) {
            ++index;
            continue;
        }
        const auto start = index;
        if (code.compare(index, 2, "//") == 0) {
            const auto end = code.find('\n', index);
            index = end == code.npos ? code.size() : end;
            mask(start, index);
            continue;
        }
        if (code.compare(index, 2, "/*") == 0) {
            const auto end = code.find("*/", index + 2);
            if (end != code.npos) {
                index = end + 2;
                mask(start, index);
                continue;
            }
        }
        auto quote = start;
        if (code[start] == 'u' && code[start + 1] == '8') {
            quote += 2;
        } else if (code[start] == 'u' || code[start] == 'U' || code[start] == 'L') {
            ++quote;
        }
        if (code[quote] == 'R' && code[quote + 1] == '"') {
            const auto raw = quote + 2;
            const auto open = code.find('(', raw);
            if (open != code.npos && open - raw <= 16 &&
                code.substr(raw, open - raw).find_first_of(" ()\\\t\r\n") == code.npos) {
                const auto close = ")" + code.substr(raw, open - raw) + '"';
                const auto end = code.find(close, open + 1);
                if (end != code.npos) {
                    index = end + close.size();
                    if (!keep_strings) {
                        mask(start, index);
                    }
                    continue;
                }
            }
        }
        if (code[quote] == '"' || (code[quote] == '\'' && (start == 0 || (!word_byte(code[start - 1]) &&
                                                                          code[start - 1] != '\'')))) {
            const auto delimiter = code[quote];
            std::size_t end = quote + 1;
            for (; end < code.size(); ++end) {
                if (code[end] == '\\' && end + 1 < code.size()) {
                    ++end;
                    continue;
                }
                if (code[end] == '\n' && delimiter == '\'') {
                    break;
                }
                if (code[end] == delimiter) {
                    ++end;
                    index = end;
                    if (!keep_strings) {
                        mask(start, index);
                    }
                    break;
                }
            }
            if (index != start) {
                continue;
            }
        }
        ++index;
    }
    return result;
}

auto glob_match(std::string_view raw_text, std::string_view raw_pattern) -> bool {
    if (raw_pattern.find_first_of("*?[") == raw_pattern.npos) {
        return raw_text == raw_pattern;
    }
    // fnmatchcase semantics: '*' includes separators; backslash is literal.
    const auto text = utf8_decode(raw_text), pattern = utf8_decode(raw_pattern);
    std::map<std::pair<std::size_t, std::size_t>, bool> memo;
    const auto match = [&](this auto&& self, std::size_t value, std::size_t token) -> bool {
        const auto key = std::pair{value, token};
        if (const auto found = memo.find(key); found != memo.end()) {
            return found->second;
        }
        bool result{};
        if (token == pattern.size()) {
            result = value == text.size();
        } else if (pattern[token] == '*') {
            result = self(value, token + 1) || (value < text.size() && self(value + 1, token));
        } else if (value < text.size()) {
            if (pattern[token] == '?') {
                result = self(value + 1, token + 1);
            } else if (pattern[token] == '[') {
                auto end = token + 1;
                const bool negate = end < pattern.size() && pattern[end] == '!';
                if (negate) {
                    ++end;
                }
                if (end < pattern.size() && pattern[end] == ']') {
                    ++end;
                }
                end = pattern.find(']', end);
                if (end == pattern.npos) {
                    result = text[value] == '[' && self(value + 1, token + 1);
                } else {
                    bool included{};
                    for (auto index = token + 1 + static_cast<std::size_t>(negate); index < end; ++index) {
                        if (index + 2 < end && pattern[index + 1] == '-') {
                            included = included ||
                                       (text[value] >= pattern[index] && text[value] <= pattern[index + 2]);
                            index += 2;
                        } else {
                            included = included || text[value] == pattern[index];
                        }
                    }
                    result = included != negate && self(value + 1, end + 1);
                }
            } else {
                result = text[value] == pattern[token] && self(value + 1, token + 1);
            }
        }
        memo[key] = result;
        return result;
    };
    return match(0, 0);
}
struct Token {
    std::string_view text;
    std::size_t offset;
};

auto lex(std::string_view code) -> std::vector<Token> {
    std::vector<Token> tokens;
    tokens.reserve(code.size() / 5);
    for (std::size_t next{}; next < code.size();) {
        const auto start = next;
        const auto first = code[next++];
        if (std::string_view(" \t\r\n\v\f").contains(first)) {
            continue;
        }
        if (word_byte(first)) {
            while (next < code.size() && word_byte(code[next])) {
                ++next;
            }
        } else if (first == ':' && next < code.size() && code[next] == ':') {
            ++next;
        } else if (first == '.' && code.substr(next, 2) == "..") {
            next += 2;
        }
        tokens.push_back({code.substr(start, next - start), start});
    }
    return tokens;
}

auto ascii_letter(char first) -> bool {
    return (first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z');
}
auto identifier(std::string_view text) -> bool {
    return !text.empty() && (text.front() == '_' || ascii_letter(text.front()));
}
auto vague_parameter(std::string_view name) -> bool {
    if (name.empty() || !ascii_letter(name.front())) {
        return false;
    }
    name.remove_prefix(1);
    return name == "s" || name.find_first_not_of("0123456789") == name.npos;
}

auto check_source(std::string_view path, std::string_view source, bool allowed = false) -> Json {
    const auto lexed = sanitize_source(source);
    const auto& code = lexed.code;
    Json findings = Json::array();
    const auto add = [&](std::size_t position, std::string_view rule, std::string_view severity,
                         std::string_view message) {
        findings.push_back(Json{{"path", path},
                                {"line", lexed.line_at(position)},
                                {"rule", rule},
                                {"severity", severity},
                                {"message", message}});
    };
    const auto extension = lower(path_text(path_from(path).extension()));
    if (!allowed && (extension == ".h" || extension == ".hpp" || extension == ".hxx" || extension == ".hh")) {
        add(0, "CPPE002", "error", "Use a named module interface (.cppm) instead of a project header.");
    }
    if (!allowed) {
        for (std::size_t start{}; start < code.size();) {
            const auto first = code.find_first_not_of(" \t", start);
            if (first == code.npos) {
                break;
            }
            if (code[first] == '#' || (code[first] == '%' && code[first + 1] == ':')) {
                add(start, "CPPE001", "error",
                    "Preprocessor directive in application code; use modules/constexpr or an explicit "
                    "platform boundary.");
            }
            const auto end = code.find('\n', first);
            if (end == code.npos) {
                break;
            }
            start = end + 1;
        }
    }

    // One token pass for all rules. Word boundaries, spaces around :: and
    // comment masking are shared by every check. This is still a lexical policy.
    const auto tokens = lex(code);
    const auto at = [&](std::size_t index) -> std::string_view {
        return index < tokens.size() ? tokens[index].text : std::string_view{};
    };
    bool exported{};
    std::vector<std::size_t> angles;
    for (std::size_t i{}; i < tokens.size(); ++i) {
        const auto [word, position] = tokens[i];
        const auto previous = i ? at(i - 1) : std::string_view{};
        if (word == "using" && at(i + 1) == "namespace" && at(i + 2) == "std" && at(i + 3) == ";") {
            add(position, "CPPE003", "warning", "Keep std names qualified, especially in module interfaces.");
        } else if (word == "new" || (word == "delete" && previous != "=") || word == "malloc" ||
                   word == "calloc" || word == "realloc" || word == "free") {
            add(position, "CPPE004", "warning",
                "Review manual allocation/ownership; prefer values, containers and RAII. Placement new may "
                "be intentional.");
        } else if (word == "std" && at(i + 1) == "::") {
            const auto member = at(i + 2);
            if (member == "endl") {
                add(position, "CPPE005", "warning",
                    "Use a newline unless flushing on every write is required.");
            } else if (member == "enable_if" || member == "enable_if_t") {
                add(position, "CPPE013", "warning",
                    "Prefer an appropriate standard concept/requires clause for new C++26 interfaces; "
                    "preserve necessary legacy interoperation.");
            } else if (previous == "return" && member == "move" && at(i + 3) == "(" &&
                       identifier(at(i + 4)) && at(i + 5) == ")" && at(i + 6) == ";") {
                add(tokens[i - 1].offset, "CPPE011", "warning",
                    "Review return std::move(name): a returned local normally benefits from elision/implicit "
                    "move; do not rewrite intentional transfers blindly.");
            }
        } else if (word == "reinterpret_cast" && at(i + 1) == "<") {
            add(position, "CPPE006", "warning",
                "Review representation, alignment and lifetime; isolate low-level boundaries.");
        } else if (word == "import" && at(i + 1) == "<") {
            add(previous == "export" ? tokens[i - 1].offset : position, "CPPE007", "error",
                "Use import std or a named module; this CMake profile does not support header units.");
        } else if (word == "export" && at(i + 1) == "module" && identifier(at(i + 2))) {
            exported = true;
        } else if (word == "int" && at(i + 1) == "main" && at(i + 2) == "(") {
            add(position, "CPPE010", "warning",
                "Use the project convention auto main(...) -> int; int remains the required result type.");
        } else if (word == "NULL") {
            add(position, "CPPE012", "warning", "Use nullptr for a null pointer value in new C++ code.");
        } else if (word == "<" && (previous == "template" || !angles.empty())) {
            angles.push_back(i);
        } else if (word == ">" && !angles.empty()) {
            const auto start = angles.back();
            angles.pop_back();
            if (!angles.empty()) {
                continue;
            }
            for (auto k = start + 1; k < i; ++k) {
                if (at(k) != "typename" && at(k) != "class") {
                    continue;
                }
                const auto name = k + (at(k + 1) == "..." ? 2 : 1);
                if (name < i && vague_parameter(at(name))) {
                    add(tokens[name].offset, "CPPE009", "warning",
                        "Name template parameter '" + std::string(at(name)) +
                            "' by its role, such as Element, Range, Enum or ValueTypes.");
                }
            }
        }
    }
    if (!exported && (extension == ".cppm" || extension == ".ixx")) {
        add(0, "CPPE008", "error",
            "Module interface must declare export module <name> (including interface partitions).");
    }
    std::ranges::stable_sort(findings.as_array(), [](const auto& left, const auto& right) -> bool {
        const auto first = left.at("line").template get<std::size_t>(),
                   second = right.at("line").template get<std::size_t>();
        return first != second ? first < second
                               : left.at("rule").template get<std::string>() <
                                     right.at("rule").template get<std::string>();
    });
    return findings;
}
auto lint(const fs::path& directory, Json* fingerprints = nullptr) -> Json {
    const auto root = resolved(directory);
    if (!fs::is_directory(root)) {
        throw std::invalid_argument("Project directory does not exist: " + path_text(root));
    }
    const auto settings = config(root);
    const auto policy = settings.value("policy", Json::object());
    const auto scan = settings.value("scan", Json::object());
    if (!policy.is_object() || !scan.is_object()) {
        throw std::invalid_argument("policy and scan must be TOML tables");
    }
    const auto patterns = policy.value("allow_preprocessor", Json::array());
    const auto roots = scan.value("roots", Json(Strings{"."}));
    const auto strings = [](const Json& values) -> bool {
        return values.is_array() && std::ranges::all_of(values.as_array(), [](const auto& value) -> bool {
                   return value.is_string();
               });
    };
    if (!strings(patterns)) {
        throw std::invalid_argument("policy.allow_preprocessor must be an array of relative glob strings");
    }
    if (!strings(roots) || roots.empty()) {
        throw std::invalid_argument("scan.roots must be a nonempty array of relative directory strings");
    }
    const auto boundaries_config = patterns.get<Strings>();
    const std::set<std::string> suffixes{".cpp", ".cppm", ".cc", ".cxx", ".ixx", ".h", ".hpp", ".hxx", ".hh"};
    const std::set<std::string> ignored{".git",  ".venv",  "__pycache__", "gcm.cache",
                                        "build", "vendor", "third_party"};
    std::set<fs::path> files;
    for (const auto& value : roots.as_array()) {
        const auto folder = resolved(root / path_from(value.get<std::string>()));
        if (!within_resolved(folder, root) || !fs::is_directory(folder)) {
            throw std::invalid_argument("Scan directory must exist inside the project: " +
                                        value.get<std::string>());
        }
        for (auto iterator = fs::recursive_directory_iterator(folder);
             iterator != fs::recursive_directory_iterator{}; ++iterator) {
            const auto& file = *iterator;
            const auto relative = file.path().lexically_relative(root);
            const bool skip = std::ranges::any_of(relative, [&](const auto& component) -> bool {
                return ignored.contains(path_text(component));
            });
            if (skip) {
                if (file.is_directory()) {
                    iterator.disable_recursion_pending();
                }
                continue;
            }
            if (file.is_regular_file() && suffixes.contains(lower(path_text(file.path().extension()))) &&
                within_resolved(resolved(file.path()), root)) {
                files.insert(file.path());
            }
        }
    }
    Json findings = Json::array(), boundaries = Json::array();
    bool ok = !files.empty();
    for (const auto& file : files) {
        const auto path = path_text(file.lexically_relative(root));
        const bool allowed = std::ranges::any_of(
            boundaries_config, [&](const auto& pattern) -> bool { return glob_match(path, pattern); });
        if (allowed) {
            boundaries.push_back(path);
        }
        auto bytes = read_bytes(file);
        if (fingerprints) {
            const auto digest = sha256(bytes);
            if (const auto previous = fingerprints->find(path); previous && *previous != Json(digest)) {
                throw std::runtime_error("Source changed before lint: " + path);
            }
            (*fingerprints)[path] = digest;
        }
        for (auto& finding : check_source(path, normalize_text(std::move(bytes)), allowed).as_array()) {
            if (finding.at("severity").get<std::string>() == "error") {
                ok = false;
            }
            findings.push_back(std::move(finding));
        }
    }
    return {{"schema_version", 1},
            {"files_scanned", files.size()},
            {"boundaries", std::move(boundaries)},
            {"findings", std::move(findings)},
            {"ok", ok}};
}
}
