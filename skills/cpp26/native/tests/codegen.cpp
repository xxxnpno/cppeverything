import std;
import cppe.common;
import cppe.reports;
import cppe.assembly;
import cppe.mca;
import cppe.benchmark;
import cppe.linkage;
import cppe.sweep;
import cppe.html;

namespace {
using cppe::Json;
namespace assembly = cppe::assembly;
namespace bench = cppe::bench;

auto require(bool condition, std::string_view message) -> void {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}
auto rejects(std::function_ref<void()> action, std::string_view message) -> void {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(std::string(message));
}

constexpr std::string_view elf = R"(sample:     file format elf64-x86-64
SYMBOL TABLE:
0000000000000000 l    df *ABS* 0000000000000000 main.cpp
0000000000401710 g     F .text 0000000000000008 total
0000000000401720 l     F .text 000000000000001e .hidden app::total@app.part(std::span<long const, 8ul>)
0000000000000000 g     O .data 0000000000000008 data
)";
constexpr std::string_view pe = R"(sample.exe:     file format pei-x86-64
[  1](sec  1)(fl 0x00)(ty   20)(scl   2) (nx 1) 0x0000000000000ed0 total
[  2](sec  1)(fl 0x00)(ty    0)(scl   3) (nx 1) 0x0000000000000000 .text
[  3](sec  0)(fl 0x00)(ty   20)(scl   2) (nx 1) 0x0000000000000000 external
)";
constexpr std::string_view body = R"(Disassembly of section .text:

0000000000401710 <total>:
  401710: 48 03 07         add    rax,QWORD PTR [rdi]
  401713: 70 02            jo     401717 <total+0x7>
  401715: 75 f9            jne    401710 <total>
  401717: c3               ret
)";
constexpr std::string_view tail =
    R"(  401718: 66 66 2e 0f 1f 84 00 00 00 00 00  data16 cs nop WORD PTR [rax+rax*1+0x0]
  401723: 90                  nop

0000000000401724 <external>:
  401724: ff d0               call rax
)";

auto symbols() -> void {
    const auto table = assembly::symbol_table(elf);
    require(table.symbols.size() == 2, "ELF function types");
    require(assembly::resolve_symbol(table, "total").size == 8, "Exact name before substring");
    require(assembly::resolve_symbol(table, "app.part").name.starts_with("app::"), "Hidden demangled name");
    for (const auto query : {"", "otal", "not_found"}) {
        rejects([&] { assembly::resolve_symbol(table, query); }, "Reject ambiguous, empty or missing query");
    }
    const auto coff = assembly::symbol_table(pe);
    require(coff.symbols.size() == 1 && coff.symbols.front().name == "total" && !coff.symbols.front().size,
            "COFF definition without inferred size");
    for (const auto& text : cppe::Strings{
             "", std::string(pe) + std::string(elf), "In archive example.a:\n" + std::string(elf),
             "a: file format elf64-x86-64\n", cppe::replace_all(std::string(elf), "x86-64", "aarch64")}) {
        rejects([&] { assembly::symbol_table(text); },
                "Reject archives, stripped files and unsupported formats");
    }
}

auto partitions() -> void {
    assembly::Table table{"elf64-x86-64", {{"total", 8}, {"total.cold", 3}, {"total.cold.2", 4}}};
    const auto entry = assembly::resolve_symbol(table, "ota");
    const auto parts = assembly::cold_parts(table, entry);
    require(entry.name == "total" && parts.size() == 2 && parts.front().name == "total.cold",
            "Keep cold paths with the entry symbol");
    require(assembly::resolve_symbol(table, "total.cold").size == 3, "Address a fragment by exact name");
    table.symbols.push_back({"other_total", 6});
    rejects([&] { assembly::resolve_symbol(table, "otal"); }, "Other functions stay ambiguous");
    table.symbols = {{"total(int)", 8}, {"total(int) [clone .cold]", 3}};
    require(assembly::cold_parts(table, assembly::resolve_symbol(table, "total")).size() == 1,
            "Recognize GCC's demangled partition");
    table.symbols.push_back({"total(int) [clone .constprop.0]", 8});
    rejects([&] { assembly::resolve_symbol(table, "total"); }, "Other clones are separate candidates");
    std::string bytes;
    auto code = assembly::decode(body, entry, &bytes);
    const auto cold =
        assembly::decode("00000000 <total.cold>:\n 0: ff d0 call rax\n 2: c3 ret\n", parts.front(), &bytes);
    assembly::include_cold_parts(code, Json::array({cold}), bytes);
    require(code.at("metrics").at("bytes") == Json(11) && code.at("metrics").at("instructions") == Json(6) &&
                code.at("entry_metrics").at("bytes") == Json(8) &&
                code.at("code_sha256") == Json(cppe::sha256(bytes)) &&
                code.at("entry_code_sha256") != code.at("code_sha256") && assembly::listing(code).size() == 6,
            "Aggregate code bytes and instructions across physical ranges");
    const auto checks = assembly::check_code(code, {{}, {"call"}, {"ret,call", "call,ret"}, {{"bytes", 8}}});
    require(!checks[0].at("ok").get<bool>() && !checks[1].at("ok").get<bool>() &&
                checks[2].at("ok").get<bool>() && checks[2].at("cold_hits").size() == 1 &&
                !checks[3].at("ok").get<bool>(),
            "No guard bypass or false adjacency at fragment boundaries");
}

