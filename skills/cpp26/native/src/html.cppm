export module cppe.html;
import std;
import cppe.common;

namespace cppe::html {
export auto escape(std::string_view text) -> std::string {
    std::string result;
    result.reserve(text.size());
    for (const auto c : text) {
        switch (c) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        case '\'':
            result += "&#39;";
            break;
        default:
            result += c;
        }
    }
    return result;
}
auto number(double value, int digits = 2) -> std::string {
    std::array<char, 96> buffer;
    const auto [end, error] =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed, digits);
    if (error != std::errc{}) {
        throw std::invalid_argument("Out-of-range measurement");
    }
    return std::string(buffer.data(), end);
}
auto name(const Json& code) -> std::string {
    auto text = code.at("symbol").get<std::string>();
    text = text.substr(0, text.find('('));
    return escape(text.substr(0, text.find('@')));
}
auto field(const Json& object, std::string_view key) -> std::string {
    return escape(object.at(key).get<std::string>());
}
auto numeric(const Json& object, std::string_view key) -> std::string {
    if (!object.at(key).is_number()) {
        throw std::invalid_argument("Expected numeric report field");
    }
    return object.at(key).dump();
}

auto metrics(const Json& report) -> std::string {
    const auto& current = report.at("candidate").at("metrics");
    std::string html = "<section><h2>Machine code</h2><p class=note>Static counts for the selected symbols. "
                       "A smaller function can still take longer.</p><div class=metrics>";
    for (const auto& [key, title] : std::array<std::pair<std::string_view, std::string_view>, 4>{
             {{"bytes", "Code bytes"},
              {"instructions", "Instructions"},
              {"conditional_branches", "Conditional branches"},
              {"calls", "Calls"}}}) {
        html += "<div class=box><div class=label>" + std::string(title) + "</div><div class=metric>";
        if (const auto baseline = report.find("baseline")) {
            html += "<span>" + numeric(baseline->at("metrics"), key) + " →</span>";
        }
        html += numeric(current, key) + "</div></div>";
    }
    html += "</div>";
    for (const auto& check : report.at("checks").as_array()) {
        html += check.at("ok").get<bool>() ? "<span class=\"capsule pass\">PASS · "
                                           : "<span class=\"capsule fail\">FAIL · ";
        if (check.contains("metric")) {
            html += field(check, "metric") + " ≤ " + numeric(check, "limit");
        } else {
            html +=
                field(check, "rule") + " " + field(check, "mnemonic") + " (" + numeric(check, "count") + ")";
        }
        html += "</span>";
    }
    return html + "</section>";
}

auto offset_link(const std::string& id, const Json& row, std::string_view key) -> std::string {
    const auto offset = row.at(key).get<std::uint64_t>();
    return "<a href=\"#" + id + std::to_string(offset) + "\">+0x" + hex(offset, 2) + "</a>";
}

auto schedule_model(const Json& model, const std::string& id) -> std::string {
    const auto& summary = model.at("summary");
    const auto throughput = summary.at("BlockRThroughput").get<double>();
    std::string html =
        "<section><h2>LLVM scheduling estimate · " + field(model, "cpu") + "</h2><p>Loop " +
        numeric(model, "loop") + " · Reciprocal block throughput · <strong>" +
        numeric(summary, "BlockRThroughput") + (throughput == 1 ? " cycle" : " cycles") +
        " per iteration</strong></p><p class=note>" + field(model, "scope") +
        "</p><div class=schedule><div class=scroll tabindex=0>"
        "<table><thead><tr><th>Instruction</th><th>Micro-ops</th><th>Latency</th><th>Cycles/op</th>"
        "<th>Effects</th></tr></thead><tbody>";
    for (const auto& item : model.at("instructions").as_array()) {
        html += "<tr><td><code>" + offset_link(id, item, "offset") + " &nbsp;" + field(item, "asm") +
                "</code></td>";
        for (const auto key : {"uops", "latency", "throughput"}) {
            html += "<td>" + (item.at(key).is_null() ? "—" : numeric(item, key)) + "</td>";
        }
        Strings effects;
        if (item.at("may_load").get<bool>()) {
            effects.emplace_back("May load");
        }
        if (item.at("may_store").get<bool>()) {
            effects.emplace_back("May store");
        }
        if (item.at("side_effects").get<bool>()) {
            effects.emplace_back("Unmodeled effects");
        }
        html += "<td>" + (effects.empty() ? "—" : join(effects, " · ")) + "</td></tr>";
    }
    html += "</tbody></table></div>";
    const auto& resources = model.at("resources").as_array();
    if (!resources.empty()) {
        html += "<div class=\"box pressure\"><h3>Resource pressure</h3>"
                "<p class=note>Modeled cycles per iteration</p>";
        const auto peak = resources.front().at("cycles").get<double>();
        for (const auto& item : resources) {
            const auto value = item.at("cycles").get<double>();
            html += "<div class=row><code>" + field(item, "name") + "</code><strong>" + number(value) +
                    "</strong></div><div class=track><div class=\"bar b\" style=\"width:" +
                    number(100 * value / peak) + "%\"></div></div>";
        }
        html += "</div>";
    }
    html += "</div><p class=note>Latency is in cycles. Cycles/op is reciprocal throughput for independent "
            "operations. ";
    if (!resources.empty()) {
        html += "Pressure bars are relative to the busiest resource. ";
    }
    return html + field(model, "version") + "</p></section>";
}

