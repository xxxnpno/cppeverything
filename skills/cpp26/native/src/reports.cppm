export module cppe.reports;
import std;
import cppe.common;

export namespace cppe {
auto build_folder(const fs::path& project, std::string_view mode, bool sanitize,
                  const std::optional<fs::path>& supplied) -> fs::path {
    const auto suffix = lower(std::string(mode)) + (sanitize ? "-sanitize" : "");
    auto build = resolved(supplied.value_or(project / "build" / suffix));
    // weakly_canonical can retain a trailing separator until the directory exists.
    if (!build.has_filename() && build.has_relative_path()) {
        build = build.parent_path();
    }
    return build;
}

auto same_directory(const fs::path& saved, const fs::path& current) -> bool {
    // Directory identity respects case sensitivity on the actual volume.
    std::error_code error;
    return saved.is_absolute() && current.is_absolute() && fs::equivalent(saved, current, error) && !error;
}

constexpr std::array managed_reports{"verification.json", "cppe-profile.json", "capabilities.json",
                                     "ctest.xml"};

auto check_build_destination(const fs::path& build, const fs::path& target) -> void {
    const auto file = resolved(target);
    for (const auto name : {"verification.json", "cppe-profile.json", "capabilities.json", "ctest.xml",
                            "CMakeCache.txt", "compile_commands.json", "build.ninja", ".ninja_log",
                            ".ninja_deps", "cppe_bench", "cppe_bench.exe", "cppe-sweep.map"}) {
        const auto reserved = build / name;
        if (within_resolved(file, reserved) || within_resolved(reserved, file)) {
            throw std::invalid_argument("Choose a report filename outside the managed build reports: " +
                                        path_text(file));
        }
    }
}

// Build reports have stable names. Accept previous cppe records from this
// project, but never treat an arbitrary file at the requested path as ours.
class BuildReports {
    fs::path directory_;
    std::map<std::string, std::string, std::less<>> expected_;

    static auto single_file(const fs::path& file) -> bool {
        return !fs::is_symlink(file) && fs::is_regular_file(file) && fs::hard_link_count(file) == 1;
    }

    static auto conflict(const fs::path& path) -> void {
        throw std::invalid_argument("Refusing to overwrite an unrelated, linked or changed build report: " +
                                    path_text(path) + ". Choose a fresh --build-dir.");
    }

    static auto require_unchanged(const fs::path& path, std::string_view digest) -> void {
        if (!single_file(path) || file_hash(path) != digest) {
            conflict(path);
        }
    }

    static auto compatible_legacy(const Json& previous, std::string_view name, std::string_view contents)
        -> bool {
        // Older reports have no sidecar hashes. Require the previous proof
        // to describe the actual file before adopting it into the new format.
        if (name == "ctest.xml") {
            // Legacy receipts retain counts only. Unrelated JUnit files may
            // have exactly the same counts, so leave untracked XML untouched.
            return false;
        }
        const auto data = parse_json(contents);
        if (name == "capabilities.json") {
            return data.is_object() && previous.at("capabilities") == data;
        }
        return std::ranges::any_of(previous.at("stages").as_array(), [&](const Json& stage) {
            return stage.value("name", "") == "build-profile" && stage.value("status", "") == "passed" &&
                   stage.at("details") == data;
        });
    }

    auto write(std::string_view name, std::string_view bytes) -> void {
        const auto path = directory_ / name;
        fs::create_directories(directory_);
        const auto saved = expected_.find(name);
        const auto digest = sha256(bytes);
        if (saved != expected_.end()) {
            require_unchanged(path, saved->second);
            if (saved->second == digest) {
                return;
            }
        }
        // Replace a directory entry only after a complete write. For a first
        // publication, a hard link gives no-replace semantics on NTFS and POSIX.
        const auto temp = directory_ / (std::string(name) + "." + hex(std::random_device{}(), 8) + ".tmp");
        create_report(temp, bytes);
        std::error_code error;
        if (saved == expected_.end()) {
            fs::create_hard_link(temp, path, error);
        } else {
            fs::rename(temp, path, error);
            // A Windows reader may briefly deny delete sharing. Limit the wait
            // to 630 ms and revalidate both files after every pause.
            try {
                for (auto delay = 10; error && windows() && delay <= 320; delay *= 2) {
                    if (error != std::errc::permission_denied &&
                        error != std::errc::device_or_resource_busy) {
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds{delay});
                    require_unchanged(path, saved->second);
                    require_unchanged(temp, digest);
                    fs::rename(temp, path, error);
                }
            } catch (...) {
                std::error_code ignored;
                fs::remove(temp, ignored);
                throw;
            }
        }
        if (error || saved == expected_.end()) {
            std::error_code ignored;
            fs::remove(temp, ignored);
        }
        if (error && saved == expected_.end() && !fs::exists(path) && !fs::is_symlink(path)) {
            // Filesystems without hard links still support exclusive creation.
            create_report(path, bytes);
        } else if (error) {
            throw fs::filesystem_error("Cannot update build report", path, error);
        }
        expected_[std::string(name)] = digest;
    }

public:
    BuildReports(const fs::path& root, const fs::path& build) : directory_(build) {
        Json previous;
        for (const std::string_view name : managed_reports) {
            const auto file = build / name;
            if (!fs::exists(file) && !fs::is_symlink(file)) {
                continue;
            }
            if (!single_file(file)) {
                conflict(file);
            }
            const auto bytes = read_bytes(file);
            const auto digest = sha256(bytes);
            bool owned{};
            try {
                if (name == "verification.json") {
                    previous = parse_json(bytes);
                    owned = previous.value("kind", "") == "verification" &&
                            previous.at("stages").is_array() &&
                            same_directory(path_from(previous.value("project", "")), root) &&
                            same_directory(path_from(previous.value("build_dir", "")), build);
                } else if (const auto tracked = previous.find("managed_reports")) {
                    const auto pending = previous.find("pending_report");
                    owned =
                        tracked->value(name, "") == digest || (pending && pending->value(name, "") == digest);
                } else if (!previous.is_null()) {
                    owned = compatible_legacy(previous, name, bytes);
                }
            } catch (const std::exception&) {
                conflict(file);
            }
            if (!owned) {
                conflict(file);
            }
            expected_.emplace(name, digest);
        }
    }

    auto checkpoint(Json& report) -> void {
        Json tracked = Json::object();
        for (const auto& [name, digest] : expected_) {
            if (name != "verification.json") {
                tracked[name] = digest;
            }
        }
        report["managed_reports"] = std::move(tracked);
        write("verification.json", report.dump(2) + "\n");
    }

    auto publish(Json& report, std::string_view name, std::string_view contents) -> void {
        // If interrupted during publication, either the recorded old file or
        // the intended replacement is valid. Other contents remain protected.
        report["pending_report"] = Json{{std::string(name), sha256(contents)}};
        checkpoint(report);
        write(name, contents);
        report.erase("pending_report");
    }
};
}