auto pe_boundaries() -> void {
    constexpr std::string_view header = "The Function Table (interpreted .pdata section contents)\r\n"
                                        "vma:\tBeginAddress\t EndAddress\t UnwindData\r\n";
    const auto parse = [&](std::string_view rows) {
        return assembly::pe_functions(std::string(header) + std::string(rows));
    };
    const auto ranges = parse(" 140004000:\t140001000 140001007 140005000\r\n"
                              " 14000400c:\t140001020 140001022 140005004\r\n"
                              "\r\nDump of .xdata\r\n 140005000 (rva: 5000): 140001000 - 140001007\r\n");
    require(ranges.size() == 2 && ranges[1].begin == 0x140001020 && ranges[1].end == 0x140001022 &&
                assembly::pe_functions("no table").empty(),
            "Read absolute PE function ranges only from the unwind table");
    rejects([&] { parse(""); }, "Missing PE records");
    rejects([&] { parse("1: 100 110\n"); }, "Missing PE unwind address");
    rejects([&] { parse("1: 100 100 123\n"); }, "Empty PE range");
    rejects([&] { parse("1: 100 110 123\n2: 10f 120 456\n"); }, "Overlapping PE ranges");
    rejects([&] { parse("1: 100 110 123\n2: 100 110 123\n"); }, "Duplicate PE entries");
    constexpr std::string_view text = R"(140001000 <routine>:
 140001000: 90 nop
140001001 <part>:
 140001001: e8 0a 00 00 00 call 140001010 <unwind>
 140001006: 90 nop
 140001007: 66 90 xchg ax,ax
 140001009: 90 nop
14000100a <import>:
 14000100a: ff 25 01 00 00 00 jmp QWORD PTR [rip+0x1]
140001010 <unwind>:
 140001010: ff 25 01 00 00 00 jmp QWORD PTR [rip+0x1]
)";
    const auto bounded = [&](std::string_view code) {
        return assembly::decode(code, {"routine", 0}, nullptr, {}, ranges);
    };
    const auto result = bounded(text);
    require(result.at("extent_source") == Json("pe-pdata") &&
                result.at("metrics").at("instructions") == Json(3) &&
                result.at("metrics").at("bytes") == Json(7) && result.at("metrics").at("calls") == Json(1) &&
                result.at("metrics").at("jumps") == Json(0) && result.at("trailing_nop_bytes") == Json(3),
            "Keep the in-range NOP after a non-returning call and exclude padding and import thunks");
    const auto edit = [&](std::string_view from, std::string_view to) {
        return bounded(cppe::replace_all(std::string(text), from, to));
    };
    rejects([&] { edit("66 90 xchg ax,ax", "66 91 xchg cx,ax"); }, "Unexpected post-range instruction");
    rejects([&] { edit("140001010 <unwind>", "140001008 <bad>"); }, "Target in padding");
    rejects([&] { edit("call 140001010", "jmp 14000100a"); }, "Jump to an untyped post-range label");
    rejects([&] { bounded(text.substr(0, text.find(" 140001006:"))); }, "Truncated PE function");
    rejects([&] { bounded("140001020 <routine>:\n 140001020: 48 89 c8 mov rax,rcx\n"); },
            "PE range splits an instruction");
    const auto leaf = bounded("140001030 <routine>:\n 140001030: c3 ret\n 140001031: 90 nop\n");
    require(leaf.at("extent_source") == Json("disassembly") && leaf.at("metrics").at("bytes") == Json(1),
            "An absent PE entry must not inherit another range");
}

auto local_labels() -> void {
    const auto table = assembly::symbol_table(R"(sample.o:     file format pe-x86-64
[  2](sec  1)(fl 0x00)(ty   20)(scl   2) (nx 1) 0x0000000000000000 routine
[  4](sec  1)(fl 0x00)(ty    0)(scl   6) (nx 0) 0x0000000000000005 named_label
[  5](sec  1)(fl 0x00)(ty   20)(scl   2) (nx 1) 0x000000000000000b following
)");
    constexpr std::string_view text = R"(0000000000000000 <routine>:
   0: 85 c0          test eax,eax
   2: 74 01          je 5 <named_label>
   4: c3             ret

0000000000000005 <named_label>:
   5: e8 00 00 00 00 call a <named_label+0x5>
   a: c3             ret

000000000000000b <following>:
   b: c3             ret
)";
    const auto routine = assembly::resolve_symbol(table, "routine");
    const auto code = assembly::decode(text, routine, nullptr, table.symbols);
    const auto sized = assembly::decode(text, {"routine", 11});
    require(code.at("metrics").at("instructions") == Json(5) && code.at("metrics").at("bytes") == Json(11) &&
                code.at("code_sha256") == sized.at("code_sha256") &&
                assembly::decode(text, table.symbols.back()).at("metrics").at("bytes") == Json(1),
            "Keep named basic blocks in both sized and unsized functions, stopping at the next function");
    const auto checks = assembly::check_code(code, {{}, {"call"}, {"ret,call"}, {{"bytes", 5}}});
    require(!checks[0].at("ok").get<bool>() && checks[1].at("ok").get<bool>() &&
                !checks[2].at("ok").get<bool>(),
            "A local label cannot hide calls, adjacent instructions or excess bytes");
    const auto later = cppe::replace_all(std::string(text), "74 01          je 5 <named_label>",
                                         "74 06          je a <named_label+0x5>");
    require(assembly::decode(later, routine, nullptr, table.symbols).at("metrics") == code.at("metrics"),
            "A forward branch can reach a later instruction past the label");
    const auto fallthrough =
        assembly::decode("0 <routine>:\n 0: 31 c0 xor eax,eax\n2 <inner>:\n 2: ff d0 call rax\n 4: c3 ret\n",
                         routine, nullptr, table.symbols);
    require(fallthrough.at("metrics").at("calls") == Json(1), "Keep a fallthrough block");
    constexpr std::string_view thunk = R"(0 <routine>:
 0: e8 03 00 00 00    call 8 <Sleep>
 5: c3                ret
 6: 90                nop
 7: 90                nop