auto edge_table(const Json& part, const std::string& id) -> std::string {
    const auto& edges = part.at("back_edges").as_array();
    if (edges.empty()) {
        return {};
    }
    std::string html =
        "<details class=edges><summary>Back edges · " + std::to_string(edges.size()) +
        "</summary><p class=note>Each row counts the static span from destination through branch. "
        "Spans can overlap or include skipped instructions.</p><div class=scroll tabindex=0>"
        "<table><thead><tr><th>Edge</th><th>Branch → target</th><th>Bytes</th><th>Instructions</th>"
        "<th>Calls</th><th>Conditional</th><th>Jumps</th></tr></thead><tbody>";
    std::size_t index{};
    for (const auto& edge : edges) {
        html += "<tr><td>" + std::to_string(++index) + "</td><td><code>" + offset_link(id, edge, "end") +
                " → " + offset_link(id, edge, "start") + "</code></td>";
        for (const auto key : {"bytes", "instructions", "calls", "conditional_branches", "jumps"}) {
            html += "<td>" + numeric(edge.at("metrics"), key) + "</td>";
        }
        html += "</tr>";
    }
    return html + "</tbody></table></div></details>";
}

auto changes(const Json& report, bool candidate) -> std::set<std::size_t> {
    std::set<std::size_t> result;
    if (!report.contains("comparison") || !report.at("comparison").value("diff_complete", true)) {
        return result;
    }
    const auto diff = report.at("comparison").at("diff").get<Strings>();
    std::size_t index{};
    for (std::size_t i = 3; i < diff.size(); ++i) {
        if (diff[i].starts_with(' ')) {
            ++index;
        } else if (diff[i].starts_with(candidate ? '+' : '-')) {
            result.insert(index++);
        }
    }
    return result;
}

auto listing(const Json& code, const std::string& id, const std::set<std::size_t>& changed, bool candidate)
    -> std::string {
    const auto digest = code.at("code_sha256").get<std::string>();
    std::string html = "<div class=\"box listing\"><div class=caption><div class=label>";
    html += candidate ? "B · Candidate" : "A · Baseline";
    html += "</div><h3>" + name(code) + "</h3><small title=\"" + escape(digest) + "\">SHA-256 · " +
            escape(digest.substr(0, 16)) + "</small></div><div class=lines tabindex=0>";
    std::size_t position{};
    const auto append = [&](const Json& part, const std::string& prefix) {
        html += edge_table(part, prefix);
        const auto& rows = part.at("instructions").as_array();
        const auto address = [](const Json& row) { return row.at("offset").get<std::int64_t>(); };
        for (std::size_t index{}; index < rows.size(); ++index) {
            const auto& item = rows[index];
            const auto offset = item.at("offset").get<std::uint64_t>();
            const auto target = item.value<std::int64_t>("target_offset", -1);
            html += "<div class=\"insn";
            if (changed.contains(position++)) {
                html += candidate ? " added" : " removed";
            }
            if (item.at("kind").get<std::string>() == "conditional") {
                html += " branch";
            }
            html += "\" id=\"" + prefix + std::to_string(offset) + "\" title=\"" + field(item, "bytes") +
                    "\"><span>+0x" + hex(offset, 2) + "</span><b>";
            const auto text = field(item, "display");
            html += target >= 0 && std::ranges::binary_search(rows, target, {}, address)
                        ? "<a href=\"#" + prefix + std::to_string(target) + "\">" + text + "</a>"
                        : text;
            html += "</b></div>";
        }
    };
    append(code, id);
    if (const auto cold = code.find("cold_fragments")) {
        std::size_t index{};
        for (const auto& part : cold->as_array()) {
            html += "<div class=caption><span class=label>Cold fragment · " +
                    numeric(part.at("metrics"), "bytes") + " bytes · " + field(part, "address") +
                    "</span></div>";
            append(part, id + "cold" + std::to_string(++index) + "-");
        }
    }
    return html + "</div></div>";
}

