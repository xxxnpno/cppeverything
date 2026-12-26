import std;
import cppe.common;
import cppe.lint;
import cppe.metrics;
import cppe.process;
import cppe.probes;
import cppe.verify;
import cppe.benchmark;

namespace {
auto require(bool condition, std::string_view message) -> void {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}
auto rejects(std::function_ref<void()> action, std::string_view message) -> void {
    bool rejected{};
    try {
        action();
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, message);
}
auto data_tests() -> void {
    using cppe::Json;
    const auto document = cppe::parse_json(
        R"({"text":"\u03bb\ud83e\udd80","nested":[{},[],null,true,false,-9223372036854775808,18446744073709551615,0.125]})");
    require(document.at("text").get<std::string>() == "λ🦀", "Unicode JSON decoding");
    require(cppe::parse_json(document.dump(2)) == document, "JSON round trip");
    require(cppe::parse_json("1") == Json(1), "Integer signedness does not change equality");
    require(cppe::parse_json(R"({"b":2,"a":1})") == Json{{"a", 1}, {"b", 2}},
            "Object equality ignores field order");
    require(document.at("nested")[5].get<std::int64_t>() == std::numeric_limits<std::int64_t>::min(),
            "int64 minimum");
    require(document.at("nested")[6].get<std::uint64_t>() == std::numeric_limits<std::uint64_t>::max(),
            "uint64 maximum");
    rejects([&]() -> void { static_cast<void>(document.at("nested")[6].get<std::int64_t>()); },
            "Narrow integer conversion");
    rejects([]() -> void { static_cast<void>(cppe::parse_json(R"({"a":0,"a":1})")); },
            "Duplicate JSON field");
    rejects([]() -> void { static_cast<void>(cppe::parse_json(R"({"a":{"x":0,"x":1}})")); },
            "Nested duplicate JSON field");
    rejects([]() -> void { static_cast<void>(cppe::parse_json("[1,]")); }, "Malformed JSON");
    rejects([]() -> void { static_cast<void>(cppe::parse_json("\"\\ud800\"")); },
            "Unpaired Unicode surrogate");
    rejects([]() -> void { static_cast<void>(cppe::parse_json("1e9999")); }, "Non-finite JSON number");
    const auto toml = cppe::parse_toml("[toolchain]\nrequired_features = [\n 'function_ref', # comment\n "
                                       "\"optional_reference\",\n]\nname = '''two\nlines'''\n");
    require(toml.at("toolchain").at("required_features").size() == 2, "Full TOML array grammar");
    require(toml.at("toolchain").at("name").get<std::string>() == "two\nlines", "TOML multiline literal");
    rejects([]() -> void { static_cast<void>(cppe::parse_toml("a=1\na=2\n")); }, "Duplicate TOML key");
    const auto junit =
        cppe::junit_summary("<?xml version='1.0'?><testsuite tests='2' failures='1' "
                            "disabled='1'><testcase name='disabled' status='disabled'/>"
                            "<testcase name='broken' status='run'><failure/>"
                            "<system-out><![CDATA[a < b]]></system-out></testcase></testsuite>");
    require(junit.at("tests").get<int>() == 2 && junit.at("failures").get<int>() == 1 &&
                junit.at("errors").get<int>() == 0 && junit.at("disabled").get<int>() == 1,
            "JUnit XML counts and absent attributes");
    const auto runs = cppe::junit_summary("<testsuite tests='3' disabled='1'><testcase name='gate' "
                                          "status='run'/><testcase name='other' status='run'/>"
                                          "<testcase name='gate' status='disabled'/></testsuite>",
                                          "gate");
    require(runs.at("required_passes").get<int>() == 1, "Only executed contract tests count");
    rejects([]() -> void { static_cast<void>(cppe::junit_summary("<testsuite><testcase></testsuite>")); },
            "Malformed JUnit XML");
    rejects([]() -> void { static_cast<void>(cppe::junit_summary("<testsuite tests='7oops'/>")); },
            "Malformed JUnit count");
    for (const auto invalid :
         {"<suite tests='0'/>", "<testsuite/>", "<testsuite tests='0'/><testsuite tests='0'/>",
          "<testsuite tests='4'><testcase name='gate' status='run'/></testsuite>",
          "<testsuite tests='1'><testcase name='gate' status='run'><failure/></testcase></testsuite>",
          "<testsuite tests='1'><testcase name='gate' status='disabled'/></testsuite>",
          "<testsuite tests='1' skipped='2'><testcase name='gate' status='run'/></testsuite>"}) {
        rejects([&] { static_cast<void>(cppe::junit_summary(invalid, "gate")); }, "Contradictory CTest XML");
    }
    require(cppe::utf8_encode(cppe::utf8_decode("λ🦀")) == "λ🦀", "Unicode scalar codec round trip");
    rejects([]() -> void { static_cast<void>(cppe::utf8_decode(std::string("\xc0\x80", 2))); },
            "Overlong UTF-8");
    rejects([]() -> void { static_cast<void>(cppe::utf8_decode(std::string("\xed\xa0\x80", 3))); },
            "UTF-8 surrogate");
    rejects([]() -> void { static_cast<void>(cppe::utf8_encode(std::u32string(1, 0xd800))); },
            "Invalid Unicode scalar encoding");
    require(cppe::glob_match("src/λ.cpp", "src/?.cpp") && cppe::glob_match("src/🦀.cpp", "src/?.cpp"),
            "Glob question mark counts Unicode scalars");
    require(cppe::glob_match("src/long/file.cpp", "src/*.cpp") &&
                !cppe::glob_match("src/a.cpp", "src/[!a].cpp"),
            "Relative boundary glob semantics");
    require(cppe::glob_match("src/abZ/λ].cpp", "s*r*/*[A-Z]/?[]].cpp") &&
                cppe::glob_match("src/[.cpp", "src/[.cpp") &&
                !cppe::glob_match("src/ζ.cpp", "src/[!α-ω].cpp") &&
                cppe::glob_match("one/two/two.cpp", "*two*two.???") &&
                !cppe::glob_match("src/aa.cpp", "src/*a?b*") &&
                cppe::glob_match("src/main.cpp", std::string(50000, '*') + "main.cpp"),
            "Backtrack over stars without recursion or a per-position map");
    const auto [diagnostic, truncated] = cppe::diagnostics(std::string(20000, 'x'), "cause: λ\n", 100);
    require(truncated && diagnostic.find("cause: λ") != diagnostic.npos,
            "Verbose stdout preserves the stderr cause");
    const auto processor = cppe::processor_description();
    require(cppe::host_environment().at("processor") == Json(processor) &&
                processor == cppe::trim(processor) && processor.find_first_of("\r\n\t") == processor.npos,
            "Report only the optional single-line processor model");
    const Json profile{{"identity", "g++ 16.2"}, {"flags", cppe::Strings{"-O3"}}, {"artifacts", "hash"}};
    Json previous = profile;
    previous["identity"] = "g++ 16.2\r";
    require(cppe::same_profile(previous, profile), "Normalize a CRLF compiler banner");
    for (const auto key : {"identity", "flags", "artifacts"}) {
        Json changed = previous;
        changed[key] = "different";
        require(!cppe::same_profile(changed, profile), "Protect the rest of the build profile");
    }
    const auto ranked = cppe::rank_compilers(
        Json::array({Json{{"version", "17.0.0"}, {"capability_count", 22}, {"ok", false}},
                     Json{{"version", "16.2.0"}, {"capability_count", 20}, {"ok", true}},
                     Json{{"version", "17.0.0"}, {"capability_count", 19}, {"ok", true}}}));
    require(ranked[std::size_t{0}].at("version").get<std::string>() == "16.2.0",
            "Required profile and recipe coverage precede compiler version");
    require(cppe::sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
            "SHA256 empty vector");
    require(cppe::sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
            "SHA256 abc vector");
    require(cppe::sha256(std::string(1000000, 'a')) ==
                "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
            "SHA256 million-byte vector");
    std::string bytes;
    for (unsigned index{}; index < 256; ++index) {
        bytes += static_cast<char>(index);
    }
    for (const auto c : bytes) {
        const bool expected = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                              c == '_' || static_cast<unsigned char>(c) >= 128;
        require(cppe::word_byte(c) == expected, "Word classification over all 256 byte values");
        require(cppe::space_byte(c) == std::string_view(" \t\r\n\v\f").contains(c),
                "Whitespace classification over all 256 byte values");
    }
    const auto joined = cppe::sanitize_source("a\\\n\\\nb\nc");
    require(joined.code == "ab\nc" && joined.line_at(1) == 3 && joined.line_at(3) == 4,
            "Source mapping across spliced lines");
    const auto physical = cppe::check_source(
        "physical.cpp", "\v#define A 1\n\f%:define B 2\n// ignore \\ \t\n#include <ignored>\n"
                        "using nam\\\v \r\nespace std;\n"
                        "auto raw = R\"xyz(first)xy\\\nz\"\n#include <text>\n)xyz\";\n"
                        "#define REAL 1\nexport import /* gap */ \"data.hpp\";\n_Pragma(\"once\")\n");
    constexpr std::array expected_lines{1, 2, 5, 11, 12, 13};
    constexpr std::array expected_rules{"CPPE001", "CPPE001", "CPPE003", "CPPE001", "CPPE007", "CPPE001"};
    require(physical.size() == expected_lines.size(), "Directives, splicing and raw-string boundaries");
    for (std::size_t index{}; index < physical.size(); ++index) {
        require(physical[index].at("line").get<int>() == expected_lines[index] &&
                    physical[index].at("rule").get<std::string>() == expected_rules[index],
                "Report the original physical line for each lexical finding");
    }
    require(cppe::check_source("edge.cpp", "\v#pragma once\n_Pragma(\"once\")", true).empty(),
            "Honor designated preprocessor boundaries");
    require(cppe::base64_decode(cppe::base64_encode(bytes)) == bytes, "All byte values survive base64");
    for (const auto invalid : {"====", "Zg===", "Zm8==", "Zm9v=", "A===", "AA=", "AAAA====", "Z g=="}) {
        rejects([&]() -> void { static_cast<void>(cppe::base64_decode(invalid)); }, "Strict base64 grammar");
    }
    cppe::TemporaryDirectory temporary("cppe-unit-");
    const auto path = temporary.path() / cppe::path_from("Unicode λ 🦀.bin");
    cppe::write_bytes(path, bytes);
    require(cppe::read_bytes(path) == bytes, "Binary file I/O at a Unicode path");
    require(cppe::file_hash(path) == cppe::sha256(bytes), "Streaming file hash");
    for (const std::size_t length : {0U, 1U, 7U, 8U, 9U, 31U, 32767U, 32768U, 32769U, 65536U}) {
        const std::string prefix(length, 'x');
        cppe::write_bytes(path, prefix);
        require(cppe::read_text(path) == prefix, "Exact reads around block boundaries");
        cppe::write_bytes(path, prefix + "λ🦀\r\n\n\r\r\nβ\r");
        require(cppe::read_text(path) == prefix + "λ🦀\n\n\n\nβ\n", "UTF-8 and mixed newlines");
        for (const auto invalid :
             {"\x80", "\xc0\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf0\x90\x80"}) {
            rejects([&] { cppe::validate_utf8(prefix + invalid); }, "Invalid UTF-8 following ASCII");
        }
    }
    require(cppe::utf8_decode("\xffλ", true) == U"\ufffdλ", "Invalid byte replacement preserves next scalar");
}
auto benchmark_flag_tests() -> void {
    using cppe::Json;
    cppe::TemporaryDirectory project("cppe-flags-");
    cppe::write_bytes(project.path() / "src/measure.cpp", "");
    const auto validate = [&](const std::string& flags, cppe::Strings requested = {}) {
        const auto row = Json{{"directory", cppe::path_text(project.path())},
                              {"file", "src/measure.cpp"},
                              {"command", "g++ -O3 " + flags + " -c src/measure.cpp"}};
        cppe::bench::Options options;
        options.profile_flags = std::move(requested);
        cppe::bench::validate_commands(Json::array({row}), options, project.path());
    };
    validate("--optimize=0 -O2 --lto --no-lto", {"-O2"});
    validate("--optimize=2 --optimize=3 --unroll-loops", {"-O3", "-funroll-loops"});
    validate("--machine-arch=native --machine=tune=native", {"-O3", "-march=native", "-mtune=native"});
    for (const auto option : {"\"--optimize=0\"", "--lto", "--lto=auto", "--profile", "--coverage",
                              "-coverage", "--profile-generate", "--profile-arcs", "--condition-coverage",
                              "--path-coverage", "--instrument-functions", "--sanitize=address"}) {
        rejects([&] { validate(option); }, "GCC alias conceals disabled optimization or instrumentation");
    }
    rejects([&] { validate("--optimize", {"-O3"}); }, "Bare --optimize overrides -O3");
    rejects([&] { validate("-funroll-loops --no-unroll-loops", {"-O3", "-funroll-loops"}); },
            "Long option cancels the requested unroll profile");
    rejects(
        [&] {
            validate("-march=native -mtune=native --machine arch=x86-64",
                     {"-O3", "-march=native", "-mtune=native"});
        },
        "Long option cancels the requested architecture");
}

auto process_tests(const std::string& python, const std::string& fixture) -> void {
    using cppe::observe;
    const auto cwd = std::filesystem::current_path();
    const cppe::Strings special{"",      "plain", "a b; $HOME `literal`", "quote\"inside", "trailing\\",
                                "a b\\", "λ🦀"};
    cppe::Strings arguments{python, fixture, "args"};
    arguments.insert(arguments.end(), special.begin(), special.end());
    const auto quoted = observe(arguments, cwd);
    require(!quoted.failure && quoted.returncode == 0, "Argument process launches");
    require(cppe::parse_json(quoted.out) == cppe::Json(special),
            "Shell characters, empty strings, Unicode and Windows quoting");
    std::string bytes;
    for (std::size_t index{}; index < 1024 * 1024; ++index) {
        bytes += static_cast<char>(index % 256);
    }
    auto variables = cppe::environment();
    variables["CPPE_PROCESS_TEST"] = "unicode λ and literal $HOME";
    const auto binary = observe({python, fixture, "binary"}, cwd, bytes, 10, 2 * 1024 * 1024, variables);
    require(!binary.failure && binary.returncode == 37, "Exact child exit status");
    require(binary.out == bytes && binary.err == std::string("\0\xff\r\n", 4),
            "Binary streams remain distinct and unchanged");
    const auto env = observe({python, fixture, "env"}, cwd, {}, 10, 1024, variables);
    require(env.out == "unicode λ and literal $HOME", "Explicit environment");
    const auto timeout = observe({python, fixture, "sleep"}, cwd, {}, 0.15);
    require(timeout.failure == "timeout" && timeout.seconds < 3, "Timed-out child is bounded");
    const auto descendants = observe({python, fixture, "descendant"}, cwd, {}, 0.2);
    require(descendants.failure == "timeout" && descendants.seconds < 3,
            "Inherited pipes and process descendants are bounded");
    const auto flood = observe({python, fixture, "flood"}, cwd, {}, 10, 8192);
    require(flood.failure == "output_limit" && flood.out.size() + flood.err.size() <= 8192 &&
                flood.seconds < 3,
            "Combined output is bounded");
    const auto missing = observe({"definitely-missing-cppe-program-261108"}, cwd);
    require(missing.failure == "launch" && !missing.returncode,
            "Launch failure is distinct from a nonzero exit");
    const auto closed = observe({python, fixture, "close"}, cwd, bytes);
    require(!closed.failure && closed.returncode == 0, "Early stdin close does not terminate the runner");
    const auto quiet = observe({python, fixture, "close-outputs"}, cwd);
    require(!quiet.failure && quiet.returncode == 23 && quiet.out.empty() && quiet.err.empty(),
            "Pipe EOF does not replace the child exit status");
}
}

auto main(int argc, char* argv[]) -> int {
    if (!cppe::configure_binary_io()) {
        return 2;
    }
    try {
        const auto arguments = cppe::native_arguments(argc, argv);
        data_tests();
        benchmark_flag_tests();
        if (arguments.size() == 3) {
            process_tests(arguments[1], arguments[2]);
        }
        std::cout << "Native data/hash/filesystem/process checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
