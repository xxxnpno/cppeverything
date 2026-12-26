module;
#include <cstdlib>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
// Keep GCC's SIMD declarations in the same C++ linkage as import std.
// MinGW's winnt.h would otherwise introduce them inside extern "C".
#include <x86intrin.h>
#include <windows.h>
#include <shellapi.h>

module cppe.platform;
import std;
import cppe.format;

namespace cppe {
namespace {
class Handle {
    HANDLE value_ = INVALID_HANDLE_VALUE;

public:
    Handle() = default;
    explicit Handle(HANDLE value) noexcept : value_(value) {}
    Handle(const Handle&) = delete("A Windows handle has one owner");
    auto operator=(const Handle&) -> Handle& = delete("A Windows handle has one owner");
    ~Handle() { reset(); }
    auto reset(HANDLE replacement = INVALID_HANDLE_VALUE) noexcept -> void {
        if (value_ && value_ != INVALID_HANDLE_VALUE) {
            CloseHandle(value_);
        }
        value_ = replacement;
    }
    [[nodiscard]] auto get() const noexcept -> HANDLE { return value_; }
};
auto wide(std::string_view value) -> std::wstring {
    if (value.empty()) {
        return {};
    }
    if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        value.find('\0') != value.npos) {
        throw std::invalid_argument("Invalid process argument or environment value");
    }
    const auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (!count) {
        throw std::invalid_argument("Expected valid UTF-8");
    }
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), count);
    return result;
}
auto utf8(std::wstring_view value) -> std::string {
    if (value.empty()) {
        return {};
    }
    const auto count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (!count) {
        throw std::runtime_error("Invalid UTF-16 from Windows");
    }
    std::string result(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), count, nullptr, nullptr);
    return result;
}
auto quote(std::wstring_view argument) -> std::wstring {
    const bool quoted = argument.empty() || argument.find_first_of(L" \t") != argument.npos;
    std::wstring result = quoted ? L"\"" : L"";
    std::size_t backslashes{};
    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
        } else {
            result.append(backslashes, L'\\');
        }
        backslashes = 0;
        result += character;
    }
    result.append(backslashes * (quoted ? 2 : 1), L'\\');
    if (quoted) {
        result += L'"';
    }
    return result;
}
auto fail_message(std::string_view action) -> std::string {
    return std::string(action) + " failed (Windows error " +
           decimal(static_cast<std::uint64_t>(GetLastError())) + ")";
}
}