auto instructions(const Json& report, const std::string& id) -> std::string {
    const bool paired = report.contains("baseline");
    std::string html = "<section><h2>Instruction listing</h2><p class=note>Follow underlined branches to "
                       "their targets. Hover over an instruction for its bytes.</p>";
    if (report.at("candidate").contains("cold_fragments") ||
        (paired && report.at("baseline").contains("cold_fragments"))) {
        html +=
            "<p class=note>Totals and checks include cold fragments. Each fragment has its own offsets.</p>";
    }
    if (paired) {
        const auto& comparison = report.at("comparison");
        if (comparison.value("diff_complete", true)) {
            html += "<p class=note><span class=\"key removed\">Baseline only</span> <span class=\"key "
                    "added\">Candidate only</span> · Local branch destinations use relative offsets.</p>";
        } else {
            html += "<p class=note>" + escape(join(comparison.at("diff").get<Strings>(), "\n")) + "</p>";
        }
        html += "<div class=pair>";
        html += listing(report.at("baseline"), id + "a", changes(report, false), false);
    } else {
        html += "<div class=\"pair single\">";
    }
    html += listing(report.at("candidate"), id + "b", changes(report, true), true) + "</div>";
    html += "<details class=panel><summary>Full symbols and code fingerprints</summary>";
    for (const auto side : {"baseline", "candidate"}) {
        if (const auto code = report.find(side)) {
            html += "<p><code>" + field(*code, "symbol") + "</code></p><p><code>" +
                    field(*code, "code_sha256") + "</code></p><p class=note>" +
                    numeric(*code, "trailing_nop_bytes") + " trailing alignment bytes excluded</p>";
            if (code->value("extent_source", "") == "pe-pdata") {
                html += "<p class=note>Function range from the Windows x64 unwind table (.pdata).</p>";
            }
            if (const auto cold = code->find("cold_fragments")) {
                html += "<p class=note>Entry · " + numeric(code->at("entry_metrics"), "bytes") +
                        " bytes</p><p><code>" + field(*code, "entry_code_sha256") + "</code></p>";
                for (const auto& part : cold->as_array()) {
                    html += "<p><code>" + field(part, "symbol") + "</code></p><p><code>" +
                            field(part, "code_sha256") + "</code></p>";
                }
            }
        }
    }
    return html + "</details></section>";
}

auto sample_table(const Json& row, bool process) -> std::string {
    std::string html = "<details class=samples><summary>Paired samples</summary><p class=note>";
    html += process ? "Process time in milliseconds." : "Batch time in nanoseconds.";
    html += " Warmups excluded.</p><div class=scroll tabindex=0><table><thead><tr>"
            "<th>Order</th><th>A</th><th>B</th><th>A/B</th></tr></thead><tbody>";
    const auto sample = [&](std::string_view order, const Json& a, const Json& b) {
        const auto display = [process](const Json& value) {
            return process ? number(value.get<double>() * 1000, 3) : value.dump();
        };
        html += "<tr><td>" + escape(order) + "</td><td>" + display(a) + "</td><td>" + display(b) +
                "</td><td>" + number(a.get<double>() / b.get<double>()) + "×</td></tr>";
    };
    if (process) {
        const auto& a = row.at("reference").at("samples_seconds").as_array();
        const auto& b = row.at("candidate").at("samples_seconds").as_array();
        for (std::size_t i{}; i < a.size(); ++i) {
            sample(i % 2 ? "BA" : "AB", a[i], b.at(i));
        }
    } else {
        for (const auto& pair : row.at("samples").as_array()) {
            auto order = pair.at("order").get<std::string>();
            if (pair.contains("round")) {
                order = "R" + numeric(pair, "round") + " · " + order;
            }
            sample(order, pair.at("baseline_ns"), pair.at("candidate_ns"));
        }
    }
    const auto& order = row.at("median_ratio_by_order");
    return html + "</tbody></table></div><p>Median by order · AB " + number(order.at("AB").get<double>()) +
           "× · BA " + number(order.at("BA").get<double>()) + "×</p></details>";
}

