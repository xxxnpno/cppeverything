export module cppe.port;
import std;
import cppe.common;
import cppe.manifest;
import cppe.metrics;

namespace cppe {
constexpr std::array<std::string_view, 2> actors{"reference", "candidate"};

auto stream_record(std::string_view value) -> Json {
    return {{"bytes", value.size()},
            {"sha256", sha256(value)},
            {"preview_base64", base64_encode(value.substr(0, 256))}};
}

auto observed_record(const Observation& observed) -> Json {
    return {{"returncode", observed.returncode ? Json(*observed.returncode) : Json(nullptr)},
            {"seconds", observed.seconds},
            {"failure", observed.failure ? Json(*observed.failure) : Json(nullptr)},
            {"detail", observed.detail},
            {"stdout", stream_record(observed.out)},
            {"stderr", stream_record(observed.err)}};
}

auto observe_case(const Manifest& manifest, const PortCase& test, std::size_t actor) -> Observation {
    const auto& command = manifest.commands.at(actor);
    auto arguments = command.argv;
    arguments.insert(arguments.end(), test.args.begin(), test.args.end());
    return observe(arguments, command.cwd, test.input, manifest.timeout, manifest.limit, command.env);
}

struct Snapshot {
    Json hashes = Json::object();
    bool complete = true;
};

auto snapshot(const Manifest& manifest) -> Snapshot {
    Snapshot result;
    for (const auto& command : manifest.commands) {
        for (const auto& file : command.artifacts) {
            const auto key = path_text(file);
            if (result.hashes.contains(key)) {
                continue;
            }
            try {
                result.hashes[key] = file_hash(file);
            } catch (const std::exception&) {
                result.hashes[key] = nullptr;
                result.complete = false;
            }
        }
    }
    for (const auto& [path, hash] : manifest.fixtures) {
        try {
            const auto current = file_hash(path);
            result.hashes[path_text(path)] = current;
            if (current != hash) {
                result.complete = false;
            }
        } catch (const std::exception&) {
            result.hashes[path_text(path)] = nullptr;
            result.complete = false;
        }
    }
    return result;
}

auto check_case(const Manifest& manifest, const PortCase& test, Observation& reference, bool& blocked)
    -> Json {
    reference = observe_case(manifest, test, 0);
    Json row{{"id", test.id},
             {"args", test.args},
             {"stdin", stream_record(test.input)},
             {"expected", Json{{"returncode", test.status},
                               {"stdout", test.out ? stream_record(*test.out) : Json(nullptr)},
                               {"stderr", test.err ? stream_record(*test.err) : Json(nullptr)}}},
             {"reference", observed_record(reference)},
             {"candidate", nullptr},
             {"status", "reference-error"}};
    Strings differences;
    if (reference.returncode != test.status) {
        differences.push_back("returncode");
    }
    if (test.out && reference.out != *test.out) {
        differences.push_back("stdout");
    }
    if (test.err && reference.err != *test.err) {
        differences.push_back("stderr");
    }
    if (reference.failure) {
        differences.push_back(*reference.failure);
    }
    if (!differences.empty()) {
        blocked = true;
    } else {
        const auto candidate = observe_case(manifest, test, 1);
        row["candidate"] = observed_record(candidate);
        if (reference.returncode != candidate.returncode) {
            differences.push_back("returncode");
        }
        if (reference.out != candidate.out) {
            differences.push_back("stdout");
        }
        if (reference.err != candidate.err) {
            differences.push_back("stderr");
        }
        if (candidate.failure) {
            differences.push_back(*candidate.failure);
            if (candidate.failure == "launch") {
                blocked = true;
            }
        }
        row["status"] = candidate.same_result(reference) ? "passed" : "mismatch";
    }
    row["differences"] = differences;
    return row;
}

auto time_case(const Manifest& manifest, const PortCase& test, const Observation& golden, int runs,
               int warmup, bool& blocked) -> Json {
    std::array<Samples, 2> times;
    Json row{{"id", test.id}, {"status", "unstable-or-failed"}, {"observations", Json::array()}};
    for (const bool measured : {false, true}) {
        for (int iteration{}; iteration < (measured ? runs : warmup); ++iteration) {
            for (std::size_t position{}; position < actors.size(); ++position) {
                const auto actor = (iteration % 2) ? 1 - position : position;
                const auto result = observe_case(manifest, test, actor);
                auto entry = observed_record(result);
                entry["phase"] = measured ? "measured" : "warmup";
                entry["iteration"] = iteration;
                entry["actor"] = actors[actor];
                row["observations"].push_back(std::move(entry));
                if (!result.same_result(golden) || result.seconds <= 0) {
                    if (actor == 0 || result.failure == "launch" || result.seconds <= 0) {
                        blocked = true;
                    }
                    return row;
                }
                if (measured) {
                    times[actor].push_back(result.seconds);
                }
            }
        }
    }
    row["status"] = "passed";
    row["reference"] = elapsed_stats(times[0]);
    row["candidate"] = elapsed_stats(times[1]);
    row["reference_over_candidate_median_ratio"] = median(times[0]) / median(times[1]);
    paired_summary(row, times[0], times[1]);
    auto ratios = Json::array();
    for (std::size_t index{}; index < times[0].size(); ++index) {
        ratios.push_back(times[0][index] / times[1][index]);
    }
    row["paired_ratios"] = std::move(ratios);
    return row;
}

export auto run_port(const Context& context, const fs::path& input, bool benchmark = false, int runs = 7,
                     int warmup = 1, const std::optional<fs::path>& candidate = std::nullopt) -> Json {
    validate_schedule(runs, warmup);
    const auto path = resolved(input);
    const auto manifest = load_manifest(context, path, candidate);
    if (benchmark && !std::ranges::any_of(manifest.cases, &PortCase::benchmark)) {
        throw std::invalid_argument("Choose a workload with benchmark set to true before measuring");
    }
    const auto before = snapshot(manifest);
    Json report{
        {"schema_version", 1},
        {"kind", benchmark ? "port-benchmark" : "port-check"},
        {"name", manifest.name},
        {"timestamp_utc", timestamp()},
        {"manifest", path_text(path)},
        {"manifest_sha256", manifest.hash},
        {"cases", Json::array()},
        {"benchmarks", Json::array()},
        {"environment", host_environment()},
        {"artifacts_before", before.hashes},
        {"scope", "Exact stdout/stderr bytes and exit status. Filesystem and network side effects are "
                  "outside this comparison."},
        {"measurement", "End-to-end process wall time including startup, pipe I/O and capture."},
        {"limits", Json{{"timeout_seconds", manifest.timeout}, {"output_limit_bytes", manifest.limit}}},
        {"commands",
         Json{{"reference", manifest.commands[0].evidence}, {"candidate", manifest.commands[1].evidence}}}};
    bool blocked = !before.complete;
    bool passed = true;
    std::map<std::string, Observation> golden;
    for (const auto& test : manifest.cases) {
        Observation reference;
        auto row = check_case(manifest, test, reference, blocked);
        if (row.at("status").get<std::string>() != "passed") {
            passed = false;
        }
        if (test.benchmark && benchmark) {
            golden.emplace(test.id, std::move(reference));
        }
        report["cases"].push_back(std::move(row));
    }
    const auto stable = [&](const Snapshot& current) -> bool {
        if (!before.complete || !current.complete || before.hashes != current.hashes) {
            return false;
        }
        try {
            return file_hash(path) == manifest.hash;
        } catch (const std::exception&) {
            return false;
        }
    };
    // Code invoked during the initial comparison may have modified an input.
    // Verify the exact artifacts again before collecting any timed samples.
    const bool changed_during_check = benchmark && passed && !blocked && !stable(snapshot(manifest));
    const bool ready = passed && !blocked && !changed_during_check;
    if (benchmark && ready) {
        report["schedule"] =
            Json{{"runs", runs},
                 {"warmup", warmup},
                 {"order", "reference/candidate on even iterations, candidate/reference on odd iterations"}};
        for (const auto& test : manifest.cases) {
            if (!test.benchmark) {
                continue;
            }
            auto row = time_case(manifest, test, golden.at(test.id), runs, warmup, blocked);
            passed = row.at("status").get<std::string>() == "passed";
            report["benchmarks"].push_back(std::move(row));
            if (!passed) {
                break;
            }
        }
    }
    const auto after = snapshot(manifest);
    const bool unchanged = !changed_during_check && stable(after);
    report["artifacts_after"] = after.hashes;
    report["artifacts_unchanged"] = unchanged;
    blocked = blocked || !unchanged;
    const auto ok = passed && !blocked;
    report["ok"] = ok;
    report["exit_code"] = blocked ? 2 : ok ? 0 : 1;
    const auto status = blocked ? "blocked" : ok ? "passed" : "failed";
    report["status"] = status;
    report["benchmark_status"] = !benchmark ? "not-requested" : ready ? status : "skipped";
    if (!ok) {
        for (auto& row : report["benchmarks"].as_array()) {
            row.erase("reference_over_candidate_median_ratio");
            row.erase("paired_ratios");
            row.erase("median_paired_ratio");
            row.erase("median_ratio_by_order");
            row.erase("order_reversal");
            row.erase("candidate_faster_pairs");
        }
    }
    return report;
}
}
