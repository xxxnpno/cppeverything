module;
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

module cppe.platform;
import std;

namespace cppe {
namespace {
class Descriptor {
    int value_ = -1;

public:
    Descriptor() = default;
    Descriptor(const Descriptor&) = delete("A file descriptor has one owner");
    auto operator=(const Descriptor&) -> Descriptor& = delete("A file descriptor has one owner");
    ~Descriptor() { reset(); }
    auto reset(int value = -1) noexcept -> void {
        if (value_ >= 0) {
            close(value_);
        }
        value_ = value;
    }
    [[nodiscard]] auto get() const noexcept -> int { return value_; }
};
class BlockPipeSignal {
    sigset_t previous_{};
    sigset_t signal_{};
    bool restore_{};

public:
    BlockPipeSignal() {
        sigemptyset(&signal_);
        sigaddset(&signal_, SIGPIPE);
        const auto error = pthread_sigmask(SIG_BLOCK, &signal_, &previous_);
        if (error) {
            throw std::system_error(error, std::generic_category(), "pthread_sigmask");
        }
        restore_ = sigismember(&previous_, SIGPIPE) == 0;
    }
    ~BlockPipeSignal() {
        if (restore_) {
            const timespec zero{};
            while (sigtimedwait(&signal_, nullptr, &zero) >= 0) {
            }
            pthread_sigmask(SIG_SETMASK, &previous_, nullptr);
        }
    }
};
}
auto windows() noexcept -> bool {
    return false;
}
auto create_report(const std::filesystem::path& path, std::string_view contents) -> void {
    std::ofstream output(path, std::ios::binary | std::ios::noreplace);
    if (!output || !output.write(contents.data(), static_cast<std::streamsize>(contents.size()))) {
        throw std::runtime_error("Cannot create report: " + path.string());
    }
    output.close();
    if (!output) {
        throw std::runtime_error("Failed closing report: " + path.string());
    }
}
auto install_report(const std::filesystem::path& staged, const std::filesystem::path& path,
                    bool replace_existing) noexcept -> std::error_code {
    std::error_code error;
    if (replace_existing) {
        std::filesystem::rename(staged, path, error);
    } else {
        std::filesystem::create_hard_link(staged, path, error);
        if (!error) {
            std::filesystem::remove(staged, error);
        }
    }
    return error;
}
auto executable_file(const std::filesystem::path& path) -> bool {
    return std::filesystem::is_regular_file(path) && access(path.c_str(), X_OK) == 0;
}
auto configure_binary_io() noexcept -> bool {
    return true;
}
auto executable_path() -> std::filesystem::path {
    std::string buffer(512, '\0');
    while (true) {
        const auto count = readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (count < 0) {
            throw std::system_error(errno, std::generic_category(), "readlink /proc/self/exe");
        }
        if (static_cast<std::size_t>(count) < buffer.size()) {
            buffer.resize(static_cast<std::size_t>(count));
            return buffer;
        }
        buffer.resize(buffer.size() * 2);
    }
}
auto native_arguments(int argc, char* argv[]) -> std::vector<std::string> {
    return {argv, argv + argc};
}
auto environment() -> Environment {
    Environment result;
    for (auto** item = environ; item && *item; ++item) {
        const std::string_view field(*item);
        const auto delimiter = field.find('=');
        if (delimiter != field.npos) {
            result.emplace(field.substr(0, delimiter), field.substr(delimiter + 1));
        }
    }
    return result;
}
auto environment_value(std::string_view key) -> std::string {
    const auto value = std::getenv(std::string(key).c_str());
    return value ? value : "";
}
auto environment_name_equal(std::string_view left, std::string_view right) -> bool {
    return left == right;
}
auto path_component_equal(const std::filesystem::path& left, const std::filesystem::path& right) -> bool {
    return left == right;
}
auto physical_location(const std::filesystem::path& path, const std::ifstream* file)
    -> std::filesystem::path {
    if (file) {
        const auto link = "/proc/self/fd/" + std::to_string(file->native_handle());
        std::array<char, 512> buffer;
        const auto count = readlink(link.c_str(), buffer.data(), buffer.size());
        if (count > 0 && static_cast<std::size_t>(count) < buffer.size() && buffer.front() == '/') {
            return std::filesystem::path(std::string_view(buffer.data(), static_cast<std::size_t>(count)));
        }
        if (count == static_cast<ssize_t>(buffer.size())) {
            return std::filesystem::read_symlink(link);
        }
    }
    return std::filesystem::canonical(path);
}
auto entry_kind(const std::filesystem::directory_entry& entry) -> EntryKind {
    if (entry.is_regular_file()) {
        return EntryKind::file;
    }
    return !entry.is_symlink() && entry.is_directory() ? EntryKind::directory : EntryKind::skip;
}
auto platform_description() -> std::string {
    utsname info{};
    return uname(&info) == 0 ? std::string(info.sysname) + " " + info.release : "Linux";
}
auto machine_description() -> std::string {
    utsname info{};
    return uname(&info) == 0 ? info.machine : "unknown";
}
auto read_processor_model() -> std::string {
    std::ifstream cpuinfo("/proc/cpuinfo");
    constexpr std::string_view key = "model name";
    for (std::string line; std::getline(cpuinfo, line);) {
        if (line.starts_with(key)) {
            const auto colon = line.find_first_not_of(" \t", key.size());
            if (colon != line.npos && line[colon] == ':') {
                return line.substr(colon + 1);
            }
        }
    }
    return {};
}

auto observe(const std::vector<std::string>& arguments, const std::filesystem::path& cwd,
             std::string_view input, double timeout, std::size_t output_limit,
             const std::optional<Environment>& variables) -> Observation {
    const auto started = std::chrono::steady_clock::now();
    Observation result;
    const auto finish = [&]() -> Observation {
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return Observation(std::move(result));
    };
    if (!std::isfinite(timeout) || timeout <= 0 || !output_limit || arguments.empty() ||
        arguments.front().empty()) {
        throw std::invalid_argument("A command, positive timeout and positive output limit are required");
    }
    for (const auto& argument : arguments) {
        if (argument.find('\0') != argument.npos) {
            result.failure = "launch";
            result.detail = "NUL in process argument";
            return finish();
        }
    }
    const auto fail_launch = [&](int error, std::string_view operation) -> Observation {
        result.failure = "launch";
        result.detail =
            std::string(operation) + ": " + std::error_code(error, std::generic_category()).message();
        return finish();
    };
    Descriptor input_read, input_write, output_read, output_write, error_read, error_write;
    const auto pipe = [](Descriptor& reader, Descriptor& writer) -> bool {
        int handles[2];
        if (pipe2(handles, O_CLOEXEC) != 0) {
            return false;
        }
        reader.reset(handles[0]);
        writer.reset(handles[1]);
        return true;
    };
    if (!pipe(input_read, input_write) || !pipe(output_read, output_write) ||
        !pipe(error_read, error_write)) {
        return fail_launch(errno, "pipe2");
    }
    posix_spawn_file_actions_t actions{};
    auto error = posix_spawn_file_actions_init(&actions);
    if (error) {
        return fail_launch(error, "posix_spawn_file_actions_init");
    }
    const auto actions_cleanup =
        std::unique_ptr<posix_spawn_file_actions_t, decltype([](auto* value) noexcept -> void {
                            posix_spawn_file_actions_destroy(value);
                        })>(&actions);
    posix_spawnattr_t attributes{};
    error = posix_spawnattr_init(&attributes);
    if (error) {
        return fail_launch(error, "posix_spawnattr_init");
    }
    const auto attribute_cleanup =
        std::unique_ptr<posix_spawnattr_t, decltype([](auto* value) noexcept -> void {
                            posix_spawnattr_destroy(value);
                        })>(&attributes);
    for (const auto [source, destination] :
         std::array<std::pair<int, int>, 3>{{{input_read.get(), STDIN_FILENO},
                                             {output_write.get(), STDOUT_FILENO},
                                             {error_write.get(), STDERR_FILENO}}}) {
        error = posix_spawn_file_actions_adddup2(&actions, source, destination);
        if (error) {
            return fail_launch(error, "posix_spawn_file_actions_adddup2");
        }
    }
    error = posix_spawn_file_actions_addchdir_np(&actions, cwd.c_str());
    if (error) {
        return fail_launch(error, "posix_spawn_file_actions_addchdir_np");
    }
    error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);
    if (error) {
        return fail_launch(error, "posix_spawnattr_setflags");
    }
    std::vector<char*> argv;
    for (const auto& argument : arguments) {
        argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);
    std::vector<std::string> environment_fields;
    std::vector<char*> envp;
    if (variables) {
        for (const auto& [key, value] : *variables) {
            if (key.empty() || key.find_first_of("=\0", 0, 2) != key.npos || value.find('\0') != value.npos) {
                return fail_launch(EINVAL, "Invalid environment field");
            }
            environment_fields.push_back(key + '=' + value);
        }
        for (auto& field : environment_fields) {
            envp.push_back(field.data());
        }
        envp.push_back(nullptr);
    }
    pid_t process{};
    error = posix_spawnp(&process, argv.front(), &actions, &attributes, argv.data(),
                         variables ? envp.data() : environ);
    if (error) {
        return fail_launch(error, "posix_spawnp");
    }
    input_read.reset();
    output_write.reset();
    error_write.reset();
    // A child can close both output pipes long before it exits. Include its
    // exit in the same poll so a fixed poll interval does not inflate timings.
    // On older kernels, or when unavailable, keep a bounded waitpid fallback.
    Descriptor exit_event;
#ifdef SYS_pidfd_open
    exit_event.reset(static_cast<int>(syscall(SYS_pidfd_open, process, 0U)));
#endif
    for (const int handle : {input_write.get(), output_read.get(), error_read.get()}) {
        const auto flags = fcntl(handle, F_GETFL, 0);
        if (flags < 0 || fcntl(handle, F_SETFL, flags | O_NONBLOCK) < 0) {
            result.failure = "capture";
        }
    }
    BlockPipeSignal blocked;
    std::size_t position{}, retained{};
    bool exited{};
    int status{};
    const auto capture = [&](Descriptor& descriptor, std::string& output) -> void {
        std::array<char, 65536> buffer;
        while (descriptor.get() >= 0) {
            const auto count = read(descriptor.get(), buffer.data(), buffer.size());
            if (!count) {
                descriptor.reset();
                break;
            }
            if (count < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    result.failure = "capture";
                    descriptor.reset();
                }
                break;
            }
            const auto kept = std::min(static_cast<std::size_t>(count), output_limit - retained);
            output.append(buffer.data(), kept);
            retained += kept;
            if (kept != static_cast<std::size_t>(count)) {
                result.failure = "output_limit";
                break;
            }
        }
    };
    while (!exited || output_read.get() >= 0 || error_read.get() >= 0 || input_write.get() >= 0) {
        if (result.failure) {
            break;
        }
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (elapsed >= timeout) {
            result.failure = "timeout";
            break;
        }
        if (position == input.size()) {
            input_write.reset();
        }
        if (exited && input_write.get() < 0 && output_read.get() < 0 && error_read.get() < 0) {
            break;
        }
        std::array<pollfd, 4> descriptors{{
            {output_read.get(), POLLIN, 0},
            {error_read.get(), POLLIN, 0},
            {input_write.get(), POLLOUT, 0},
            {exit_event.get(), POLLIN, 0},
        }};
        const auto max_wait = exit_event.get() >= 0 || exited ? 1000. : 1.;
        const auto wait_ms = std::clamp(std::ceil((timeout - elapsed) * 1000.), 1., max_wait);
        const auto ready = poll(descriptors.data(), descriptors.size(), static_cast<int>(wait_ms));
        if (ready < 0 && errno != EINTR) {
            result.failure = "capture";
            break;
        }
        if (descriptors[0].revents) {
            capture(output_read, result.out);
        }
        if (descriptors[1].revents && !result.failure) {
            capture(error_read, result.err);
        }
        if (input_write.get() >= 0 && descriptors[2].revents) {
            const auto count = write(input_write.get(), input.data() + position,
                                     std::min(input.size() - position, std::size_t{65536}));
            if (count > 0) {
                position += static_cast<std::size_t>(count);
            } else if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                input_write.reset();
            }
        }
        if (!exited) {
            const auto waited = waitpid(process, &status, WNOHANG);
            if (waited == process) {
                exited = true;
                exit_event.reset();
            } else if (waited < 0 && errno != EINTR) {
                result.failure = "cleanup";
                exited = true;
            }
        }
    }
    if (result.failure) {
        kill(-process, SIGKILL);
        if (!exited) {
            kill(process, SIGKILL);
        }
    }
    if (!exited) {
        while (waitpid(process, &status, 0) < 0 && errno == EINTR) {
        }
    }
    if (WIFEXITED(status)) {
        result.returncode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.returncode = -WTERMSIG(status);
    }
    return finish();
}
}