8 <Sleep>:
 8: ff 25 02 00 00 00 jmp QWORD PTR [rip+0x2] # 10 <__imp_Sleep>
 e: 90                nop
 f: 90                nop
)";
    const auto imported = assembly::decode(thunk, routine, nullptr, table.symbols);
    require(imported.at("metrics").at("bytes") == Json(6) &&
                imported.at("metrics").at("instructions") == Json(2) &&
                imported.at("metrics").at("jumps") == Json(0) && imported.at("trailing_nop_bytes") == Json(2),
            "Keep a called import thunk and its padding out of the selected function");
    require(assembly::decode(thunk, {"routine", 16}).at("metrics").at("bytes") == Json(16),
            "A declared symbol extent takes priority over fallthrough heuristics");
    constexpr std::string_view indirect = R"(0 <routine>:
 0: 48 8d 05 02 00 00 00 lea rax,[rip+0x2] # 9 <named_label>
 7: ff e0                jmp rax
9 <named_label>:
 9: e8 00 00 00 00       call e <named_label+0x5>
 e: c3                   ret
)";
    rejects([&] { assembly::decode(indirect, routine, nullptr, table.symbols); },
            "An indirect jump cannot prove an unsized function ends before the next untyped label");
    require(assembly::decode(indirect, {"routine", 15}).at("metrics").at("calls") == Json(1),
            "Preserve the complete sized function after an indirect jump");
    constexpr std::string_view dispatch = R"(0 <routine>:
 0: 85 ff                test edi,edi
 2: 74 09                je d <routine+0xd>
 4: 48 8d 05 03 00 00 00 lea rax,[rip+0x3] # e <named_label>
 b: ff e0                jmp rax
 d: c3                   ret
e <named_label>:
 e: ff d1                call rcx
10: c3                   ret
)";
    rejects([&] { assembly::decode(dispatch, routine, nullptr, table.symbols); },
            "A later return cannot rule out an earlier indirect jump to a local block");
    const auto complete = assembly::decode(dispatch, {"routine", 17}, nullptr, table.symbols);
    require(complete.at("metrics").at("bytes") == Json(17) &&
                complete.at("metrics").at("instructions") == Json(7) &&
                !assembly::check_code(complete, {{}, {"call"}, {}, {}})[0].at("ok").get<bool>(),
            "A known extent retains the indirectly reached call past a return");
    const auto typed = assembly::decode("0 <routine>:\n 0: ff e0 jmp rax\n 2: 90 nop\n3 <following>:\n"
                                        " 3: c3 ret\n",
                                        routine, nullptr, table.symbols);
    require(typed.at("metrics").at("bytes") == Json(2) && typed.at("trailing_nop_bytes") == Json(1),
            "An indirect tail jump still stops before a typed function");
    rejects([&] { assembly::decode(text, routine); }, "Require boundaries for unsized functions");
    rejects([&] { assembly::decode(text, {"routine", 12}, nullptr, table.symbols); },
            "Reject overlapping functions");
    const auto truncated = text.substr(0, text.find("   5:"));
    rejects([&] { assembly::decode(truncated, routine, nullptr, table.symbols); },
            "Reject missing code after a local label");
    const auto gap = cppe::replace_all(std::string(text), "0005 <named_label>:", "0006 <named_label>:");
    rejects([&] { assembly::decode(gap, routine, nullptr, table.symbols); }, "Reject a misplaced label");
    for (const auto line : {"90 nop\n 0: c3 ret\n", "66 90 xchg ax,ax\n"}) {
        const auto wrapped = std::string("ffffffffffffffff <routine>:\n ffffffffffffffff: ") + line;
        rejects([&] { assembly::decode(wrapped, routine); }, "Reject instruction addresses wrapping to zero");
    }
}

auto control_flow() -> void {
    const auto aliases = assembly::decode(R"(0 <alias>:
 0: 66 e8 00 00 callw 4 <alias+0x4>
 4: 66 e9 00 00 jmpw 8 <alias+0x8>
 8: 66 cb       retfw
)",
                                          {"alias", 10});
    const auto& metrics = aliases.at("metrics");
    require(metrics.at("calls") == Json(1) && metrics.at("jumps") == Json(1) &&
                metrics.at("conditional_branches") == Json(0) &&
                aliases.at("instructions").as_array().back().at("kind") == Json("return"),
            "Classify explicit-width calls, jumps and far returns");
    const auto checks = assembly::check_code(
        aliases, {{"call", "callw"}, {"call", "jmp", "callq"}, {"callw,jmpw", "call,jmp"}, {}});
    const std::array expected{false, true, false, false, true, true, false};
    for (std::size_t i{}; i < expected.size(); ++i) {
        require(checks[i].at("ok").get<bool>() == expected[i], "Only generic bans include width aliases");
    }
    for (const auto opcode : {"0f 0b ud2", "0f 05 syscall", "cd 80 int 0x80"}) {
        const auto listing = std::string("0 <trap>:\n 0: 83 c0 01 add eax,0x1\n 3: ") + opcode +
                             "\n 5: 83 f8 08 cmp eax,0x8\n 8: 75 f6 jne 0 <trap>\n a: c3 ret\n";
        const auto code = assembly::decode(listing, {"trap", 11});
        require(assembly::check_code(code, {{}, {"call"}, {}, {}})[0].at("ok").get<bool>(),
                "A system instruction is distinct from a call");
        rejects([&] { assembly::loop_source(code, 1); }, "Reject a trap or system transfer in a linear path");
    }
    const auto counter = assembly::decode(
        "0 <counter>:\n 0: 83 c0 01 add eax,0x1\n 3: 67 e2 fa addr32 loop 0 <counter>\n 6: c3 ret\n",
        {"counter", 7});
    require(counter.at("back_edges").size() == 1, "Keep prefixed loop evidence");
    rejects([&] { assembly::loop_source(counter, 1); }, "Never silently change a loop counter width");
}