auto timings(const Json& report) -> std::string {
    const bool process = report.at("kind").get<std::string>() == "port-benchmark";
    const auto& schedule = process ? report.at("schedule") : report;
    const auto unit = process ? " ms" : " ns";
    const auto scale = process ? 1000. : 1.;
    const auto center_key = process ? "median_seconds" : "median_ns_per_call";
    const auto mad_key = process ? "mad_seconds" : "mad_ns_per_call";
    std::string html =
        process ? "<section><h2>End-to-end process time</h2>" : "<section><h2>Time per call</h2>";
    html += "<p class=note>Bars show medians, scaled within each workload. The ratio is the median of paired "
            "A/B times. "
            "Above 1× favors B.</p><div class=grid>";
    for (const auto& row : report.at("benchmarks").as_array()) {
        const auto ratio = row.at("median_paired_ratio").get<double>();
        const auto& a = row.at(process ? "reference" : "baseline");
        const auto& b = row.at("candidate");
        html += "<div class=box><div class=row><h3>" + field(row, "id") + "</h3><span class=\"number";
        if (ratio < 1) {
            html += " slower";
        }
        html += "\">" + number(ratio) + "×</span></div><p class=note>";
        if (process) {
            html += "Includes startup, pipe I/O and capture";
        } else {
            html += numeric(row, "elements") + " elements · " + numeric(row, "calls") + " calls per batch";
        }
        html += "</p>";
        const auto maximum = std::max(a.at(center_key).get<double>(), b.at(center_key).get<double>());
        for (const bool candidate : {false, true}) {
            const auto center = (candidate ? b : a).at(center_key).get<double>();
            html += "<div class=row><span>";
            html += candidate ? "B · Candidate" : "A · Baseline";
            html += "</span><strong>" + number(center * scale) + unit +
                    "</strong></div><div class=track><div class=\"bar";
            if (candidate) {
                html += " b";
            }
            html += "\" style=\"width:" + number(100 * center / maximum) + "%\"></div></div>";
        }
        html += "<p>B faster in <strong>" + numeric(row, "candidate_faster_pairs") + " of " +
                numeric(schedule, "runs") +
                "</strong> pairs</p><p class=note>Median absolute deviation · A " +
                number(a.at(mad_key).get<double>() * scale) + unit + " · B " +
                number(b.at(mad_key).get<double>() * scale) + unit + "</p>";
        if (row.at("order_reversal").get<bool>()) {
            html +=
                "<p><strong>AB and BA favor different implementations.</strong> Repeat before choosing.</p>";
        }
        html += sample_table(row, process) + "</div>";
    }
    return html + "</div><p class=note>" + field(report, "scope") + "</p></section>";
}

auto port_results(const Json& report) -> std::string {
    std::string html;
    if (!report.at("artifacts_unchanged").get<bool>()) {
        html += "<div class=error>One or more artifacts changed or could not be verified.</div>";
    }
    if (report.at("kind").get<std::string>() == "port-benchmark") {
        if (report.at("ok").get<bool>()) {
            html += timings(report);
        } else {
            html += "<div class=error>Timing withheld. Review the failed comparison and JSON evidence.</div>";
        }
    }
    html += "<section><h2>Behavior checks</h2><p class=note>Exit status and exact output bytes before "
            "measurement.</p>"
            "<div class=scroll tabindex=0><table><thead><tr><th>Case</th><th>Result</th><th>Stdin bytes</th>"
            "<th>Differences</th></tr></thead><tbody>";
    for (const auto& row : report.at("cases").as_array()) {
        const auto differences = join(row.at("differences").get<Strings>(), ", ");
        html += "<tr><td>" + field(row, "id") + "</td><td>" + field(row, "status") + "</td><td>" +
                numeric(row.at("stdin"), "bytes") + "</td><td>" +
                (differences.empty() ? "—" : escape(differences)) + "</td></tr>";
    }
    return html + "</tbody></table></div><p class=note>Manifest SHA-256 · <code>" +
           field(report, "manifest_sha256") + "</code></p></section>";
}

