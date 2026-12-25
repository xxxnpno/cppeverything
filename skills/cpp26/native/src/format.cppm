export module cppe.format;
import std;

// Keep libstdc++ format instantiations in one unit: GCC 16 MinGW can emit
// strong duplicate symbols for inline-function local statics across modules.
export namespace cppe {
auto decimal(std::int64_t value) -> std::string {
    return std::format("{}", value);
}
auto decimal(std::uint64_t value) -> std::string {
    return std::format("{}", value);
}
auto decimal(double value) -> std::string {
    return std::format("{}", value);
}
auto hex(std::uint64_t value, unsigned digits) -> std::string {
    return std::format("{:0{}x}", value, digits);
}
auto format_timestamp() -> std::string {
    return std::format("{:%FT%T}Z",
                       std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now()));
}
}