auto repeated_strings() -> void {
    for (const auto instruction :
         {"f3 a4 rep movs BYTE PTR [rdi],BYTE PTR [rsi]", "f3 a6 repz cmps BYTE PTR [rsi],BYTE PTR [rdi]",
          "f2 ae repnz scas al,BYTE PTR [rdi]", "f3 aa rep stos BYTE PTR [rdi],al",
          "f3 ac rep lods al,BYTE PTR [rsi]", "f3 6c rep ins BYTE PTR [rdi],dx",
          "f3 6e rep outs dx,BYTE PTR [rsi]"}) {
        const auto text = std::string("0 <copy>:\n 0: ") + instruction +
                          "\n 2: 83 ea 01 sub edx,0x1\n 5: 75 f9 jne 0 <copy>\n 7: c3 ret\n";
        const auto code = assembly::decode(text, {"copy", 8});
        require(code.at("back_edges").size() == 1, "Preserve the outer loop for inspection");
        rejects([&] { assembly::loop_source(code, 1); },
                "Do not model implicit repeats as a single operation");
    }
    const auto prefixed =
        assembly::decode("0 <copy>:\n 0: f3 3e 67 48 a5 rep ds movs QWORD PTR [edi],QWORD PTR [esi]\n"
                         " 5: 75 f9 jne 0 <copy>\n 7: c3 ret\n",
                         {"copy", 8});
    rejects([&] { assembly::loop_source(prefixed, 1); },
            "Recognize repeat among segment, size and REX prefixes");
    const auto plain = assembly::decode(R"(0 <plain>:
 0: a4             movs BYTE PTR [rdi],BYTE PTR [rsi]
 1: f3 0f 10 40 a4 movss xmm0,DWORD PTR [rax-0x5c]
 6: f2 0f 10 ca    movsd xmm1,xmm2
 a: f3 90          pause
 c: 75 f2          jne 0 <plain>
 e: c3             ret
)",
                                        {"plain", 15});
    const auto [source, count] = assembly::loop_source(plain, 1);
    require(count == 5 && source.contains("movs BYTE PTR") && source.contains("movss xmm0") &&
                source.contains("movsd xmm1") && source.contains("pause"),
            "Keep plain string operations and mandatory F2 and F3 prefixes");
}

auto instructions() -> void {
    const assembly::Symbol total{"total", 8};
    const auto code = assembly::decode(body, total);
    const std::array functions{assembly::Symbol{"total", 0}, assembly::Symbol{"external", 0}};
    const auto padded =
        assembly::decode(std::string(body) + std::string(tail), functions.front(), nullptr, functions);
    require(
        padded.at("metrics") ==
            Json{{"instructions", 4}, {"bytes", 8}, {"calls", 0}, {"conditional_branches", 2}, {"jumps", 0}},
        "Metrics exclude trailing COFF alignment");
    require(padded.at("trailing_nop_bytes").get<int>() == 12 &&
                padded.at("code_sha256") == code.at("code_sha256"),
            "Padding separated from exact byte fingerprint");
    const auto& edges = code.at("back_edges").as_array();
    require(edges.size() == 1 && edges.front().at("start") == Json(0) && edges.front().at("end") == Json(5) &&
                edges.front().at("metrics") == Json{{"instructions", 3},
                                                    {"bytes", 7},
                                                    {"calls", 0},
                                                    {"jumps", 0},
                                                    {"conditional_branches", 2}},
            "The back-edge span includes the branch bytes and excludes the return");
    const auto nested = assembly::decode(R"(0 <loops>:
 0: ff d0 call rax
 2: 90 nop
 3: 75 fd jne 2 <loops+2>
 5: eb f9 jmp 0 <loops>
)",
                                         {"loops", 7});
    const auto& spans = nested.at("back_edges").as_array();
    require(spans.size() == 2 &&
                spans[0].at("metrics") == Json{{"instructions", 2},
                                               {"bytes", 3},
                                               {"calls", 0},
                                               {"jumps", 0},
                                               {"conditional_branches", 1}} &&
                spans[1].at("metrics") == nested.at("metrics"),
            "Overlapping ranges count their own calls and jumps through the final instruction");
    const auto relocated = assembly::decode(cppe::replace_all(std::string(body), "4017", "4057"), total);
    const auto comparison = assembly::compare(code, relocated);
    require(comparison.at("diff_complete").get<bool>() && comparison.at("diff").empty() &&
                comparison.at("identical_bytes").get<bool>(),
            "Relative local targets ignore load address");
    const auto checks = assembly::check_code(code, {{"add"},
                                                    {"call"},
                                                    {"add,jo", "add,jne", "jo,add", "jo,jne,ret"},
                                                    {{"bytes", 8}, {"conditional_branches", 1}}});
    const std::array expected{true, true, true, false, false, true, true, false};
    require(checks.size() == expected.size(), "All code guards evaluated");
    for (std::size_t i{}; i < expected.size(); ++i) {
        require(checks[i].at("ok").get<bool>() == expected[i], "Code guard result");
    }
    for (const auto& value : std::array<assembly::Checks, 4>{{{{"call.*"}, {}, {}, {}},
                                                              {{}, {}, {"jo"}, {}},
                                                              {{}, {}, {"add,"}, {}},
                                                              {{}, {}, {}, {{"bytes", -1}}}}}) {
        rejects([&] { assembly::check_code(code, value); }, "Reject malformed guard");
    }
    for (const auto& invalid :
         cppe::Strings{cppe::replace_all(std::string(body), "401713:", "401714:"),
                       cppe::replace_all(std::string(body), "add ", "(bad) "),
                       cppe::replace_all(std::string(body), "ret", ".byte 0xc3"),
                       cppe::replace_all(std::string(body), "48 03 07", "48 03"),
                       cppe::replace_all(std::string(body), "ret", "data16"), "0 <total>:\n 0: c3 ret\n"}) {
        rejects([&] { assembly::decode(invalid, total); }, "Reject partial or undecoded instructions");
    }
    const auto prefixed = assembly::decode(R"(00000000 <total>:
   0: 90                 nop
   1: ff 10              call QWORD PTR [rax] # 123 <idiv>
   3: f3 48 ab           rep stos QWORD PTR es:[rdi],rax
   6: 90                 nop
   7: c3                 ret
)",
                                           total);
    require(prefixed.at("mnemonics") == Json{{"nop", 2}, {"call", 1}, {"stos", 1}, {"ret", 1}},
            "Comments and prefixes cannot forge guards");
    const auto targeted = cppe::replace_all(std::string(body), "401717 <", "401718 <") + std::string(tail);
    require(assembly::decode(targeted, functions.front(), nullptr, functions).at("trailing_nop_bytes") ==
                Json(0),
            "Referenced NOPs remain code");
    const auto [source, count] = assembly::loop_source(code, 1);
    require(count == 3 && source.contains("jo .Lexit") && source.contains("jne .Lrepeat") &&
                !source.contains("total"),
            "Only selected fall-through path reaches llvm-mca");
    rejects([&] { assembly::loop_source(code, 0); }, "Reject invalid loop number");
    auto internal = code;
    internal["instructions"][1]["target_offset"] = 3;
    rejects([&] { assembly::loop_source(internal, 1); }, "Reject internal control flow");
    require(cppe::html::escape("<b>&\"'") == "&lt;b&gt;&amp;&quot;&#39;",
            "Escape strings from disassembly and project data");
}

