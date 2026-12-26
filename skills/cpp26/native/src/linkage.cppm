export module cppe.linkage;
import std;
import cppe.common;
import cppe.disassembly;

export namespace cppe::bench {
// In a GNU ld --cref table the first file on a symbol row owns the
// definition. Indented continuation rows are references, not definitions.
// Match the complete demangled name without relying on a localized heading.
auto defining_file(std::string_view map, std::string_view symbol) -> std::string {
    std::string result;
    for (auto line : map | std::views::split('\n')) {
        const std::string_view text(line);
        if (!text.starts_with(symbol) || text.size() <= symbol.size() ||
            (text[symbol.size()] != ' ' && text[symbol.size()] != '\t')) {
            continue;
        }
        const auto owner = trim(text.substr(symbol.size()));
        if (owner.starts_with("[clone ")) {
            continue;
        }
        if (owner.empty() || !result.empty()) {
            throw std::invalid_argument("Ambiguous GNU ld definition for " + std::string(symbol));
        }
        result = owner;
    }
    if (result.empty()) {
        throw std::invalid_argument("No GNU ld cross-reference for " + std::string(symbol) +
                                    ". Use GNU ld and an externally defined candidate.");
    }
    return result;
}

auto member_offset(std::string_view listing, std::string_view name) -> std::size_t {
    std::optional<std::size_t> offset;
    for (auto line : listing | std::views::split('\n')) {
        const std::string_view row(line);
        const auto separator = row.rfind(" 0x");
        if (separator == row.npos || row.substr(0, separator) != name) {
            continue;
        }
        const auto at = assembly::unsigned_number(trim(row.substr(separator + 3)), 16);
        if (offset || !std::in_range<std::size_t>(at)) {
            throw std::invalid_argument("Ambiguous archive member: " + std::string(name));
        }
        offset = static_cast<std::size_t>(at);
    }
    if (!offset) {
        throw std::invalid_argument("Cannot locate " + std::string(name) + " using GNU ar tO");
    }
    return *offset;
}

// GNU ar tO identifies the payload. Check the regular archive header and
// decimal member length before reading binary bytes, including on Windows.
auto member_digest(std::string_view archive, std::size_t offset) -> std::string {
    if (!archive.starts_with("!<arch>\n") || offset < 68 || offset > archive.size() ||
        archive.substr(offset - 2, 2) != "`\n") {
        throw std::invalid_argument("Expected a regular GNU archive with member offsets");
    }
    const auto size = assembly::unsigned_number(trim(archive.substr(offset - 12, 10)));
    if (!size || size > archive.size() - offset) {
        throw std::invalid_argument("Truncated archive member");
    }
    return sha256(archive.substr(offset, static_cast<std::size_t>(size)));
}

auto archiver(const fs::path& build) -> fs::path {
    // An explicitly selected GCC installation need not be first on PATH.
    constexpr std::string_view prefix = "CMAKE_AR:FILEPATH=";
    const auto cache = read_text(build / "CMakeCache.txt");
    for (auto line : cache | std::views::split('\n')) {
        const std::string_view row(line);
        if (row.starts_with(prefix) && row.size() > prefix.size()) {
            return assembly::tool_path(row.substr(prefix.size()));
        }
    }
    return assembly::tool_path("ar");
}

auto linked_definition(const fs::path& build, const fs::path& object, const Json& artifact,
                       const Json& artifacts, std::string_view name, double timeout) -> Json {
    const auto map = read_bytes(build / "cppe-sweep.map");
    const auto digest = sha256(map);
    if (artifacts.value("link_map_sha256", "") != digest) {
        throw std::runtime_error("Link map changed after verification");
    }
    const auto owner = defining_file(map, name);
    Json evidence{{"definition", owner}, {"link_map_sha256", digest}};
    const auto mismatch = [&] {
        throw std::invalid_argument("--source did not supply the linked candidate " + std::string(name) +
                                    ". The linker selected " + owner);
    };
    if (!owner.ends_with(')')) {
        std::error_code error;
        if (!fs::equivalent(build / path_from(owner), object, error) || error) {
            mismatch();
        }
        return evidence;
    }
    const auto member = path_text(object.filename());
    const auto suffix = "(" + member + ")";
    if (!owner.ends_with(suffix)) {
        mismatch();
    }
    const auto archive = resolved(build / path_from(owner.substr(0, owner.size() - suffix.size())));
    if (!within(archive, build) || !fs::is_regular_file(archive)) {
        throw std::invalid_argument("Expected the candidate archive inside the trial build: " + owner);
    }
    const auto tool = path_text(archiver(build));
    const auto listing = assembly::tool_output({tool, "tO", path_text(archive)}, timeout);
    const auto at = member_offset(listing, member);
    const auto linked = member_digest(read_bytes(archive), at);
    if (linked != artifact.at("sha256").get<std::string>()) {
        mismatch();
    }
    evidence["archiver"] = tool;
    evidence["member_offset"] = at;
    evidence["member_sha256"] = linked;
    return evidence;
}
}
