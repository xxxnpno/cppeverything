#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>
#include <cstring>
#include <set>
#include <pugixml.hpp>
#include <charconv>

using Json = nlohmann::ordered_json;
using Event = bool (*)(void*, int, const char*, std::size_t, std::int64_t, std::uint64_t, double);

namespace {
auto emit(const Json& value, Event event, void* context, std::size_t depth = 0) -> bool {
    if (depth > 512) {
        throw std::invalid_argument("Document nesting exceeds 512 levels");
    }
    if (value.is_null()) {
        return event(context, 0, nullptr, 0, 0, 0, 0);
    }
    if (value.is_boolean()) {
        return event(context, 1, nullptr, 0, value.get<bool>(), 0, 0);
    }
    if (value.is_number_unsigned()) {
        return event(context, 3, nullptr, 0, 0, value.get<std::uint64_t>(), 0);
    }
    if (value.is_number_integer()) {
        return event(context, 2, nullptr, 0, value.get<std::int64_t>(), 0, 0);
    }
    if (value.is_number_float()) {
        return event(context, 4, nullptr, 0, 0, 0, value.get<double>());
    }
    if (value.is_string()) {
        const auto& text = value.get_ref<const std::string&>();
        return event(context, 5, text.data(), text.size(), 0, 0, 0);
    }
    if (!event(context, value.is_array() ? 6 : 7, nullptr, 0, 0, 0, 0)) {
        return false;
    }
    for (const auto& [key, child] : value.items()) {
        if (value.is_object() && !event(context, 8, key.data(), key.size(), 0, 0, 0)) {
            return false;
        }
        if (!emit(child, event, context, depth + 1)) {
            return false;
        }
    }
    return event(context, 9, nullptr, 0, 0, 0, 0);
}
}

extern "C" auto cppe_data_parse(const char* text, std::size_t length, bool toml, Event event, void* context,
                                char* error, std::size_t capacity) noexcept -> bool {
    try {
        std::string input(text, length);
        if (toml) {
            std::ostringstream output;
            output << toml::json_formatter(toml::parse(input));
            input = output.str();
        }
        std::vector<std::set<std::string>> keys;
        const auto duplicate_check = [&](int depth, Json::parse_event_t kind, Json& parsed) -> bool {
            if (depth > 512) {
                throw std::invalid_argument("Document nesting exceeds 512 levels");
            }
            if (kind == Json::parse_event_t::object_start) {
                keys.emplace_back();
            }
            if (kind == Json::parse_event_t::key && !keys.back().insert(parsed.get<std::string>()).second) {
                throw std::invalid_argument("Duplicate JSON field: " + parsed.get<std::string>());
            }
            if (kind == Json::parse_event_t::object_end) {
                keys.pop_back();
            }
            return true;
        };
        return emit(Json::parse(input, duplicate_check), event, context);
    } catch (const std::exception& failure) {
        if (capacity) {
            const auto count = std::min(capacity - 1, std::strlen(failure.what()));
            std::memcpy(error, failure.what(), count);
            error[count] = '\0';
        }
        return false;
    } catch (...) {
        if (capacity) {
            error[0] = '\0';
        }
        return false;
    }
}

extern "C" auto cppe_junit_summary(const char* text, std::size_t length, std::uint64_t* counts,
                                   const char* required, char* error, std::size_t capacity) noexcept -> bool {
    try {
        pugi::xml_document document;
        const auto result = document.load_buffer(text, length);
        if (!result) {
            throw std::invalid_argument(std::string("Invalid JUnit XML: ") + result.description());
        }
        const auto root = document.document_element();
        if (std::string_view(root.name()) != "testsuite" || !root.attribute("tests") || root.next_sibling()) {
            throw std::invalid_argument("Expected a single CTest JUnit suite with a test count");
        }
        constexpr std::array names{"tests", "failures", "errors", "skipped", "disabled"};
        for (std::size_t index{}; index < names.size(); ++index) {
            counts[index] = 0;
            if (const auto attribute = root.attribute(names[index])) {
                const std::string_view value(attribute.value());
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), counts[index]);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
                    throw std::invalid_argument("Invalid JUnit count attribute");
                }
            }
        }
        // A complete XML document can still omit test cases or report a
        // successful summary over failures. Check each executed test as well.
        counts[names.size()] = 0;
        std::uint64_t cases{}, passes{};
        for (const auto test : root.children("testcase")) {
            ++cases;
            const std::string_view name = test.attribute("name").value();
            if (!name.empty() && std::string_view(test.attribute("status").value()) == "run" &&
                !test.child("skipped") && !test.child("failure") && !test.child("error")) {
                ++passes;
                if (required && name == required) {
                    ++counts[names.size()];
                }
            }
        }
        if (cases != counts[0]) {
            throw std::invalid_argument("JUnit test count does not match the recorded cases");
        }
        if (counts[1] == 0 && counts[2] == 0 &&
            (counts[3] > cases || counts[4] > cases - counts[3] || passes != cases - counts[3] - counts[4])) {
            throw std::invalid_argument("JUnit summary does not match the passing CTest cases");
        }
        return true;
    } catch (const std::exception& failure) {
        if (capacity) {
            const auto count = std::min(capacity - 1, std::strlen(failure.what()));
            std::memcpy(error, failure.what(), count);
            error[count] = '\0';
        }
        return false;
    } catch (...) {
        if (capacity) {
            error[0] = '\0';
        }
        return false;
    }
}