auto report_lifetime() -> void {
    cppe::TemporaryDirectory temporary("cppe-reports-");
    const auto root = temporary.path() / "project";
    const auto build = root / "build" / "release";
    const auto proof = build / "verification.json";
    std::filesystem::create_directory(root);
    auto report = Json::object();
    cppe::BuildReports files(root, build, &temporary);
    files.publish(report, "capabilities.json", "{}");
    files.checkpoint(report);
    require(!std::filesystem::exists(proof) && cppe::read_bytes(build / "capabilities.json") == "{}",
            "A disposable build skips intermediate receipts but keeps its compiler record");
    files.save(report);
    require(cppe::read_json(proof) == report &&
                report.at("managed_reports").at("capabilities.json").get<std::string>() == cppe::sha256("{}"),
            "A disposable build writes one final receipt with the evidence hashes");
    rejects([&] { cppe::BuildReports again(root, build, &temporary); },
            "Never reuse a previous disposable build");
    rejects([&] { cppe::BuildReports outside(root, temporary.path() / "other", &temporary); },
            "A disposable build stays inside the temporary project");
    cppe::TemporaryDirectory unrelated("cppe-elsewhere-");
    rejects([&] { cppe::BuildReports wrong(root, root / "outside", &unrelated); },
            "A disposable project must belong to this temporary directory");
    const auto other = root / "retained";
    cppe::BuildReports retained(root, other);
    retained.checkpoint(report);
    require(cppe::read_json(other / "verification.json") == report,
            "Persistent builds keep their recovery checkpoints");
    const auto owned = other / "user.json";
    const auto staged = other / "new.json";
    cppe::create_report(owned, "existing");
    cppe::create_report(staged, "proposed");
    require(cppe::install_report(staged, owned, false) && cppe::read_bytes(owned) == "existing" &&
                cppe::read_bytes(staged) == "proposed",
            "First publication never replaces a competing destination");
}

auto instruction_diffs() -> void {
    using cppe::Strings;
    const auto small =
        assembly::instruction_diff({"push rax", "inc eax", "ret"}, {"push rax", "dec eax", "ret"});
    require(small.complete && small.lines == Strings{"--- baseline", "+++ candidate", "@@ -1,3 +1,3 @@",
                                                     " push rax", "-inc eax", "+dec eax", " ret"},
            "Small diffs retain context and the original instruction counts");
    const auto insertion = assembly::instruction_diff({"nop", "ret"}, {"nop", "nop", "ret"});
    const auto deletion = assembly::instruction_diff({"nop", "nop", "ret"}, {"nop", "ret"});
    require(insertion.complete && deletion.complete &&
                insertion.lines ==
                    Strings{"--- baseline", "+++ candidate", "@@ -1,2 +1,3 @@", " nop", "+nop", " ret"} &&
                deletion.lines ==
                    Strings{"--- baseline", "+++ candidate", "@@ -1,3 +1,2 @@", " nop", "-nop", " ret"},
            "Common ends cannot overlap across a pure insertion or deletion");

    const Strings before(5000, "nop");
    auto after = before;
    after[2500] = "pause";
    const auto local = assembly::instruction_diff(before, after);
    require(local.complete && local.lines.size() == 5004 && local.lines[2503] == "-nop" &&
                local.lines[2504] == "+pause" && std::ranges::count(local.lines, std::string(" nop")) == 4999,
            "A localized change in a large function highlights only the changed instruction");

    const auto large = [](std::string_view instruction) {
        std::string text = "0 <large>:\n 0: 90 nop\n";
        for (std::size_t offset = 1; offset <= 2000; ++offset) {
            text += " " + cppe::hex(offset, 1) + ": ";
            text += instruction;
            text += '\n';
        }
        text += " 7d1: c3 ret\n";
        return assembly::decode(text, {"large", 2002});
    };
    auto baseline = large("f8 clc");
    auto candidate = large("f9 stc");
    candidate["artifact"] = Json{{"version", "GNU objdump"}, {"format", "elf64-x86-64"}};
    Json report{{"kind", "assembly"},
                {"ok", true},
                {"timestamp_utc", ""},
                {"checks", Json::array()},
                {"comparison", assembly::compare(baseline, candidate)},
                {"baseline", std::move(baseline)},
                {"candidate", std::move(candidate)}};
    const auto& comparison = report.at("comparison");
    const auto lines = comparison.at("diff").get<Strings>();
    require(!comparison.at("diff_complete").get<bool>() && !comparison.at("identical_bytes").get<bool>() &&
                lines.size() == 1 && lines.front().contains("2000 baseline and 2000 candidate") &&
                lines.front().contains("alignment limit"),
            "Report the oversized middle explicitly without claiming all instructions changed");
    cppe::TemporaryDirectory temporary("cppe-diff-");
    cppe::Context context;
    context.skill = temporary.path();
    cppe::write_bytes(context.skill / "assets/assembly/assembly.css", "");
    const auto page = cppe::html::render(context, report);
    require(page.contains("alignment limit") && !page.contains("Baseline only") &&
                !page.contains("Candidate only") && !page.contains("insn added") &&
                !page.contains("insn removed") && page.contains(">clc</b>") && page.contains(">stc</b>"),
            "Keep both unaligned listings visible without a misleading legend or highlights");
}