auto windows() noexcept -> bool {
    return true;
}
auto create_report(const std::filesystem::path& path, std::string_view contents) -> void {
    // Older MinGW runtimes reject the exclusive fopen mode behind ios::noreplace.
    Handle output(
        CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (output.get() == INVALID_HANDLE_VALUE) {
        throw std::runtime_error(fail_message("CreateFileW report"));
    }
    while (!contents.empty()) {
        DWORD written{};
        const auto count = static_cast<DWORD>(std::min<std::size_t>(contents.size(), 1048576));
        if (!WriteFile(output.get(), contents.data(), count, &written, nullptr) || !written) {
            throw std::runtime_error(fail_message("WriteFile report"));
        }
        contents.remove_prefix(written);
    }
}
auto install_report(const std::filesystem::path& staged, const std::filesystem::path& path,
                    bool replace_existing) noexcept -> std::error_code {
    // Both names are in one directory. Keep the native sharing error and
    // never allow an existing destination to be replaced on first use.
    if (MoveFileExW(staged.c_str(), path.c_str(), replace_existing ? MOVEFILE_REPLACE_EXISTING : 0)) {
        return {};
    }
    return {static_cast<int>(GetLastError()), std::system_category()};
}
auto executable_file(const std::filesystem::path& path) -> bool {
    return std::filesystem::is_regular_file(path);
}
auto configure_binary_io() noexcept -> bool {
    return _setmode(_fileno(stdin), _O_BINARY) != -1 && _setmode(_fileno(stdout), _O_BINARY) != -1 &&
           _setmode(_fileno(stderr), _O_BINARY) != -1;
}
auto executable_path() -> std::filesystem::path {
    std::wstring buffer(512, L'\0');
    while (true) {
        const auto count = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (!count) {
            throw std::runtime_error(fail_message("GetModuleFileNameW"));
        }
        if (count < buffer.size()) {
            buffer.resize(count);
            return std::filesystem::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
}
auto native_arguments(int, char*[]) -> std::vector<std::string> {
    int count{};
    auto** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments) {
        throw std::runtime_error(fail_message("CommandLineToArgvW"));
    }
    const auto cleanup =
        std::unique_ptr<void, decltype([](void* value) noexcept -> void { LocalFree(value); })>(arguments);
    std::vector<std::string> result;
    for (int index{}; index < count; ++index) {
        result.push_back(utf8(arguments[index]));
    }
    return result;
}
auto environment() -> Environment {
    auto* block = GetEnvironmentStringsW();
    if (!block) {
        throw std::runtime_error(fail_message("GetEnvironmentStringsW"));
    }
    const auto cleanup = std::unique_ptr<wchar_t, decltype([](wchar_t* value) noexcept -> void {
                                             FreeEnvironmentStringsW(value);
                                         })>(block);
    Environment result;
    for (const wchar_t* position = block; *position;) {
        const std::wstring_view item(position);
        const auto delimiter = item.find(L'=', 1);
        if (delimiter != item.npos) {
            result.emplace(utf8(item.substr(0, delimiter)), utf8(item.substr(delimiter + 1)));
        }
        position += item.size() + 1;
    }
    return result;
}
auto environment_value(std::string_view key) -> std::string {
    const auto name = wide(key);
    const auto length = GetEnvironmentVariableW(name.c_str(), nullptr, 0);
    if (!length) {
        return {};
    }
    std::wstring value(length, L'\0');
    const auto size = GetEnvironmentVariableW(name.c_str(), value.data(), length);
    if (size >= length) {
        throw std::runtime_error("Environment changed during lookup");
    }
    return utf8(std::wstring_view(value.data(), size));
}
auto environment_name_equal(std::string_view left, std::string_view right) -> bool {
    const auto first = wide(left), second = wide(right);
    return CompareStringOrdinal(first.data(), static_cast<int>(first.size()), second.data(),
                                static_cast<int>(second.size()), TRUE) == CSTR_EQUAL;
}
auto path_component_equal(const std::filesystem::path& left, const std::filesystem::path& right) -> bool {
    const auto& first = left.native();
    const auto& second = right.native();
    return CompareStringOrdinal(first.data(), static_cast<int>(first.size()), second.data(),
                                static_cast<int>(second.size()), TRUE) == CSTR_EQUAL;
}
auto physical_location(const std::filesystem::path& path, const std::ifstream* file)
    -> std::filesystem::path {
    // The stream keeps ownership of its native handle. Query the same open
    // file we will read, including when a parent redirects via a junction.
    Handle owner;
    if (!file) {
        owner.reset(CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        if (owner.get() == INVALID_HANDLE_VALUE) {
            throw std::runtime_error(fail_message("Open path for containment check"));
        }
    }
    const auto handle = file ? file->native_handle() : owner.get();
    std::array<wchar_t, 512> local;
    const auto query = [&](std::span<wchar_t> text) {
        const auto count = GetFinalPathNameByHandleW(handle, text.data(), static_cast<DWORD>(text.size()),
                                                     FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!count) {
            throw std::runtime_error(fail_message("GetFinalPathNameByHandleW"));
        }
        return count;
    };
    const auto size = query(local);
    if (size < local.size()) {
        return std::filesystem::path(std::wstring_view(local.data(), size));
    }
    std::wstring long_name(size, L'\0');
    const auto copied = query(long_name);
    if (copied >= size) {
        throw std::runtime_error("File path changed during containment check");
    }
    long_name.resize(copied);
    return std::filesystem::path(std::move(long_name));
}
auto entry_kind(const std::filesystem::directory_entry& entry) -> EntryKind {
    const auto attributes = GetFileAttributesW(entry.path().c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        throw std::runtime_error(fail_message("GetFileAttributesW"));
    }
    const auto kind = attributes & FILE_ATTRIBUTE_DIRECTORY ? EntryKind::directory : EntryKind::file;
    if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        return kind;
    }
    // Only name surrogates redirect traversal. Cloud placeholders can also
    // have reparse tags and should still be visited.
    WIN32_FIND_DATAW data{};
    const auto search = FindFirstFileW(entry.path().c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) {
        throw std::runtime_error(fail_message("FindFirstFileW"));
    }
    FindClose(search);
    if (!IsReparseTagNameSurrogate(data.dwReserved0)) {
        return kind;
    }
    if (kind == EntryKind::directory) {
        return EntryKind::skip;
    }
    // MinGW can classify a broken file symlink as a regular file. Only skip
    // absent targets. A permission failure must not turn into a clean scan.
    const Handle target(CreateFileW(entry.path().c_str(), 0,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (target.get() == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            return EntryKind::skip;
        }
        throw std::runtime_error(fail_message("Open file symlink"));
    }
    return EntryKind::file;
}
auto platform_description() -> std::string {
    return "Windows";
}
auto machine_description() -> std::string {
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    return info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64   ? "AMD64"
           : info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ? "ARM64"
                                                                         : "unknown";
}
auto read_processor_model() -> std::string {
    std::array<wchar_t, 256> model{};
    DWORD bytes = sizeof(model);
    const auto status = RegGetValueW(HKEY_LOCAL_MACHINE, LR"(HARDWARE\DESCRIPTION\System\CentralProcessor\0)",
                                     L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, model.data(), &bytes);
    if (status != ERROR_SUCCESS || bytes < sizeof(wchar_t) || bytes % sizeof(wchar_t) != 0) {
        return {};
    }
    return utf8(std::wstring_view(model.data(), bytes / sizeof(wchar_t) - 1));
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
    const auto launch_error = [&](std::string message) -> Observation {
        result.failure = "launch";
        result.detail = std::move(message);
        return finish();
    };
    try {
        auto extension = std::filesystem::path(wide(arguments.front())).extension().wstring();
        for (auto& character : extension) {
            if (character >= L'A' && character <= L'Z') {
                character = static_cast<wchar_t>(character - L'A' + L'a');
            }
        }
        if (extension == L".bat" || extension == L".cmd") {
            return launch_error("Batch files require an explicitly selected command interpreter; use an "
                                "executable or name the interpreter in argv");
        }
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        Handle parent_input, child_input, parent_output, child_output, parent_error, child_error;
        const auto pipe = [&](Handle& reader, Handle& writer, bool parent_reads) -> bool {
            HANDLE read_handle{}, write_handle{};
            if (!CreatePipe(&read_handle, &write_handle, &security, 0)) {
                return false;
            }
            reader.reset(read_handle);
            writer.reset(write_handle);
            return SetHandleInformation(parent_reads ? read_handle : write_handle, HANDLE_FLAG_INHERIT, 0) !=
                   0;
        };
        if (!pipe(child_input, parent_input, false) || !pipe(parent_output, child_output, true) ||
            !pipe(parent_error, child_error, true)) {
            return launch_error(fail_message("CreatePipe"));
        }
        Handle job(CreateJobObjectW(nullptr, nullptr));
        if (!job.get()) {
            return launch_error(fail_message("CreateJobObjectW"));
        }
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
            return launch_error(fail_message("SetInformationJobObject"));
        }
        SIZE_T attribute_size{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_size);
        std::vector<std::max_align_t> attribute_buffer((attribute_size + sizeof(std::max_align_t) - 1) /
                                                       sizeof(std::max_align_t));
        auto* attributes =
            static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(static_cast<void*>(attribute_buffer.data()));
        if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attribute_size)) {
            return launch_error(fail_message("InitializeProcThreadAttributeList"));
        }
        const auto attribute_cleanup =
            std::unique_ptr<void, decltype([](void* value) noexcept -> void {
                                DeleteProcThreadAttributeList(
                                    static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(value));
                            })>(attributes);
        std::array<HANDLE, 3> inherited{child_input.get(), child_output.get(), child_error.get()};
        if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
                                       sizeof(inherited), nullptr, nullptr)) {
            return launch_error(fail_message("UpdateProcThreadAttribute"));
        }
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.lpAttributeList = attributes;
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = child_input.get();
        startup.StartupInfo.hStdOutput = child_output.get();
        startup.StartupInfo.hStdError = child_error.get();
        std::wstring command_line;
        for (const auto& argument : arguments) {
            if (!command_line.empty()) {
                command_line += L' ';
            }
            command_line += quote(wide(argument));
        }
        std::vector<wchar_t> environment_block;
        if (variables) {
            std::vector<std::pair<std::wstring, std::wstring>> fields;
            for (const auto& [key, value] : *variables) {
                fields.emplace_back(wide(key), wide(value));
            }
            std::ranges::sort(fields, [](const auto& left, const auto& right) -> bool {
                return CompareStringOrdinal(left.first.data(), static_cast<int>(left.first.size()),
                                            right.first.data(), static_cast<int>(right.first.size()),
                                            TRUE) == CSTR_LESS_THAN;
            });
            for (const auto& [key, value] : fields) {
                const auto field = key + L'=' + value;
                environment_block.insert(environment_block.end(), field.begin(), field.end());
                environment_block.push_back(L'\0');
            }
            environment_block.push_back(L'\0');
            if (fields.empty()) {
                environment_block.push_back(L'\0');
            }
        }
        Handle io_complete(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!io_complete.get()) {
            return launch_error(fail_message("CreateEventW"));
        }
        PROCESS_INFORMATION process_info{};
        if (!CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, TRUE,
                            CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT |
                                EXTENDED_STARTUPINFO_PRESENT,
                            variables ? environment_block.data() : nullptr, cwd.c_str(), &startup.StartupInfo,
                            &process_info)) {
            return launch_error(fail_message("CreateProcessW"));
        }
        Handle process(process_info.hProcess), thread(process_info.hThread);
        if (!AssignProcessToJobObject(job.get(), process.get())) {
            const auto error = fail_message("AssignProcessToJobObject");
            TerminateProcess(process.get(), 1);
            WaitForSingleObject(process.get(), 2000);
            return launch_error(error);
        }
        child_input.reset();
        child_output.reset();
        child_error.reset();
        std::mutex mutex;
        std::size_t retained{};
        std::atomic<unsigned> finished{};
        const auto finish_io = [&]() noexcept {
            if (++finished == 3) {
                SetEvent(io_complete.get());
            }
        };
        std::array<std::atomic<DWORD>, 3> thread_ids{};
        const auto fail = [&](std::string reason) -> void {
            {
                const std::lock_guard lock(mutex);
                if (!result.failure) {
                    result.failure = std::move(reason);
                }
            }
            TerminateJobObject(job.get(), 1);
        };
        const auto reader = [&](HANDLE handle, std::string& output, std::size_t slot) -> void {
            thread_ids[slot] = GetCurrentThreadId();
            std::array<char, 65536> bytes;
            while (true) {
                DWORD count{};
                if (!ReadFile(handle, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)) {
                    const auto error = GetLastError();
                    if (error != ERROR_BROKEN_PIPE && error != ERROR_OPERATION_ABORTED) {
                        fail("capture");
                    }
                    break;
                }
                if (!count) {
                    break;
                }
                bool overflow{};
                {
                    const std::lock_guard lock(mutex);
                    const auto kept = std::min(static_cast<std::size_t>(count), output_limit - retained);
                    output.append(bytes.data(), kept);
                    retained += kept;
                    overflow = kept != count;
                }
                if (overflow) {
                    fail("output_limit");
                    break;
                }
            }
            finish_io();
        };
        std::jthread out_reader(reader, parent_output.get(), std::ref(result.out), 0);
        std::jthread err_reader(reader, parent_error.get(), std::ref(result.err), 1);
        std::jthread writer([&]() -> void {
            thread_ids[2] = GetCurrentThreadId();
            std::size_t position{};
            while (position < input.size()) {
                DWORD written{};
                if (!WriteFile(parent_input.get(), input.data() + position,
                               static_cast<DWORD>(std::min(input.size() - position, std::size_t{65536})),
                               &written, nullptr) ||
                    !written) {
                    break;
                }
                position += written;
            }
            parent_input.reset();
            finish_io();
        });
        if (ResumeThread(thread.get()) == static_cast<DWORD>(-1)) {
            fail("launch");
        }
        // A sleep loop rounded short process timings to Windows scheduler ticks.
        // Wait on actual completion, with one shared deadline for process and pipes.
        for (const auto handle : {process.get(), io_complete.get()}) {
            const auto elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            const auto remaining = std::clamp(std::ceil((timeout - elapsed) * 1000.), 0., 4294967294.);
            const auto status = WaitForSingleObject(handle, static_cast<DWORD>(remaining));
            if (status != WAIT_OBJECT_0) {
                fail(status == WAIT_TIMEOUT ? "timeout" : "capture");
                break;
            }
        }
        bool failed{};
        {
            const std::lock_guard lock(mutex);
            failed = result.failure.has_value();
        }
        if (failed) {
            TerminateJobObject(job.get(), 1);
            for (const auto& identifier : thread_ids) {
                if (identifier.load()) {
                    Handle io_thread(OpenThread(THREAD_TERMINATE, FALSE, identifier.load()));
                    if (io_thread.get()) {
                        CancelSynchronousIo(io_thread.get());
                    }
                }
            }
        }
        out_reader.join();
        err_reader.join();
        writer.join();
        if (WaitForSingleObject(process.get(), 2000) == WAIT_OBJECT_0) {
            DWORD code{};
            if (GetExitCodeProcess(process.get(), &code)) {
                result.returncode = code;
            }
        } else {
            result.failure = "cleanup";
        }
        return finish();
    } catch (const std::exception& error) {
        return launch_error(error.what());
    }
}
}
