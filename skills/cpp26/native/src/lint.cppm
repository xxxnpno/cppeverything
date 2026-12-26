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
    for (const char c : std::string_view(" \t\r\n\v\f")) {
        kinds[static_cast<unsigned char>(c)] |= 4;
    }
    return kinds;
}();

auto word_byte(char character) -> bool {
    return (byte_kinds[static_cast<unsigned char>(character)] & 1) != 0;
}
auto space_byte(char character) -> bool {
    return (byte_kinds[static_cast<unsigned char>(character)] & 4) != 0;
}
auto sanitize_source(std::string_view source, bool keep_strings = false) -> Lexed {
    if (source.starts_with("\xef\xbb\xbf")) {
        source.remove_prefix(3);
    }
    Lexed result;
    result.starts.reserve(1 + source.size() / 48);
    auto& code = result.code;
    code.reserve(source.size());
    std::vector<std::size_t> splices;
    // Search for physical lines in bulk and copy uninterrupted spans once.
    // C++23 permits horizontal whitespace between a backslash and the newline.
    std::size_t begin{};
    for (std::size_t line{}; line < source.size();) {
        const auto newline = source.find('\n', line);
        if (newline == source.npos) {
            break;
        }
        auto end = newline;
        while (end > line && space_byte(source[end - 1])) {
            --end;
        }
        if (end > line && source[end - 1] == '\\') {
            code.append(source.data() + begin, end - 1 - begin);
            begin = newline + 1;
            splices.push_back(code.size());
        }
        line = newline + 1;
        result.starts.push_back(code.size() + (line - begin));
    }
    code.append(source.substr(begin));
    const auto digit_separator = [&](std::size_t mark) {
        if (!word_byte(code[mark + 1])) {
            return false;
        }
        // A character literal can directly follow a keyword, as in return'"'.
        // Inspect only the preceding chunk of a number, including hex fractions.
        auto first = mark;
        while (first && (word_byte(code[first - 1]) || code[first - 1] == '.')) {
            --first;
        }
        if (first && code[first - 1] == '\'') {
            return true;
        }
        if (code[first] == '.') {
            ++first;
        }
        return code[first] >= '0' && code[first] <= '9';
    };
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
        if (code[start] == '/' && code[start + 1] == '/') {
            const auto end = code.find('\n', index);
            index = end == code.npos ? code.size() : end;
            std::fill_n(code.data() + start, index - start, ' ');
            continue;
        }
        if (code[start] == '/' && code[start + 1] == '*') {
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
            const auto prefix = std::string_view(code).substr(raw, 17);
            const auto length = prefix.find('(');
            const auto delimiter = prefix.substr(0, length);
            if (length != prefix.npos && delimiter.find_first_of(" ()\\\t\v\f\r\n") == delimiter.npos) {
                const auto close = ")" + std::string(delimiter) + '"';
                auto end = code.find(close, raw + length + 1);
                // A raw literal retains its physical spelling. A closing
                // delimiter assembled by line splicing is part of its body.
                while (end != code.npos && !splices.empty()) {
                    const auto splice = std::ranges::upper_bound(splices, end);
                    if (splice == splices.end() || *splice >= end + close.size()) {
                        break;
                    }
                    end = code.find(close, end + 1);
                }
                if (end != code.npos) {
                    index = end + close.size();
                    if (!keep_strings) {
                        mask(start, index);
                    }
                    continue;
                }
            }
        }
        if (code[quote] == '"' || (code[quote] == '\'' && (quote != start || !digit_separator(quote)))) {
            const auto delimiter = code[quote];
            std::size_t end = quote + 1;
            for (; end < code.size(); ++end) {
                if (code[end] == '\\' && end + 1 < code.size()) {
                    ++end;
                    continue;
                }
                if (code[end] == '\n') {
                    break;
                }
                if (code[end] == delimiter) {
                    ++end;
                    index = end;
                    if (!keep_strings) {
                        std::fill_n(code.data() + start, index - start, ' ');
                        if (delimiter == '"' && quote == start) {
                            code[start] = '"'; // A quoted import still has a header name.
                        }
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

// Return the number of pattern code points consumed by a single match.
// '*' is handled by the caller. A dangling '[' denotes a literal character.
auto match_atom(std::u32string_view pattern, char32_t value) -> std::size_t {
    if (pattern.empty()) {
        return 0;
    }
    if (pattern.front() != '[') {
        return pattern.front() == '?' || pattern.front() == value ? 1 : 0;
    }
    const bool negate = pattern.starts_with(U"[!");
    const std::size_t begin = negate ? 2 : 1;
    const auto skip = begin < pattern.size() && pattern[begin] == ']' ? 1U : 0U;
    const auto end = pattern.find(']', begin + skip);
    if (end == pattern.npos) {
        return value == '[' ? 1 : 0;
    }
    bool included{};
    for (auto i = begin; i < end; ++i) {
        if (i + 2 < end && pattern[i + 1] == '-') {
            included = included || (value >= pattern[i] && value <= pattern[i + 2]);
            i += 2;
        } else {
            included = included || value == pattern[i];
        }
    }
    return included != negate ? end + 1 : 0;
}

auto glob_match(std::string_view raw_text, std::string_view raw_pattern) -> bool {
    if (raw_pattern.find_first_of("*?[") == raw_pattern.npos) {
        return raw_text == raw_pattern;
    }
    // Like fnmatchcase, '*' includes separators and '?' consumes a Unicode
    // scalar. Only the most recent star needs a retry position.
    const auto text = utf8_decode(raw_text), pattern = utf8_decode(raw_pattern);
    const std::u32string_view glob(pattern);
    std::size_t value{}, token{}, retry{}, resume = glob.npos;
    while (value < text.size()) {
        if (token < glob.size() && glob[token] == '*') {
            resume = ++token;
            retry = value;
        } else if (const auto count = match_atom(glob.substr(token), text[value])) {
            token += count;
            ++value;
        } else if (resume != glob.npos) {
            value = ++retry;
            token = resume;
        } else {
            return false;
        }
    }
    return glob.find_first_not_of('*', token) == glob.npos;
}

auto lex(std::string_view code) -> std::vector<std::string_view> {
    std::vector<std::string_view> tokens;
    // Reserve room for punctuation on short lines. Views borrow the sanitized
    // input, so token offsets can be recovered only when a diagnostic needs one.
    tokens.reserve(code.size() / 3 + 8);
    const auto end = code.end();
    for (auto next = code.begin(); next != end;) {
        const auto start = next;
        const auto first = *next++;
        const auto kind = byte_kinds[static_cast<unsigned char>(first)];
        if (kind & 4) {
            continue;
        }
        if (kind & 1) {
            while (next != end && word_byte(*next)) {
                ++next;
            }
        } else if (first == ':' && next != end && *next == ':') {
            ++next;
        } else if (first == '.' && end - next >= 2 && next[0] == '.' && next[1] == '.') {
            next += 2;
        }
        tokens.emplace_back(start, next);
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
    // One token pass for all rules. Word boundaries, spaces around :: and
    // comment masking are shared by every check. This is still a lexical policy.
    const auto tokens = lex(code);
    const auto at = [&](std::size_t index) -> std::string_view {
        return index < tokens.size() ? tokens[index] : std::string_view{};
    };
    const auto offset = [&](std::size_t index) {
        return static_cast<std::size_t>(tokens[index].data() - code.data());
    };
    const auto header_import = [&](std::size_t index) {
        // 'import' can also name an ordinary variable or a function template.
        const auto first = index && at(index - 1) == "export" ? index - 1 : index;
        if (first && at(first - 1) != ";" && at(first - 1) != "}") {
            const auto prior = offset(first - 1);
            if (!std::string_view(code.data() + prior, offset(first) - prior).contains('\n')) {
                return false;
            }
        }
        // Quoted header names retain their opening quote after masking.
        if (at(index + 1) == "\"") {
            return true;
        }
        if (at(index + 1) != "<") {
            return false;
        }
        for (auto end = index + 2; end < tokens.size(); ++end) {
            const auto part = at(end);
            if (part == ">") {
                return end != index + 2 && (at(end + 1) == ";" || (at(end + 1) == "[" && at(end + 2) == "["));
            }
            if (part == ";" || part == "<" || part == "{" || part == "}") {
                break;
            }
        }
        return false;
    };
    bool exported{};
    std::size_t depth{}, start_angle{};
    std::size_t grouped{};
    for (std::size_t i{}; i < tokens.size(); ++i) {
        const auto word = tokens[i];
        const auto position = offset(i);
        const auto previous = i ? at(i - 1) : std::string_view{};
        // The shortest policy keywords are three bytes. Handle punctuation
        // before any multi-byte comparisons and skip other short tokens.
        if (word.size() < 3) {
            const auto c = word.front();
            if (!allowed && (c == '#' || (c == '%' && code[position + 1] == ':'))) {
                auto start = position;
                while (start && code[start - 1] != '\n' && space_byte(code[start - 1])) {
                    --start;
                }
                if (!start || code[start - 1] == '\n') {
                    add(position, "CPPE001", "error",
                        "Preprocessor directive in application code; use modules/constexpr or an explicit "
                        "platform boundary.");
                }
            } else if (depth && (c == '(' || c == '[' || c == '{')) {
                ++grouped;
            } else if (grouped && (c == ')' || c == ']' || c == '}')) {
                --grouped;
            } else if (!grouped && c == '<' && (previous == "template" || depth)) {
                // Only the outer template list is scanned when its last angle closes.
                if (!depth) {
                    start_angle = i;
                }
                ++depth;
            } else if (!grouped && c == '>' && depth) {
                if (--depth) {
                    continue;
                }
                for (auto k = start_angle + 1; k < i; ++k) {
                    if (at(k) != "typename" && at(k) != "class") {
                        continue;
                    }
                    const auto name = k + (at(k + 1) == "..." ? 2 : 1);
                    if (name < i && vague_parameter(at(name))) {
                        add(offset(name), "CPPE009", "warning",
                            "Name template parameter '" + std::string(at(name)) +
                                "' by its role, such as Element, Range, Enum or ValueTypes.");
                    }
                }
            }
            continue;
        }
        if (!allowed && word == "_Pragma" && at(i + 1) == "(") {
            add(position, "CPPE001", "error", "Isolate _Pragma in an explicit platform boundary.");
        } else if (word == "using" && at(i + 1) == "namespace") {
            const auto name = i + (at(i + 2) == "::" ? 3 : 2);
            if (at(name) == "std" && at(name + 1) == ";") {
                add(position, "CPPE003", "warning",
                    "Keep std names qualified, especially in module interfaces.");
            }
        } else if (word == "new" || (word == "delete" && previous != "=") ||
                   ((word == "malloc" || word == "calloc" || word == "realloc" || word == "free") &&
                    (at(i + 1) == "(" || previous == "::" || previous == "&" || previous == "="))) {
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
                add(offset(i - 1), "CPPE011", "warning",
                    "Review return std::move(name): a returned local normally benefits from elision/implicit "
                    "move; do not rewrite intentional transfers blindly.");
            }
        } else if (word == "reinterpret_cast" && at(i + 1) == "<") {
            add(position, "CPPE006", "warning",
                "Review representation, alignment and lifetime; isolate low-level boundaries.");
        } else if (word == "import" && header_import(i)) {
            add(previous == "export" ? offset(i - 1) : position, "CPPE007", "error",
                "Use import std or a named module; this CMake profile does not support header units.");
        } else if (word == "export" && at(i + 1) == "module" && identifier(at(i + 2))) {
            exported = true;
        } else if (word == "int" && at(i + 1) == "main" && at(i + 2) == "(") {
            add(position, "CPPE010", "warning",
                "Use the project convention auto main(...) -> int; int remains the required result type.");
        } else if (word == "NULL") {
            add(position, "CPPE012", "warning", "Use nullptr for a null pointer value in new C++ code.");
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
auto lint(const fs::path& directory, Json* fingerprints = nullptr, const fs::path* build = nullptr) -> Json {
    const auto root = resolved(directory);
    if (!fs::is_directory(root)) {
        throw std::invalid_argument("Project directory does not exist: " + path_text(root));
    }
    const SourceTree tree(root);
    const auto settings = config(root, tree);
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
    // Verification also depends on C, linker and CMake inputs. Keep these
    // bytes in the same deterministic snapshot without applying C++ policy.
    enum class Input { cpp, build_only };
    std::map<fs::path, Input> files;
    fs::path output;
    if (build && fs::is_directory(*build)) {
        output = physical_location(*build);
    }
    for (const auto& value : roots.as_array()) {
        const auto folder = resolved(root / path_from(value.get<std::string>()));
        if (!within_resolved(folder, root) || !fs::is_directory(folder) || !tree.contains(folder)) {
            throw std::invalid_argument("Scan directory must exist inside the project: " +
                                        value.get<std::string>());
        }
        // Compare physical paths once per root, including aliases and
        // case-sensitive siblings. Only prune a strict descendant.
        fs::path generated;
        if (!output.empty()) {
            const auto source = physical_location(folder);
            auto [input, next] = std::ranges::mismatch(source, output);
            if (next == output.end()) {
                throw std::invalid_argument("Build directory would hide a scan root: " + path_text(folder));
            }
            if (input == source.end()) {
                // lexically_relative can return an empty path for a device
                // path on Windows. Append only the unmatched components.
                generated = folder;
                for (; next != output.end(); ++next) {
                    generated /= *next;
                }
            }
        }
        if (std::ranges::any_of(folder.lexically_relative(root), [&](const auto& component) {
                return ignored.contains(path_text(component));
            })) {
            continue;
        }
        for (auto iterator = fs::recursive_directory_iterator(folder);
             iterator != fs::recursive_directory_iterator{}; ++iterator) {
            const auto& file = *iterator;
            if (ignored.contains(path_text(file.path().filename()))) {
                iterator.disable_recursion_pending();
                continue;
            }
            const auto kind = entry_kind(file);
            if (kind == EntryKind::directory) {
                if (file.path() == generated) {
                    iterator.disable_recursion_pending();
                }
                continue;
            }
            iterator.disable_recursion_pending();
            if (kind != EntryKind::file) {
                continue;
            }
            const auto extension = lower(path_text(file.path().extension()));
            if (suffixes.contains(extension)) {
                files.emplace(file.path(), Input::cpp);
            } else if (fingerprints &&
                       (extension == ".c" || extension == ".def" || extension == ".map" ||
                        extension == ".cmake" || file.path().filename() == "CMakeLists.txt")) {
                files.emplace(file.path(), Input::build_only);
            }
        }
    }
    Json findings = Json::array(), boundaries = Json::array();
    bool ok = true;
    std::size_t scanned{};
    for (const auto& [file, input] : files) {
        auto content = tree.read(file);
        if (!content) {
            continue;
        }
        const auto path = path_text(file.lexically_relative(root));
        auto& bytes = *content;
        if (fingerprints) {
            const auto digest = sha256(bytes);
            if (const auto previous = fingerprints->find(path); previous && *previous != Json(digest)) {
                throw std::runtime_error("Source changed before lint: " + path);
            }
            (*fingerprints)[path] = digest;
        }
        if (input == Input::build_only) {
            continue;
        }
        ++scanned;
        const bool allowed = std::ranges::any_of(
            boundaries_config, [&](const auto& pattern) -> bool { return glob_match(path, pattern); });
        if (allowed) {
            boundaries.push_back(path);
        }
        for (auto& finding : check_source(path, normalize_text(std::move(bytes)), allowed).as_array()) {
            if (finding.at("severity").get<std::string>() == "error") {
                ok = false;
            }
            findings.push_back(std::move(finding));
        }
    }
    return {{"schema_version", 1},
            {"files_scanned", scanned},
            {"boundaries", std::move(boundaries)},
            {"findings", std::move(findings)},
            {"ok", ok && scanned != 0}};
}
}
