#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>
#include <cstring>
#include <set>
#include <regex>

using Json = nlohmann::ordered_json;
using Event = bool (*)(void*, int, const char*, std::size_t, std::int64_t, std::uint64_t, double);

namespace {
auto emit(const Json& value, Event event, void* context, std::size_t depth = 0) -> bool {
    if (depth > 512) { throw std::invalid_argument("Document nesting exceeds 512 levels"); }
    if (value.is_null()) { return event(context, 0, nullptr, 0, 0, 0, 0); }
    if (value.is_boolean()) { return event(context, 1, nullptr, 0, value.get<bool>(), 0, 0); }
    if (value.is_number_unsigned()) { return event(context, 3, nullptr, 0, 0, value.get<std::uint64_t>(), 0); }
    if (value.is_number_integer()) { return event(context, 2, nullptr, 0, value.get<std::int64_t>(), 0, 0); }
    if (value.is_number_float()) { return event(context, 4, nullptr, 0, 0, 0, value.get<double>()); }
    if (value.is_string()) {
        const auto& text = value.get_ref<const std::string&>();
        return event(context, 5, text.data(), text.size(), 0, 0, 0);
    }
    if (!event(context, value.is_array() ? 6 : 7, nullptr, 0, 0, 0, 0)) { return false; }
    for (const auto& [key, child] : value.items()) {
        if (value.is_object() && !event(context, 8, key.data(), key.size(), 0, 0, 0)) { return false; }
        if (!emit(child, event, context, depth + 1)) { return false; }
    }
    return event(context, 9, nullptr, 0, 0, 0, 0);
}
}

extern "C" auto cppe_data_parse(const char* text, std::size_t length, bool toml,
    Event event, void* context, char* error, std::size_t capacity) noexcept -> bool {
    try {
        std::string input(text, length);
        if (toml) { std::ostringstream output; output << toml::json_formatter(toml::parse(input)); input = output.str(); }
        std::vector<std::set<std::string>> keys;
        const auto duplicate_check = [&](int depth, Json::parse_event_t kind, Json& parsed) -> bool {
            if (depth > 512) { throw std::invalid_argument("Document nesting exceeds 512 levels"); }
            if (kind == Json::parse_event_t::object_start) { keys.emplace_back(); }
            if (kind == Json::parse_event_t::key && !keys.back().insert(parsed.get<std::string>()).second) { throw std::invalid_argument("Duplicate JSON field: " + parsed.get<std::string>()); }
            if (kind == Json::parse_event_t::object_end) { keys.pop_back(); }
            return true;
        };
        return emit(Json::parse(input, duplicate_check), event, context);
    } catch (const std::exception& failure) {
        if (capacity) { const auto count = std::min(capacity - 1, std::strlen(failure.what())); std::memcpy(error, failure.what(), count); error[count] = '\0'; }
        return false;
    } catch (...) { if (capacity) { error[0] = '\0'; } return false; }
}

// A normal translation unit also avoids GCC MinGW's duplicate inline-static
// symbols when std::regex and header-based parsers meet import std consumers.
extern "C" auto cppe_regex_scan(const char* text, std::size_t length,
    const char* expression, std::size_t expression_length, bool full,
    bool (*event)(void*, std::size_t, std::size_t), void* context,
    char* error, std::size_t capacity) noexcept -> bool {
    try {
        const std::string source(text,length);
        const std::regex pattern(std::string(expression,expression_length),std::regex::ECMAScript | std::regex::multiline);
        if (full) { if (std::regex_match(source,pattern)) { return event(context,0,length); } }
        else {
            for (auto match = std::sregex_iterator(source.begin(),source.end(),pattern); match != std::sregex_iterator{}; ++match) {
                if (!event(context,static_cast<std::size_t>(match->position()),static_cast<std::size_t>(match->length()))) { return false; }
            }
        }
        return true;
    } catch (const std::exception& failure) {
        if (capacity) { const auto count = std::min(capacity - 1,std::strlen(failure.what())); std::memcpy(error,failure.what(),count); error[count] = '\0'; }
        return false;
    } catch (...) { if (capacity) { error[0] = '\0'; } return false; }
}