auto flags() -> void {
    using cppe::Strings;
    const auto flags =
        bench::build_flags(Json{{"command", R"("compiler path" -O3 "-O0" -DMSG="a -O1 b" -I "-O2")"}});
    require(flags == Strings{"-O3", "-O0", "-DMSG=a -O1 b", "-I"}, "Quoted compiler flags and operands");
    require(bench::build_flags(Json{{"arguments", Strings{"g++", "-O3", "a -O2 b", "-flto"}}}) ==
                Strings{"-O3", "-flto"},
            "Explicit compilation database arguments");
    require(bench::command_words(R"(g++ '-O0' "a \"path\"" a\ b)", false) ==
                Strings{"g++", "-O0", "a \"path\"", "a b"},
            "POSIX command words");
    require(bench::command_words(R"("C:\Program Files\g++.exe" -O2 "a\\")", true) ==
                Strings{R"(C:\Program Files\g++.exe)", "-O2", "a\\"},
            "Windows paths and backslashes");
    rejects([] { bench::build_flags(Json{{"command", "g++ -O3 @flags.rsp"}}); },
            "Opaque response files must not conceal effective compiler options");
    rejects([] { bench::command_words("g++ -O3 \"-O0", true); }, "Incomplete quotes");
}

auto tradeoffs() -> void {
    Json trials = Json::array();
    const auto add = [&](int bytes, int short_time, int long_time) {
        Json result = Json::object();
        result["ok"] = true;
        result["assembly"]["candidate"]["metrics"]["bytes"] = bytes;
        result["benchmarks"] = Json::array();
        for (const auto& [id, time] :
             std::array<std::pair<std::string_view, int>, 2>{{{"a", short_time}, {"b", long_time}}}) {
            result["benchmarks"].push_back(
                Json{{"id", id}, {"candidate", Json{{"median_ns_per_call", time}, {"mad_ns_per_call", 0}}}});
        }
        trials.push_back(Json{{"result", std::move(result)}});
    };
    trials.push_back(Json{{"result", Json{{"ok", false}}}});
    require(bench::tradeoffs(trials).empty(), "Failed trials are never recommendations");
    add(80, 8, 10);
    add(40, 9, 10);
    add(80, 9, 12);
    add(40, 9, 8);
    add(90, 8, 11);
    const auto rows = bench::tradeoffs(trials);
    const auto& a = rows[std::size_t{0}].at("frontier").as_array();
    const auto& b = rows[std::size_t{1}].at("frontier").as_array();
    require(a.size() == 3 && a[0].at("trial") == Json(2) && a[1].at("trial") == Json(4) &&
                a[2].at("trial") == Json(1),
            "Order by bytes, keep ties, discard strictly worse builds");
    require(b.size() == 1 && b.front().at("trial") == Json(4), "Workloads have independent tradeoffs");
}

