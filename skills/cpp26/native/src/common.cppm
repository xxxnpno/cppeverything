export module cppe.common;
import std;
export import cppe.data;
export import cppe.platform;

export namespace cppe {
namespace fs = std::filesystem;
using Strings = std::vector<std::string>;
struct Context {
    fs::path skill;
    fs::path executable;
    std::string python = "python";
};

auto path_text(const fs::path& path) -> std::string {
    const auto utf8 = path.generic_u8string();
    return std::string(utf8.begin(), utf8.end());
}
auto path_from(std::string_view value) -> fs::path {
    return fs::path(std::u8string(value.begin(), value.end()));
}
auto resolved(const fs::path& path) -> fs::path {
    return fs::weakly_canonical(fs::absolute(path));
}
auto within_resolved(const fs::path& child, const fs::path& root) -> bool {
    auto left = child.begin();
    for (const auto& component : root) {
        if (left == child.end() || !path_component_equal(*left, component)) {
            return false;
        }
        ++left;
    }
    return true;
}
auto within(const fs::path& path, const fs::path& parent) -> bool {
    auto file = resolved(path);
    const auto root = resolved(parent);
    if (!within_resolved(file, root)) {
        return false;
    }
    if (windows()) {
        // MinGW can leave junctions in a weakly canonical path. For a new
        // destination verify the nearest existing parent before writing.
        while (!fs::exists(file)) {
            if (file == root || !file.has_relative_path() || fs::is_symlink(file)) {
                return false;
            }
            file = file.parent_path();
        }
        return std::ranges::starts_with(physical_location(file), physical_location(root));
    }
    return true;
}
auto read_stream(std::ifstream& input, const fs::path& path) -> std::string {
    if (!input) {
        throw std::runtime_error("Cannot read file: " + path_text(path));
    }
    std::string result;
    std::array<char, 32768> buffer;
    do {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        result.append(buffer.data(), static_cast<std::size_t>(input.gcount()));
    } while (input);
    if (input.bad()) {
        throw std::runtime_error("Failed reading file: " + path_text(path));
    }
    return result;
}
auto read_bytes(const fs::path& path) -> std::string {
    std::ifstream input(path, std::ios::binary);
    return read_stream(input, path);
}

// Keep lexical names for diagnostics and patterns. Compare normalized physical
// components for containment, then consume the already checked stream.
class SourceTree {
    fs::path location_;

public:
    explicit SourceTree(const fs::path& root) : location_(physical_location(root)) {}
    [[nodiscard]] auto contains(const fs::path& path, const std::ifstream* file = nullptr) const -> bool {
        return std::ranges::starts_with(physical_location(path, file), location_);
    }
    [[nodiscard]] auto read(const fs::path& path) const -> std::optional<std::string> {
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            throw std::runtime_error("Cannot read file: " + path_text(path));
        }
        if (!contains(path, &input)) {
            return {};
        }
        return read_stream(input, path);
    }
    [[nodiscard]] auto require(const fs::path& path) const -> std::string {
        auto bytes = read(path);
        if (!bytes) {
            throw std::invalid_argument("File resolves outside its source tree: " + path_text(path));
        }
        return std::move(*bytes);
    }
};
auto normalize_text(std::string text) -> std::string {
    validate_utf8(text);
    auto write = text.find('\r');
    if (write == text.npos) {
        return text;
    }
    for (auto read = write; read < text.size(); ++read) {
        const auto character = text[read];
        if (character == '\r') {
            text[write++] = '\n';
            if (read + 1 < text.size() && text[read + 1] == '\n') {
                ++read;
            }
        } else {
            text[write++] = character;
        }
    }
    text.resize(write);
    return text;
}
auto read_text(const fs::path& path) -> std::string {
    return normalize_text(read_bytes(path));
}
auto write_bytes(const fs::path& path, std::string_view data) -> void {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output || !output.write(data.data(), static_cast<std::streamsize>(data.size()))) {
        throw std::runtime_error("Cannot write file: " + path_text(path));
    }
    output.close();
    if (!output) {
        throw std::runtime_error("Failed closing file: " + path_text(path));
    }
}
auto write_json(const fs::path& path, const Json& value) -> void {
    write_bytes(path, value.dump(2) + "\n");
}
auto read_json(const fs::path& path) -> Json {
    return parse_json(read_bytes(path));
}
auto config(const fs::path& root, const SourceTree& tree) -> Json {
    const auto path = root / "cppe.toml";
    return fs::exists(path) ? parse_toml(tree.require(path)) : Json::object();
}
auto config(const fs::path& root) -> Json {
    return config(root, SourceTree(root));
}
auto replace_all(std::string text, std::string_view before, std::string_view after) -> std::string {
    if (before.empty()) {
        throw std::invalid_argument("Empty replacement pattern");
    }
    std::size_t position{};
    while ((position = text.find(before, position)) != std::string::npos) {
        text.replace(position, before.size(), after);
        position += after.size();
    }
    return text;
}
auto trim(std::string_view text) -> std::string {
    constexpr std::string_view whitespace = " \t\r\n\f\v";
    const auto first = text.find_first_not_of(whitespace);
    return first == std::string_view::npos
               ? ""
               : std::string(text.substr(first, text.find_last_not_of(whitespace) - first + 1));
}
auto lower(std::string text) -> std::string {
    for (auto& character : text) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return text;
}
auto split(std::string_view text, char delimiter) -> Strings {
    Strings result;
    std::size_t start{};
    do {
        const auto end = text.find(delimiter, start);
        result.emplace_back(text.substr(start, end == text.npos ? end : end - start));
        if (end == text.npos) {
            break;
        }
        start = end + 1;
    } while (true);
    return result;
}
auto join(const Strings& values, std::string_view delimiter) -> std::string {
    std::string result;
    for (const auto& value : values) {
        if (!result.empty()) {
            result += delimiter;
        }
        result += value;
    }
    return result;
}
auto unique(Strings values, bool sort = false) -> Strings {
    Strings result;
    for (auto& value : values) {
        if (std::ranges::find(result, value) == result.end()) {
            result.push_back(std::move(value));
        }
    }
    if (sort) {
        std::ranges::sort(result);
    }
    return result;
}
auto timestamp() -> std::string {
    return format_timestamp();
}
auto seconds_since(std::chrono::steady_clock::time_point start) -> double {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

class TemporaryDirectory {
    fs::path root_;

public:
    explicit TemporaryDirectory(std::string_view prefix) {
        std::random_device random;
        for (std::size_t attempt{}; attempt < 64; ++attempt) {
            auto path =
                fs::temp_directory_path() / (std::string(prefix) + hex(random(), 8) + hex(random(), 8));
            if (fs::create_directory(path)) {
                root_ = resolved(path);
                return;
            }
        }
        throw std::runtime_error("Cannot create a unique temporary directory");
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete("A temporary directory has one owner");
    auto operator=(const TemporaryDirectory&)
        -> TemporaryDirectory& = delete("A temporary directory has one owner");
    ~TemporaryDirectory() {
        std::error_code error;
        if (!root_.empty() && root_.parent_path() == resolved(fs::temp_directory_path())) {
            fs::remove_all(root_, error);
        }
    }
    [[nodiscard]] auto path() const -> const fs::path& { return root_; }
};

class Sha256 {
    std::array<std::uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<unsigned char, 64> block_{};
    std::size_t used_{};
    std::uint64_t bytes_{};
    auto compress() -> void {
        constexpr std::array<std::uint32_t, 64> constants{
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::array<std::uint32_t, 64> words{};
        for (std::size_t index{}; index < 16; ++index) {
            for (std::size_t byte{}; byte < 4; ++byte) {
                words[index] = (words[index] << 8) | block_[4 * index + byte];
            }
        }
        for (std::size_t index = 16; index < 64; ++index) {
            const auto small0 =
                std::rotr(words[index - 15], 7) ^ std::rotr(words[index - 15], 18) ^ (words[index - 15] >> 3);
            const auto small1 =
                std::rotr(words[index - 2], 17) ^ std::rotr(words[index - 2], 19) ^ (words[index - 2] >> 10);
            words[index] = words[index - 16] + small0 + words[index - 7] + small1;
        }
        auto work = state_;
        for (std::size_t index{}; index < 64; ++index) {
            const auto large1 = std::rotr(work[4], 6) ^ std::rotr(work[4], 11) ^ std::rotr(work[4], 25);
            const auto choose = (work[4] & work[5]) ^ (~work[4] & work[6]);
            const auto first = work[7] + large1 + choose + constants[index] + words[index];
            const auto large0 = std::rotr(work[0], 2) ^ std::rotr(work[0], 13) ^ std::rotr(work[0], 22);
            const auto majority = (work[0] & work[1]) ^ (work[0] & work[2]) ^ (work[1] & work[2]);
            work = {first + large0 + majority, work[0], work[1], work[2],
                    work[3] + first,           work[4], work[5], work[6]};
        }
        for (std::size_t index{}; index < state_.size(); ++index) {
            state_[index] += work[index];
        }
        used_ = 0;
    }

public:
    auto update(std::string_view bytes) -> void {
        bytes_ += bytes.size();
        for (const char byte : bytes) {
            block_[used_++] = static_cast<unsigned char>(byte);
            if (used_ == 64) {
                compress();
            }
        }
    }
    auto finish() -> std::string {
        const auto bits = bytes_ * 8;
        block_[used_++] = 128;
        if (used_ > 56) {
            std::fill(block_.begin() + static_cast<std::ptrdiff_t>(used_), block_.end(), 0);
            compress();
        }
        std::fill(block_.begin() + static_cast<std::ptrdiff_t>(used_), block_.begin() + 56, 0);
        for (std::size_t index{}; index < 8; ++index) {
            block_[63 - index] = static_cast<unsigned char>(bits >> (8 * index));
        }
        compress();
        std::string result;
        for (const auto word : state_) {
            result += hex(word, 8);
        }
        return result;
    }
};
auto sha256(std::string_view text) -> std::string {
    Sha256 hash;
    hash.update(text);
    return hash.finish();
}
auto file_hash(const fs::path& path, const SourceTree* scope = nullptr) -> std::string {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot hash file: " + path_text(path));
    }
    if (scope && !scope->contains(path, &file)) {
        throw std::invalid_argument("File resolves outside its source tree: " + path_text(path));
    }
    Sha256 hash;
    std::array<char, 65536> buffer;
    while (file) {
        file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        hash.update({buffer.data(), static_cast<std::size_t>(file.gcount())});
    }
    if (file.bad()) {
        throw std::runtime_error("Failed hashing file: " + path_text(path));
    }
    return hash.finish();
}

auto base64_encode(std::string_view bytes) -> std::string {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (std::size_t index{}; index < bytes.size(); index += 3) {
        const auto first = static_cast<unsigned char>(bytes[index]);
        const auto second = index + 1 < bytes.size() ? static_cast<unsigned char>(bytes[index + 1]) : 0U;
        const auto third = index + 2 < bytes.size() ? static_cast<unsigned char>(bytes[index + 2]) : 0U;
        const auto value = (first << 16) | (second << 8) | third;
        result += alphabet[(value >> 18) & 63];
        result += alphabet[(value >> 12) & 63];
        result += index + 1 < bytes.size() ? alphabet[(value >> 6) & 63] : '=';
        result += index + 2 < bytes.size() ? alphabet[value & 63] : '=';
    }
    return result;
}
auto base64_decode(std::string_view text) -> std::string {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    std::uint32_t accumulator{};
    unsigned bits{};
    bool padded{};
    std::size_t padding{}, symbols{};
    for (const char character : text) {
        if (character == '=') {
            padded = true;
            ++padding;
            continue;
        }
        const auto value = alphabet.find(character);
        if (padded || value == alphabet.npos) {
            throw std::invalid_argument("Invalid base64 input");
        }
        accumulator = (accumulator << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        ++symbols;
        if (bits >= 8) {
            bits -= 8;
            result += static_cast<char>((accumulator >> bits) & 255);
        }
    }
    if ((symbols % 4 == 0 && padding != 0) || symbols % 4 == 1 || (symbols % 4 == 2 && padding != 2) ||
        (symbols % 4 == 3 && padding != 1)) {
        throw std::invalid_argument("Invalid base64 padding");
    }
    return result;
}
}
