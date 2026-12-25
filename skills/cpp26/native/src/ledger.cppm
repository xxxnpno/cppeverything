export module cppe.ledger;
import std;
import cppe.common;
import cppe.scaffold;

namespace cppe {
auto ledger_cases(const Context& context, const fs::path& root) -> Json {
    auto cases = Json::array();
    const auto add = [&](const std::string& id, std::string_view input, std::string_view output = {},
                         std::string_view error = {}, const std::string& fixture = {}) {
        Json expected{{"returncode", error.empty() ? 0 : 2},
                      {"stdout_base64", base64_encode(output)},
                      {"stderr", error.empty() ? "" : "error=" + std::string(error) + "\n"}};
        Json entry{{"id", id}, {"expect", std::move(expected)}, {"benchmark", !fixture.empty()}};
        if (!fixture.empty() || input.size() > 65536) {
            const auto path = "fixtures/" + (fixture.empty() ? id + ".bin" : fixture);
            write_bytes(root / path, input);
            entry["stdin_file"] = path;
        } else {
            entry["stdin_base64"] = base64_encode(input);
        }
        cases.push_back(std::move(entry));
    };
    add("empty", "");
    add("order-and-repeat", "z\t5\na\t-2\nz\t-1", "a\t-2\nz\t4\n");
    add("crlf", "a\t1\r\na\t2\r\n", "a\t3\n");
    add("terminal-cr", "a\t1\r", "a\t1\n");
    add("negative-zero", "a\t-0", "a\t0\n");
    add("extremes", "a\t-9223372036854775808\na\t9223372036854775807", "a\t-1\n");
    add("full-width-output", "large\t9223372036854775807\nsmall\t-9223372036854775808",
        "large\t9223372036854775807\nsmall\t-9223372036854775808\n");
    add("beyond-binary64-exact-integer", "a\t9007199254740993\nb\t-9007199254740993",
        "a\t9007199254740993\nb\t-9007199254740993\n");
    add("positive-prefix-overflow", "a\t9223372036854775807\na\t1\na\t-1", "", "overflow");
    add("negative-prefix-overflow", "a\t-9223372036854775808\na\t-1", "", "overflow");
    add("numeric-range", "a\t9223372036854775808", "", "overflow");
    const auto long_input = "a\t" + std::string(6000, '9');
    add("huge-number", long_input, "", "overflow");
    add("grammar-before-range", long_input + "x", "", "invalid_record");
    add("record-before-number", "A\t9223372036854775808", "", "invalid_record");
    add("atomic-output", "a\t1\nb\tbad", "", "invalid_record");
    const Strings invalid{"\n",
                          "a\t01",
                          "a\t+1",
                          "a\t-",
                          "a\t1\t2",
                          "\t1",
                          "a\t 1",
                          "a\t1 ",
                          std::string("a\t1\0", 4),
                          "a\t1\x1a",
                          "\xff\t1",
                          "a\t\xd9\xa1",
                          std::string(33, 'a') + "\t1"};
    for (std::size_t i{}; i < invalid.size(); ++i) {
        add("invalid-" + std::to_string(i), invalid[i], "", "invalid_record");
    }
    std::string many, ordered;
    Strings accounts;
    for (int i{}; i < 4096; ++i) {
        accounts.push_back("a" + std::to_string(i));
        many += accounts.back() + "\t1\n";
    }
    std::ranges::sort(accounts);
    for (const auto& account : accounts) {
        ordered += account + "\t1\n";
    }
    add("account-limit", many, ordered);
    add("account-limit-existing", many + "a0\t1", replace_all(ordered, "a0\t1\n", "a0\t2\n"));
    add("account-limit-exceeded", many + "other\t1", "", "too_many_accounts");
    std::string exact;
    exact.reserve(1024 * 1024 + 1);
    for (int i{}; i < 262143; ++i) {
        exact += "a\t0\n";
    }
    exact += "a\t10";
    add("input-limit", exact, "a\t10\n");
    add("input-limit-exceeded", exact + "\n", "", "input_too_large");
    const auto random_cases = read_json(context.skill / "assets/ports/seeded-ledger.json");
    for (const auto& item : random_cases.as_array()) {
        add(item.at("id").get<std::string>(), item.at("input").get<std::string>(),
            item.at("output").get<std::string>());
    }
    for (const auto& [count, distinct] :
         std::array<std::pair<int, int>, 3>{{{100, 10}, {10000, 100}, {50000, 1000}}}) {
        std::map<std::string, std::int64_t> balances;
        std::string input, output;
        for (int i{}; i < count; ++i) {
            const auto account = "account_" + std::to_string(i % distinct);
            const auto delta = i % 101 - 50;
            balances[account] += delta;
            input += account + '\t' + std::to_string(delta) + '\n';
        }
        for (const auto& [key, balance] : balances) {
            output += key + '\t' + std::to_string(balance) + '\n';
        }
        if (input.size() > 1024 * 1024) {
            throw std::logic_error("Generated input exceeds the ledger contract");
        }
        add("workload-" + std::to_string(count), input, output, "",
            "records-" + std::to_string(count) + ".tsv");
    }
    return cases;
}

auto library_manifests(const fs::path& root, Json manifest) -> void {
    const std::string library = windows() ? "cppe_ledger_native.dll" : "libcppe_ledger_native.so";
    manifest["name"] = "ledger-python-to-native-library";
    auto& candidate = manifest["candidate"];
    candidate["argv"] = Strings{"{python}", "{root}/consumer.py", "{root}/build/release/" + library};
    for (const auto relative : {"binding.py", "consumer.py", "include/cppe_ledger.h", "src/ledger_abi.cpp",
                                "src/abi_guard.cppm", "src/abi_guard.cpp"}) {
        candidate["artifacts"].push_back(relative);
    }
    candidate["artifacts"].push_back("build/release/" + library);
    write_json(root / "port-native.json", manifest);
    manifest["name"] = "ledger-cpp-c-abi-consumer";
    candidate["argv"] =
        Strings{std::string("{root}/build/release/cppe_ledger_cpp_consumer") + (windows() ? ".exe" : "")};
    candidate["artifacts"].push_back("src/cpp_consumer.cpp");
    write_json(root / "port-cpp-consumer.json", manifest);
}

export auto ledger_example(const Context& context, const fs::path& destination, bool library,
                           std::string_view agent) -> Json {
    const auto root = resolved(destination);
    Strings required{"checked_add"};
    if (library) {
        required.push_back("function_ref");
    }
    init_project(context, root, "cppe_ledger", required, "ledger");
    copy_tree(context.skill / "assets/ports/ledger", root);
    auto cmake = replace_all(read_text(root / "CMakeLists.txt"), "src/ledger.cppm",
                             "src/ledger.cppm src/platform.cppm");
    cmake += R"(
if(WIN32)
  target_sources(cppe_ledger_core PRIVATE src/platform_windows.cpp)
else()
  target_sources(cppe_ledger_core PRIVATE src/platform_posix.cpp)
endif()
)";
    auto policy = read_text(root / "cppe.toml");
    Strings boundaries{"src/platform_windows.cpp"};
    if (library) {
        copy_tree(context.skill / "assets/ports/native_ledger", root);
        cmake = replace_all(cmake, "project(cppe_ledger",
                            "set(CMAKE_POSITION_INDEPENDENT_CODE ON)\nproject(cppe_ledger");
        cmake = replace_all(cmake, "LANGUAGES CXX)", "LANGUAGES C CXX)") + "\ninclude(cmake/native.cmake)\n";
        policy = replace_all(policy, R"(["src", "tests"])", R"(["src", "tests", "include"])");
        boundaries.insert(boundaries.end(), {"src/ledger_abi.cpp", "src/cpp_consumer.cpp",
                                             "tests/abi_guard_test.cpp", "include/cppe_ledger.h"});
    }
    write_bytes(root / "CMakeLists.txt", cmake);
    write_bytes(root / "cppe.toml",
                replace_all(policy, "allow_preprocessor = []",
                            "allow_preprocessor = [\"" + join(boundaries, "\", \"") + "\"]"));
    write_bytes(
        root / "AGENTS.md",
        "Read CONTRACT.md before changing behavior. Preserve byte-level I/O, prefix overflow, "
        "error precedence and owned results. Use port.json to compare the Python reference and C++ port.\n");
    write_bytes(root / "CLAUDE.md", "Read AGENTS.md and CONTRACT.md.\n");
    const auto path = root / "port.json";
    const std::string executable = windows() ? "cppe_ledger.exe" : "cppe_ledger";
    Json manifest{
        {"schema_version", 1},
        {"name", "ledger-python-to-cpp"},
        {"timeout_seconds", 10},
        {"reference",
         Json{{"argv", Strings{"{python}", "{root}/reference.py"}}, {"artifacts", Strings{"reference.py"}}}},
        {"candidate",
         Json{{"argv", Strings{"{root}/build/release/" + executable}},
              {"artifacts", Strings{"src/ledger.cpp", "src/ledger.cppm", "src/main.cpp", "src/platform.cppm",
                                    "src/platform_windows.cpp", "src/platform_posix.cpp"}}}},
        {"cases", ledger_cases(context, root)}};
    write_json(path, manifest);
    if (library) {
        library_manifests(root, manifest);
    }
    if (!agent.empty()) {
        install_skill(context, root, agent);
    }
    return {{"project", path_text(root)},
            {"manifest", path_text(path)},
            {"cases", manifest.at("cases").size()},
            {"benchmark_cases", 3},
            {"seed", 261107},
            {"native_library", library}};
}
}