auto decisions() -> void {
    using Order = std::vector<std::size_t>;
    const Order ready{0, 2, 4};
    require(bench::trial_order(ready, 0) == ready && bench::trial_order(ready, 1) == Order{4, 2, 0} &&
                bench::trial_order(ready, 2) == Order{2, 4, 0} &&
                bench::trial_order(ready, 3) == Order{0, 4, 2},
            "Balance process order and skip failed builds");
    for (const int count : {0, 2, 3, 5, 22}) {
        rejects([&] { bench::validate_rounds(count, 3); }, "Invalid repetition count");
    }
    rejects([] { bench::validate_rounds(4, -1); }, "Negative threshold");
    rejects([] { bench::validate_rounds(4, 100); }, "Impossible threshold");
    Json trials = Json::array();
    const auto add = [&](std::string_view code, int bytes, int time, int last, int ba) {
        Json medians = Json::array();
        for (int i = 1; i <= 4; ++i) {
            medians.push_back(Json{{"round", i},
                                   {"candidate_batch_ns", i == 4 ? last : time},
                                   {"candidate_ab_batch_ns", time},
                                   {"candidate_ba_batch_ns", ba}});
        }
        Json result{{"ok", true}, {"benchmarks", Json::array()}};
        result["assembly"]["candidate"]["code_sha256"] = code;
        result["assembly"]["candidate"]["metrics"]["bytes"] = bytes;
        result["benchmarks"].push_back(
            Json{{"id", "long"},
                 {"elements", 32},
                 {"calls", 2},
                 {"candidate",
                  Json{{"median_batch_ns", time}, {"median_ab_batch_ns", time}, {"median_ba_batch_ns", ba}}},
                 {"round_medians", std::move(medians)}});
        trials.push_back(Json{{"result", std::move(result)}});
    };
    add("original", 64, 100, 100, 100);
    require(bench::selection(trials, 4, 3).at("status") == Json("no-alternatives"), "No comparison");
    add("original", 64, 60, 60, 60);
    add("noisy", 48, 62, 102, 62);
    add("small change", 40, 98, 98, 98);
    add("order effect", 48, 78, 78, 101);
    trials.push_back(Json{{"result", Json{{"ok", false}}}});
    const auto keep = bench::selection(trials, 4, 3);
    const auto& row = keep.at("workloads").as_array().front();
    const auto& comparisons = row.at("comparisons").as_array();
    require(row.at("preferred_trial") == Json(0) && comparisons.size() == 4 &&
                comparisons[0].at("reason") == Json("identical-code") &&
                comparisons[1].at("reason") == Json("inconsistent") &&
                comparisons[2].at("reason") == Json("below-threshold") &&
                comparisons[3].at("reason") == Json("order-sensitive"),
            "Weak or invalid evidence");
    add("better", 42, 97, 97, 97);
    add("consistent", 80, 90, 90, 90);
    add("smaller", 52, 89, 90, 90);
    const auto change = bench::selection(trials, 4, 3);
    require(change.at("workloads").as_array().front().at("preferred_trial") == Json(8) &&
                change.at("all_workloads").size() == 3,
            "Prefer the best worst round, breaking ties by size");
    require(bench::selection(trials, 1, 0).at("status") == Json("single-round"), "Exploration only");
    trials[std::size_t{}]["result"]["ok"] = false;
    require(bench::selection(trials, 4, 3).at("status") == Json("reference-failed"), "Failed reference");
}

auto link_map() -> void {
    constexpr std::string_view symbol = "sum(std::span<long const>)";
    const std::string owner = "sum(std::span<long const>)  libsum.a(kernel.cpp.o)\r\n";
    require(bench::defining_file("   sum(std::span<long const>)\n" + owner +
                                     "                              caller.cpp.o\r\n"
                                     "sum(std::span<long const>) [clone .cold] other.cpp.o\n",
                                 symbol) == "libsum.a(kernel.cpp.o)",
            "The first file defines the symbol, independent of references and clones");
    require(bench::defining_file("sum   CMakeFiles/my target.dir/sum.cpp.obj\n", "sum") ==
                "CMakeFiles/my target.dir/sum.cpp.obj",
            "Spaces in a directly linked path");
    rejects([&] { bench::defining_file(owner + owner, symbol); }, "Ambiguous map definitions");
    rejects([&] { bench::defining_file(owner, "sum"); }, "Partial link map match");
    const std::string list = "a.cpp.o 0x48\nmy unit.cpp.o 0x1af\r\n";
    require(bench::member_offset(list, "my unit.cpp.o") == 0x1af, "GNU archive byte offset");
    rejects([&] { bench::member_offset(list + list, "a.cpp.o"); }, "Duplicate archive member");
    rejects([&] { bench::member_offset(list, "unit.cpp.o"); }, "Wrong archive member");
    const std::string payload{"a\0\nb", 4};
    const auto archive = "!<arch>\n" + std::string(48, ' ') + "4         `\n" + payload;
    require(bench::member_digest(archive, 68) == cppe::sha256(payload), "Keep exact binary member bytes");
    rejects([&] { bench::member_digest(archive, 67); }, "Impossible member offset");
    rejects([&] { bench::member_digest(archive.substr(0, 71), 68); }, "Truncated member");
    rejects([&] { bench::member_digest("!<thin>\n" + archive.substr(8), 68); }, "Thin archive");
}

auto selection_boundaries() -> void {
    using Batches = std::array<int, 12>;
    const auto trial = [](std::string_view code, Batches samples) {
        std::vector<Json> rounds;
        const bench::Plan plan{1, {{"case", 90, 1}}};
        for (auto batch : samples | std::views::chunk(3)) {
            std::string text = "binding 99 100\nchecked 1\n";
            for (const auto [i, elapsed] : batch | std::views::enumerate) {
                text += std::format("case sample {} {} 100000 {}\n", i, i == 1 ? "BA" : "AB", elapsed);
            }
            rounds.push_back(bench::measurements(text, plan, 3, 0, "binding 99 100"));
        }
        Json result{{"ok", true}, {"benchmarks", bench::pool_rounds(std::move(rounds))}};
        result["assembly"]["candidate"]["code_sha256"] = code;
        result["assembly"]["candidate"]["metrics"]["bytes"] = 64;
        return Json{{"result", std::move(result)}};
    };
    const auto decide = [&](Batches original, Batches alternative) {
        Json trials = Json::array();
        trials.push_back(trial("a", original));
        trials.push_back(trial("b", alternative));
        const auto report = bench::selection(trials, 4, 3);
        return report.at("workloads").as_array().front().at("comparisons").as_array().front();
    };
    Batches before{}, after{};
    before.fill(100000);
    after.fill(97000);
    require(decide(before, after).at("qualified").get<bool>(), "Exact 3% gain on batches of 90 calls");
    after.fill(97001);
    require(!decide(before, after).at("qualified").get<bool>(), "One nanosecond below threshold");
    before.fill(10000);
    const auto exact =
        decide(before, {9500, 10204, 9500, 9500, 10204, 9500, 9500, 9196, 9500, 9500, 9196, 9500});
    require(exact.at("qualified").get<bool>() && exact.at("ba_gain_percent").get<double>() == 3,
            "The midpoint of -2.04 and 8.04 percent qualifies at exactly 3 percent");
    // The BA savings are 10, -1, -1 and 10 percent. Their median hides a
    // regression from 10000 to 10100 ns when the BA samples are pooled.
    const auto reversal =
        decide({10000, 9000, 10000, 10000, 10000, 10000, 10000, 10000, 10000, 10000, 12000, 10000},
               {9500, 8100, 9500, 9500, 10100, 9500, 9500, 10100, 9500, 9500, 10800, 9500});
    require(!reversal.at("qualified").get<bool>() && reversal.at("reason") == Json("order-sensitive") &&
                reversal.at("ba_gain_percent").get<double>() == 4.5 &&
                reversal.at("pooled_ba_gain_percent").get<double>() == -1,
            "The pooled samples must also clear the threshold in both call orders");
    // Each individual round passes. Pooled medians reverse from 97 to 102 ns.
    const auto crossed = decide({114, 113, 98, 96, 85, 93, 95, 94, 103, 96, 117, 118},
                                {114, 108, 109, 88, 112, 84, 88, 90, 84, 96, 114, 113});
    require(crossed.at("worst_gain_percent").get<double>() > 3 &&
                crossed.at("pooled_gain_percent").get<double>() < 0 &&
                crossed.at("reason") == Json("no-pooled-gain") && !crossed.at("qualified").get<bool>(),
            "Never recommend a build that regresses on the pooled measurements");
}