auto schedule_text(const Json& schedule) -> std::string {
    if (schedule.contains("rounds")) {
        return numeric(schedule, "rounds") + " × " + numeric(schedule, "runs_per_round") +
               " pairs per workload · " + numeric(schedule, "warmup_per_round") + " warmup pairs per round";
    }
    return numeric(schedule, "runs") + " pairs per workload · " + numeric(schedule, "warmup") +
           (schedule.at("warmup").get<int>() == 1 ? " warmup pair" : " warmup pairs");
}

auto processor_label(const Json& environment) -> std::string {
    const auto model = environment.value("processor", "");
    return model.empty() ? "" : " · " + escape(model);
}

auto timing_context(const Json& report) -> std::string {
    const auto& compiler = report.at("verification").at("capabilities");
    return field(report, "system") + " · " + field(report, "machine") + processor_label(report) + " · GCC " +
           field(compiler, "version") + " · Release · " + numeric(report, "cases") + " cases checked · " +
           schedule_text(report);
}

auto summary(const Json& report, const std::string& id) -> std::string {
    if (!report.at("ok").get<bool>()) {
        auto message = "<div class=error>" + field(report, "error") + "</div>";
        if (const auto code = report.find("assembly")) {
            message += metrics(*code) + instructions(*code, id);
        }
        return message;
    }
    const auto& code = report.at("assembly");
    return metrics(code) + timings(report) + instructions(code, id);
}

auto build_label(const Json& trials, std::size_t index) -> std::string {
    const auto& trial = trials[index];
    const auto file = path_from(trial.at("implementation").get<std::string>()).filename();
    return "Trial " + std::to_string(index) + " · " + escape(path_text(file)) + " · " +
           field(trial, "profile");
}

auto build_link(const Json& trials, std::size_t index) -> std::string {
    return "<a href=\"#build" + std::to_string(index) + "\">" + build_label(trials, index) + "</a>";
}

auto selection_summary(const Json& report) -> std::string {
    const auto& selection = report.at("selection");
    const auto& trials = report.at("trials");
    std::string html = "<section><h2>Comparison with the original</h2>";
    const auto status = field(selection, "status");
    if (status != "compared") {
        html += "<p>";
        if (status == "single-round") {
            html += "Exploratory run. Use at least four rounds for a recommendation.";
        } else if (status == "reference-failed") {
            html += "The original failed verification or timing. No replacement can be recommended.";
        } else {
            html += "No alternative completed all the checks and measurements.";
        }
        return html + "</p></section>";
    }
    const auto minimum = selection.at("min_gain_percent").get<int>();
    const auto threshold =
        minimum ? "save at least " + std::to_string(minimum) + "%" : "reduce time per call";
    html += "<p class=note>Reference build · " + build_link(trials, 0) +
            ". Compare candidate time per call across builds. A change must " + threshold +
            " in every round and across all samples. For each call order (AB and BA), both the median "
            "round saving and the pooled saving must also pass. Decisions use the values before display "
            "rounding. Identical function bytes never qualify.</p><div class=grid>";
    std::string table = "<div class=scroll tabindex=0><table><thead><tr><th>Workload</th><th>Build</th>"
                        "<th>Verdict</th><th>Pooled</th><th>Median round</th><th>Worst</th>"
                        "<th>Median AB</th><th>Median BA</th><th>Pooled AB</th><th>Pooled BA</th>";
    for (int i = 1; i <= report.at("rounds").get<int>(); ++i) {
        table += "<th>R" + std::to_string(i) + "</th>";
    }
    table += "</tr></thead><tbody>";
    for (const auto& row : selection.at("workloads").as_array()) {
        const auto choice = row.at("preferred_trial").get<std::size_t>();
        html += "<div class=\"box decision\"><span class=label>" + field(row, "id") + "</span>";
        if (!choice) {
            html += "<h3>Keep the original</h3><p class=note>No alternative cleared every check.</p>";
        }
        for (const auto& item : row.at("comparisons").as_array()) {
            const auto index = item.at("trial").get<std::size_t>();
            const auto link = build_link(trials, index);
            const auto gain = [&](std::string_view key) { return number(item.at(key).get<double>()) + "%"; };
            if (index == choice) {
                html += "<h3>" + link + "</h3><p><strong>" + gain("pooled_gain_percent") +
                        " less time</strong> · " + gain("worst_gain_percent") + " in the worst round</p>";
            }
            const auto reason = replace_all(field(item, "reason"), "-", " ");
            table += "<tr><td>" + field(row, "id") + "</td><td>" + link + "</td><td>" + reason + "</td>";
            for (const auto key :
                 {"pooled_gain_percent", "median_gain_percent", "worst_gain_percent", "ab_gain_percent",
                  "ba_gain_percent", "pooled_ab_gain_percent", "pooled_ba_gain_percent"}) {
                table += "<td>" + gain(key) + "</td>";
            }
            for (const auto& value : item.at("round_gain_percent").as_array()) {
                table += "<td>" + number(value.get<double>()) + "%</td>";
            }
            table += "</tr>";
        }
        html += "</div>";
    }
    html += "</div><p>";
    if (selection.at("all_workloads").empty()) {
        html += "No single change cleared the threshold for every workload.";
    } else {
        html += "<strong>Qualified on every workload</strong>";
        for (const auto& index : selection.at("all_workloads").as_array()) {
            html += " · " + build_link(trials, index.get<std::size_t>());
        }
    }
    html += "</p><details class=panel><summary>Round-by-round evidence</summary>"
            "<p class=note>Positive percentages mean less time than trial 0. Pooled compares the medians "
            "of all measured samples. Median round summarizes the round savings. AB and BA compare the "
            "candidate when it runs second and first inside each process. Choices favor the largest "
            "worst-round saving, then the smaller function.</p>" +
            table +
            "</tbody></table></div>"
            "<p class=note>Process order by trial number</p>";
    for (const auto& order : report.at("round_order").as_array()) {
        html += "<code>" + escape(order.dump()) + "</code> ";
    }
    return html + "</details></section>";
}

