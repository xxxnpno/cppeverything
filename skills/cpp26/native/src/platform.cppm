export module cppe.platform;
import std;
import cppe.data;

namespace cppe {
auto read_processor_model() -> std::string;
}

export namespace cppe {
using Environment = std::map<std::string, std::string>;
struct Observation {
    std::optional<std::int64_t> returncode;
    std::string out;
    std::string err;
    double seconds{};
    std::optional<std::string> failure;
    std::string detail;
    [[nodiscard]] auto same_result(const Observation& other) const -> bool {
        return !failure && !other.failure && returncode == other.returncode && out == other.out &&
               err == other.err;
    }
};
[[nodiscard]] auto windows() noexcept -> bool;
[[nodiscard]] auto configure_binary_io() noexcept -> bool;
auto create_report(const std::filesystem::path& path, std::string_view contents) -> void;
[[nodiscard]] auto install_report(const std::filesystem::path& staged, const std::filesystem::path& path,
                                  bool replace_existing) noexcept -> std::error_code;
[[nodiscard]] auto executable_path() -> std::filesystem::path;
[[nodiscard]] auto executable_file(const std::filesystem::path& path) -> bool;
[[nodiscard]] auto native_arguments(int argc, char* argv[]) -> std::vector<std::string>;
[[nodiscard]] auto environment() -> Environment;
[[nodiscard]] auto environment_value(std::string_view key) -> std::string;
[[nodiscard]] auto environment_name_equal(std::string_view left, std::string_view right) -> bool;
[[nodiscard]] auto path_component_equal(const std::filesystem::path& left, const std::filesystem::path& right)
    -> bool;
[[nodiscard]] auto physical_location(const std::filesystem::path& path, const std::ifstream* file = nullptr)
    -> std::filesystem::path;
enum class EntryKind { file, directory, skip };
[[nodiscard]] auto entry_kind(const std::filesystem::directory_entry& entry) -> EntryKind;
[[nodiscard]] auto platform_description() -> std::string;
[[nodiscard]] auto machine_description() -> std::string;
[[nodiscard]] auto processor_description() noexcept -> std::string {
    // Missing or malformed optional hardware metadata must never block a benchmark.
    try {
        const auto raw = read_processor_model();
        const auto first = raw.find_first_not_of(" \t");
        if (first == raw.npos) {
            return {};
        }
        auto model = raw.substr(first, raw.find_last_not_of(" \t") - first + 1);
        if (std::ranges::any_of(model, [](unsigned char c) { return c < 32 || c == 127; })) {
            return {};
        }
        validate_utf8(model);
        return model;
    } catch (...) {
        return {};
    }
}
[[nodiscard]] auto observe(const std::vector<std::string>& arguments, const std::filesystem::path& cwd,
                           std::string_view input = {}, double timeout = 10,
                           std::size_t output_limit = 8 * 1024 * 1024,
                           const std::optional<Environment>& variables = std::nullopt) -> Observation;
}