auto timings() -> void {
    const bench::Plan plan{5, {{"small", 2, 4}}};
    const std::string text = "binding 99 100\nchecked 5\nsmall warmup 0 AB 10000 50000\n"
                             "small sample 0 AB 10 5\nsmall sample 1 BA 18 6\nsmall sample 2 AB 20 40\n";
    const auto data = bench::measurements(text, plan, 3, 1, "binding 99 100");
    const auto& row = data[std::size_t{}];
    const auto pooled = bench::pool_rounds({data, data, data, data});
    rejects([&] { bench::pool_rounds({data, Json::array()}); }, "Missing workload in later round");
    const auto& combined = pooled.as_array().front();
    require(combined.at("median_ratio_by_order") == row.at("median_ratio_by_order") &&
                combined.at("round_medians").size() == 4 && combined.at("samples").size() == 12 &&
                combined.at("samples")[3].at("round") == Json(2) && combined.at("warmup").size() == 4,
            "Pooling odd pair counts must preserve the order within each round");
    require(row.at("baseline").at("median_ns_per_call").get<double>() == 9.0 &&
                row.at("candidate").at("mad_ns_per_call").get<double>() == 0.5,
            "Batch statistics exclude warmup");
    require(row.at("median_paired_ratio").get<double>() == 2 &&
                row.at("candidate_faster_pairs").get<int>() == 2,
            "Ratio of each paired observation before median");
    require(!row.at("order_reversal").get<bool>(), "Both orders favor the candidate");
    const auto reversed =
        bench::measurements(cppe::replace_all(text, "1 BA 18 6", "1 BA 18 36"), plan, 3, 1, "binding 99 100");
    require(reversed[std::size_t{}].at("order_reversal").get<bool>(),
            "Report when switching execution order reverses the result");
    const auto tied =
        bench::measurements(cppe::replace_all(text, "1 BA 18 6", "1 BA 18 18"), plan, 3, 1, "binding 99 100");
    require(!tied[std::size_t{}].at("order_reversal").get<bool>(), "A tie is not a reversal");
    for (const auto& bad : cppe::Strings{
             text + "trailing\n", text.substr(0, text.size() - 5),
             cppe::replace_all(text, "99 100", "100 99"), cppe::replace_all(text, "checked 5", "checked 4"),
             cppe::replace_all(text, "1 BA", "1 AB"), cppe::replace_all(text, "10 5", "10 0"),
             cppe::replace_all(text, "20 40", "20 -1")}) {
        rejects([&] { bench::measurements(bad, plan, 3, 1, "binding 99 100"); },
                "Reject forged or incomplete samples");
    }
    cppe::TemporaryDirectory temporary("cppe-control-");
    const auto file = temporary.path() / "samples";
    cppe::create_report(file, "small 2 0 0\n");
    rejects([&] { cppe::create_report(file, "clobber"); }, "Exclusive report creation");
    require(bench::read_plan(file).timed.size() == 1, "Report contents unchanged");
    for (const auto invalid :
         {"", "x 0 0 0\n", "a 1 0 0\na 1 0 0\n", "a 2 1000001 0\n", "x -1 0 0\n", "bad! 2 0 0\n"}) {
        cppe::write_bytes(file, invalid);
        rejects([&] { bench::read_plan(file); }, "Reject invalid workload");
    }
    Json stage{{"name", "test"}, {"details", Json{{"output", "Failed 4\nCandidate mismatch on tail-33\n"}}}};
    require(bench::diagnostic(stage) == "Candidate mismatch on tail-33",
            "Keep useful diagnostics from failed trials");
    stage["details"] = Json{{"launch_error", true}, {"output", "Executable not found: ctest"}};
    require(bench::diagnostic(stage) == "Executable not found: ctest", "Preserve setup failures");
}
}

auto main() -> int {
    try {
        symbols();
        partitions();
        pe_boundaries();
        local_labels();
        control_flow();
        repeated_strings();
        instructions();
        report_lifetime();
        instruction_diffs();
        timings();
        flags();
        tradeoffs();
        decisions();
        selection_boundaries();
        link_map();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
