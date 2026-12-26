import std;
import cppe.common;
import cppe.disassembly;
import cppe.mca;

namespace {
using cppe::Json;
namespace assembly = cppe::assembly;

auto require(bool condition, std::string_view message) -> void {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

auto sample() -> Json {
    return cppe::parse_json(R"({
        "TargetInfo": {"CPUName": "skylake", "Resources": ["Port5", "Load.\u0000", "Port1", "Idle"]},
        "CodeRegions": [{
            "SummaryView": {"Iterations": 100, "Instructions": 200, "BlockRThroughput": 0.5},
            "Instructions": ["add\teax, dword ptr [rdi]", "jne\t.Lrepeat"],
            "InstructionInfoView": {"InstructionList": [
                {"Instruction": 0, "NumMicroOpcodes": 2, "Latency": 6, "RThroughput": 0.5,
                 "mayLoad": true, "mayStore": false, "hasUnmodeledSideEffects": false},
                {"Instruction": 1, "NumMicroOpcodes": 1, "Latency": 1, "RThroughput": 0.5,
                 "mayLoad": false, "mayStore": false, "hasUnmodeledSideEffects": false}
            ]},
            "ResourcePressureView": {"ResourcePressureInfo": [
                {"InstructionIndex": 0, "ResourceIndex": 1, "ResourceUsage": 0.25},
                {"InstructionIndex": 1, "ResourceIndex": 0, "ResourceUsage": 0.5},
                {"InstructionIndex": 1, "ResourceIndex": 2, "ResourceUsage": 0.5},
                {"InstructionIndex": 2, "ResourceIndex": 0, "ResourceUsage": 0.5},
                {"InstructionIndex": 2, "ResourceIndex": 1, "ResourceUsage": 0.25},
                {"InstructionIndex": 2, "ResourceIndex": 2, "ResourceUsage": 0.5},
                {"InstructionIndex": 2, "ResourceIndex": 3, "ResourceUsage": 0}
            ]}
        }]
    })");
}

auto model_cases() -> void {
    const auto code = assembly::decode(R"(0 <sum>:
 0: 90    nop
 1: 03 07 add eax,DWORD PTR [rdi] # 123 <other_symbol>
 3: 75 fc jne 1 <sum+0x1>
 5: c3    ret
)",
                                       {"sum", 6});
    auto selected = Json::array();
    const auto [source, count] = assembly::loop_source(code, 1, &selected);
    require(count == 2 && !source.contains("other_symbol") && !source.contains("sum") &&
                source.contains("jne .Lrepeat"),
            "Keep symbol text and unrelated instructions out of the modeled path");
    const auto data = sample();
    const auto report = assembly::model_estimates(data, "skylake", selected);
    const auto& rows = report.at("instructions").as_array();
    require(report.at("summary") == data.at("CodeRegions").as_array().front().at("SummaryView") &&
                rows.size() == 2 && rows[0].at("offset") == Json(1) && rows[1].at("offset") == Json(3) &&
                rows[0].at("asm") == Json("add eax,DWORD PTR [rdi]") && rows[1].at("asm") == Json("jne +0x1"),
            "Attach estimates to the original offsets and disassembly");
    require(rows[0].at("uops") == Json(2) && rows[0].at("latency") == Json(6) &&
                rows[0].at("throughput") == Json(0.5) && rows[0].at("may_load").get<bool>() &&
                !rows[0].at("may_store").get<bool>() && !rows[0].at("side_effects").get<bool>(),
            "Keep LLVM schedule fields and flags distinct");
    require(report.at("resources") == Json::array({Json{{"name", "Port1"}, {"cycles", 0.5}},
                                                   Json{{"name", "Port5"}, {"cycles", 0.5}},
                                                   Json{{"name", "Load.0"}, {"cycles", 0.25}}}),
            "Use sorted iteration totals once and normalize multi-unit resource names");

    auto unknown = data;
    auto& info = unknown["CodeRegions"][0]["InstructionInfoView"]["InstructionList"];
    info[0]["NumMicroOpcodes"] = 8191;
    info[0]["Latency"] = 0;
    info[0]["RThroughput"] = 0.;
    info[1]["Latency"] = std::numeric_limits<std::uint32_t>::max();
    info[1].erase("RThroughput");
    const auto estimates = assembly::model_estimates(unknown, "skylake", selected);
    const auto& values = estimates.at("instructions").as_array();
    require(values[0].at("uops").is_null() && values[0].at("latency") == Json(0) &&
                values[0].at("throughput").is_null() && values[1].at("latency").is_null() &&
                values[1].at("throughput").is_null(),
            "Distinguish valid zero latency from unavailable metrics");

    const auto rejects = [&](std::function_ref<void(Json&)> change) {
        auto invalid = data;
        change(invalid["CodeRegions"][0]);
        try {
            assembly::model_estimates(invalid, "skylake", selected);
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("Accepted malformed llvm-mca estimates");
    };
    rejects([](Json& r) { r["SummaryView"]["Instructions"] = 199; });
    rejects([](Json& r) { r["InstructionInfoView"]["InstructionList"][1]["Instruction"] = 0; });
    rejects([](Json& r) { r["InstructionInfoView"]["InstructionList"].as_array().pop_back(); });
    rejects([](Json& r) { r["InstructionInfoView"]["InstructionList"][0]["RThroughput"] = -0.5; });
    rejects([](Json& r) { r["InstructionInfoView"]["InstructionList"][0]["mayLoad"] = 1; });
    rejects([](Json& r) { r["ResourcePressureView"]["ResourcePressureInfo"][0]["InstructionIndex"] = 3; });
    rejects([](Json& r) { r["ResourcePressureView"]["ResourcePressureInfo"][0]["ResourceIndex"] = 4; });
    rejects([](Json& r) { r["ResourcePressureView"]["ResourcePressureInfo"][0]["ResourceUsage"] = -1; });
    rejects([](Json& r) { r["ResourcePressureView"]["ResourcePressureInfo"][4]["ResourceUsage"] = 0; });
    rejects([](Json& r) { r["ResourcePressureView"]["ResourcePressureInfo"][5]["ResourceIndex"] = 0; });
}
}

auto main() -> int {
    try {
        model_cases();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