auto sweep(const Json& report) -> std::string {
    const auto& trials = report.at("trials");
    std::string html = selection_summary(report);
    if (!report.at("tradeoffs").empty()) {
        html += "<section><h2>Size and time tradeoffs</h2><p class=note>Each row is a passing build. No "
                "other build improves its size or median time without making the other worse. "
                "MAD is the median absolute deviation. Repeat close results before choosing.</p>"
                "<div class=scroll "
                "tabindex=0><table><thead><tr><th>Workload</th><th>Build</th><th>Bytes</th><th>Median "
                "ns/call</th><th>MAD ns</th></tr></thead><tbody>";
        for (const auto& row : report.at("tradeoffs").as_array()) {
            for (const auto& point : row.at("frontier").as_array()) {
                const auto index = point.at("trial").get<std::size_t>();
                html += "<tr><td>" + field(row, "id") + "</td><td>" + build_link(trials, index) +
                        "</td><td>" + numeric(point, "bytes") + "</td><td>" +
                        number(point.at("median_ns_per_call").get<double>()) + "</td><td>" +
                        number(point.at("mad_ns_per_call").get<double>()) + "</td></tr>";
            }
        }
        html += "</tbody></table></div></section>";
    }
    html += "<section><h2>Candidate measurements</h2><p class=note>Median nanoseconds per call. Matching "
            "hashes indicate identical function bytes.</p>";
    auto headings = Strings{"Build", "Bytes", "SHA-256"};
    for (const auto& trial : trials.as_array()) {
        const auto& result = trial.at("result");
        if (!result.at("ok").get<bool>()) {
            continue;
        }
        for (const auto& row : result.at("benchmarks").as_array()) {
            headings.push_back(field(row, "id"));
        }
        break;
    }
    html += "<div class=scroll tabindex=0><table><thead><tr>";
    for (const auto& label : headings) {
        html += "<th>" + label + "</th>";
    }
    html += "</tr></thead><tbody>";
    std::string panels;
    for (std::size_t index{}; index < trials.size(); ++index) {
        const auto& result = trials[index].at("result");
        html += "<tr><td>" + build_link(trials, index) + "</td>";
        if (result.at("ok").get<bool>()) {
            const auto& code = result.at("assembly").at("candidate");
            html += "<td>" + numeric(code.at("metrics"), "bytes") + "</td><td><code>" +
                    field(code, "code_sha256").substr(0, 12) + "</code></td>";
            for (const auto& row : result.at("benchmarks").as_array()) {
                html += "<td>" + number(row.at("candidate").at("median_ns_per_call").get<double>()) + "</td>";
            }
        } else {
            html += "<td colspan=\"" + std::to_string(headings.size() - 1) + "\">" + field(result, "status");
            if (result.contains("failed_round")) {
                html += " in round " + numeric(result, "failed_round");
            }
            html += "</td>";
        }
        html += "</tr>";
        panels += "<details class=panel id=build" + std::to_string(index) + "><summary>" +
                  build_label(trials, index) + " · " + field(result, "status") + "</summary>";
        if (result.at("ok").get<bool>()) {
            panels += "<p class=note>" + timing_context(result) + "</p>";
            if (const auto proof = result.find("source_evidence")) {
                const auto owner = path_from(proof->at("definition").get<std::string>()).filename();
                panels += "<p class=note>Linked from <code>" + escape(path_text(owner)) +
                          "</code> · Object SHA-256 <code>" +
                          field(proof->at("object"), "sha256").substr(0, 12) + "</code></p>";
            }
        }
        panels += summary(result, "trial" + std::to_string(index)) + "</details>";
    }
    return html + "</tbody></table></div><p class=note>" + field(report, "scope") +
           "</p></section><h2>Individual builds</h2>" + panels;
}

export auto render(const Context& context, const Json& report) -> std::string {
    const auto kind = report.at("kind").get<std::string>();
    const bool success = report.at("ok").get<bool>();
    std::string title, subtitle, contents;
    const bool port = kind == "port-benchmark" || kind == "port-check";
    if (port) {
        title = field(report, "name");
        const auto& system = report.at("environment");
        subtitle = field(system, "platform") + " · " + field(system, "machine") + processor_label(system) +
                   " · " + std::to_string(report.at("cases").size()) +
                   (report.at("cases").size() == 1 ? " behavior check" : " behavior checks");
        if (const auto schedule = report.find("schedule")) {
            subtitle += " · " + schedule_text(*schedule);
        }
        contents = port_results(report);
    } else if (kind == "assembly-sweep") {
        title = "Optimization sweep";
        subtitle = numeric(report, "rounds") +
                   (report.at("rounds").get<int>() == 1 ? " round · " : " rounds · ") +
                   std::to_string(report.at("trials").size()) + " trials · " +
                   std::to_string(report.at("code_groups").size()) + " distinct passing code hashes";
        if (!report.at("trials").empty()) {
            subtitle += processor_label(report.at("trials").as_array().front().at("result"));
        }
        contents = sweep(report);
    } else if (kind == "kernel-benchmark") {
        title = "Kernel comparison";
        if (success) {
            const auto& code = report.at("assembly");
            title = name(code.at("baseline")) + " → " + name(code.at("candidate"));
            subtitle = timing_context(report);
        } else {
            subtitle = "Timing withheld";
        }
        contents = summary(report, "kernel");
    } else {
        const auto& candidate = report.at("candidate");
        if (const auto before = report.find("baseline"); before && name(*before) != name(candidate)) {
            title = name(*before) + " → ";
        }
        title += name(candidate);
        subtitle =
            field(candidate.at("artifact"), "version") + " · " + field(candidate.at("artifact"), "format");
        contents = metrics(report);
        if (const auto model = report.find("model")) {
            contents += schedule_model(*model, "functionb");
        }
        contents += instructions(report, "function");
    }
    const auto css = read_text(context.skill / "assets/assembly/assembly.css");
    const std::string status =
        success ? "<span class=tag>Passed</span>"
                : "<span class=\"tag fail\">" + escape(report.value("status", "Check failed")) + "</span>";
    const std::string section = port ? "process comparison" : "x86-64";
    return "<!doctype html><html lang=en><head><meta charset=utf-8>"
           "<meta name=viewport content=\"width=device-width, initial-scale=1\">"
           "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src "
           "'unsafe-inline'; base-uri 'none'; form-action 'none'\">"
           "<title>" +
           title + " · cppeverything</title><style>" + css +
           "</style></head>"
           "<body><header><div class=wrap><div class=brand><span>cppeverything &nbsp; / &nbsp; " +
           section + "</span>" + status + "</div><h1>" + title + "</h1><p>" + subtitle +
           "</p></div></header><main>" + contents + "<footer class=note>cppeverything · " +
           field(report, "timestamp_utc") +
           " · Generated locally. Recheck on the deployment CPU.</footer></main></body></html>\n";
}
}
