export module cppe.data;
import std;
export import cppe.format;

// Only POD values cross the separately compiled parser boundary.
extern "C" {
using cppe_data_event = bool (*)(void*, int, const char*, std::size_t, std::int64_t, std::uint64_t, double);
auto cppe_data_parse(const char*, std::size_t, bool, cppe_data_event, void*, char*, std::size_t) noexcept
    -> bool;
auto cppe_junit_summary(const char*, std::size_t, std::uint64_t*, const char*, char*, std::size_t) noexcept
    -> bool;
}

export namespace cppe {
namespace detail {
// Caller supplies a nonempty suffix. Invalid replacement consumes one byte.
auto next_scalar(std::string_view text, std::size_t& index, bool replace_invalid) -> char32_t {
    const auto first = static_cast<unsigned char>(text[index]);
    if (first < 128) {
        ++index;
        return first;
    }
    const std::size_t count = first < 0xc2    ? 0
                              : first <= 0xdf ? 2
                              : first <= 0xef ? 3
                              : first <= 0xf4 ? 4
                                              : 0;
    char32_t scalar = first & (count == 2 ? 0x1fU : count == 3 ? 0xfU : 7U);
    bool valid = count && count <= text.size() - index;
    for (std::size_t byte = 1; valid && byte < count; ++byte) {
        const auto next = static_cast<unsigned char>(text[index + byte]);
        if ((next & 0xc0U) != 0x80U) {
            valid = false;
            break;
        }
        scalar = (scalar << 6) | (next & 0x3fU);
    }
    valid = valid && scalar <= 0x10ffffU && !(scalar >= 0xd800U && scalar <= 0xdfffU) &&
            (count < 2 || scalar >= (count == 2   ? 0x80U
                                     : count == 3 ? 0x800U
                                                  : 0x10000U));
    if (!valid) {
        if (!replace_invalid) {
            throw std::invalid_argument("Expected valid UTF-8");
        }
        ++index;
        return U'\ufffd';
    }
    index += count;
    return scalar;
}
}
auto validate_utf8(std::string_view text) -> void {
    // ASCII is already valid. A constant-size memcpy allows unaligned input
    // and never reads past the view, even at the end of a mapped page.
    for (std::size_t index{}; index < text.size();) {
        std::uint64_t group;
        if (text.size() - index >= sizeof(group)) {
            std::memcpy(&group, text.data() + index, sizeof(group));
            if ((group & 0x8080808080808080ULL) == 0) {
                index += sizeof(group);
                continue;
            }
        }
        detail::next_scalar(text, index, false);
    }
}
auto utf8_decode(std::string_view text, bool replace_invalid = false) -> std::u32string {
    std::u32string result;
    for (std::size_t index{}; index < text.size();) {
        result += detail::next_scalar(text, index, replace_invalid);
    }
    return result;
}
auto utf8_encode(std::u32string_view text) -> std::string {
    std::string result;
    for (const char32_t scalar : text) {
        if (scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff)) {
            throw std::invalid_argument("Invalid Unicode scalar");
        }
        if (scalar <= 0x7f) {
            result += static_cast<char>(scalar);
        } else if (scalar <= 0x7ff) {
            result += static_cast<char>(0xc0U | (scalar >> 6));
            result += static_cast<char>(0x80U | (scalar & 0x3fU));
        } else if (scalar <= 0xffff && !(scalar >= 0xd800 && scalar <= 0xdfff)) {
            result += static_cast<char>(0xe0U | (scalar >> 12));
            result += static_cast<char>(0x80U | ((scalar >> 6) & 0x3fU));
            result += static_cast<char>(0x80U | (scalar & 0x3fU));
        } else if (scalar <= 0x10ffff) {
            result += static_cast<char>(0xf0U | (scalar >> 18));
            result += static_cast<char>(0x80U | ((scalar >> 12) & 0x3fU));
            result += static_cast<char>(0x80U | ((scalar >> 6) & 0x3fU));
            result += static_cast<char>(0x80U | (scalar & 0x3fU));
        } else {
            throw std::invalid_argument("Invalid Unicode scalar");
        }
    }
    return result;
}
class Json {
public:
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>;
    using Value =
        std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double, std::string, Array, Object>;

private:
    Value value_ = nullptr;
    template <class Element> auto access(this auto& self) -> auto& {
        if (auto* result = std::get_if<Element>(&self.value_)) {
            return *result;
        }
        throw std::invalid_argument("JSON value has an unexpected type");
    }

public:
    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool value) : value_(value) {}
    template <std::signed_integral Integer> Json(Integer value) : value_(static_cast<std::int64_t>(value)) {}
    template <std::unsigned_integral Integer>
    Json(Integer value) : value_(static_cast<std::uint64_t>(value)) {}
    Json(double value) : value_(value) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument("Non-finite JSON number");
        }
    }
    Json(const char* value) : value_(std::string(value)) {}
    Json(std::string value) : value_(std::move(value)) {}
    Json(std::string_view value) : value_(std::string(value)) {}
    Json(Array value) : value_(std::move(value)) {}
    Json(Object value) : value_(std::move(value)) {}
    Json(const std::vector<std::string>& values) : value_(Array{}) {
        for (const auto& value : values) {
            push_back(value);
        }
    }
    Json(std::initializer_list<std::pair<std::string, Json>> fields) : value_(Object(fields)) {}
    [[nodiscard]] static auto array(Array values = {}) -> Json { return Json(std::move(values)); }
    [[nodiscard]] static auto object() -> Json { return Json(Object{}); }
    [[nodiscard]] auto is_null() const noexcept -> bool {
        return std::holds_alternative<std::nullptr_t>(value_);
    }
    [[nodiscard]] auto is_boolean() const noexcept -> bool { return std::holds_alternative<bool>(value_); }
    [[nodiscard]] auto is_string() const noexcept -> bool {
        return std::holds_alternative<std::string>(value_);
    }
    [[nodiscard]] auto is_array() const noexcept -> bool { return std::holds_alternative<Array>(value_); }
    [[nodiscard]] auto is_object() const noexcept -> bool { return std::holds_alternative<Object>(value_); }
    [[nodiscard]] auto is_number_integer() const noexcept -> bool {
        return value_.index() == 2 || value_.index() == 3;
    }
    [[nodiscard]] auto is_number() const noexcept -> bool {
        return is_number_integer() || value_.index() == 4;
    }
    [[nodiscard]] auto as_array() const -> const Array& { return access<Array>(); }
    [[nodiscard]] auto as_array() -> Array& { return access<Array>(); }
    [[nodiscard]] auto items() const -> const Object& { return access<Object>(); }
    [[nodiscard]] auto items() -> Object& { return access<Object>(); }
    [[nodiscard]] auto find(std::string_view key) const -> std::optional<const Json&> {
        if (!is_object()) {
            return std::nullopt;
        }
        for (const auto& [name, value] : items()) {
            if (name == key) {
                return value;
            }
        }
        return std::nullopt;
    }
    [[nodiscard]] auto contains(std::string_view key) const -> bool { return find(key).has_value(); }
    [[nodiscard]] auto at(std::string_view key) const -> const Json& {
        if (const auto result = find(key)) {
            return *result;
        }
        throw std::invalid_argument("Missing JSON field: " + std::string(key));
    }
    auto operator[](std::string_view key) -> Json& {
        if (is_null()) {
            value_ = Object{};
        }
        for (auto& [name, value] : items()) {
            if (name == key) {
                return value;
            }
        }
        items().emplace_back(std::string(key), Json{});
        return items().back().second;
    }
    auto operator[](std::size_t index) -> Json& { return as_array().at(index); }
    auto operator[](std::size_t index) const -> const Json& { return as_array().at(index); }
    auto push_back(Json value) -> void { as_array().push_back(std::move(value)); }
    auto erase(std::string_view key) -> void {
        std::erase_if(items(), [&](const auto& field) -> bool { return field.first == key; });
    }
    [[nodiscard]] auto size() const -> std::size_t {
        if (is_array()) {
            return as_array().size();
        }
        if (is_object()) {
            return items().size();
        }
        if (is_string()) {
            return access<std::string>().size();
        }
        return 0;
    }
    [[nodiscard]] auto empty() const -> bool { return size() == 0; }
    template <class Result> [[nodiscard]] auto get() const -> Result {
        if constexpr (std::same_as<Result, std::string>) {
            return access<std::string>();
        } else if constexpr (std::same_as<Result, bool>) {
            return access<bool>();
        } else if constexpr (std::same_as<Result, std::vector<std::string>>) {
            std::vector<std::string> result;
            for (const auto& value : as_array()) {
                result.push_back(value.get<std::string>());
            }
            return result;
        } else if constexpr (std::integral<Result>) {
            if (const auto* signed_value = std::get_if<std::int64_t>(&value_)) {
                if (std::in_range<Result>(*signed_value)) {
                    return static_cast<Result>(*signed_value);
                }
            } else if (const auto* unsigned_value = std::get_if<std::uint64_t>(&value_)) {
                if (std::in_range<Result>(*unsigned_value)) {
                    return static_cast<Result>(*unsigned_value);
                }
            }
            throw std::invalid_argument("JSON integer is outside the requested domain");
        } else if constexpr (std::floating_point<Result>) {
            if (const auto* number = std::get_if<std::int64_t>(&value_)) {
                return static_cast<Result>(*number);
            }
            if (const auto* number = std::get_if<std::uint64_t>(&value_)) {
                return static_cast<Result>(*number);
            }
            if (const auto* number = std::get_if<double>(&value_)) {
                return static_cast<Result>(*number);
            }
            throw std::invalid_argument("Expected a JSON number");
        } else {
            static_assert(sizeof(Result) == 0, "Unsupported JSON conversion");
        }
    }
    template <class Result> [[nodiscard]] auto value(std::string_view key, Result fallback) const -> Result {
        const auto found = find(key);
        return found ? found->get<Result>() : std::move(fallback);
    }
    [[nodiscard]] auto value(std::string_view key, const char* fallback) const -> std::string {
        return value(key, std::string(fallback));
    }
    [[nodiscard]] auto value(std::string_view key, Json fallback) const -> Json {
        const auto found = find(key);
        return found ? *found : std::move(fallback);
    }
    [[nodiscard]] auto operator==(const Json& other) const -> bool {
        if (is_number() && other.is_number()) {
            return get<long double>() == other.get<long double>();
        }
        if (is_object() && other.is_object()) {
            if (size() != other.size()) {
                return false;
            }
            for (const auto& [key, value] : items()) {
                const auto found = other.find(key);
                if (!found || value != *found) {
                    return false;
                }
            }
            return true;
        }
        return value_ == other.value_;
    }
    [[nodiscard]] auto dump(int indent = -1) const -> std::string {
        std::string result;
        const auto quote = [&](std::string_view text) -> void {
            validate_utf8(text);
            result += '"';
            for (const char character : text) {
                const auto byte = static_cast<unsigned char>(character);
                switch (character) {
                case '"':
                    result += "\\\"";
                    break;
                case '\\':
                    result += "\\\\";
                    break;
                case '\b':
                    result += "\\b";
                    break;
                case '\f':
                    result += "\\f";
                    break;
                case '\n':
                    result += "\\n";
                    break;
                case '\r':
                    result += "\\r";
                    break;
                case '\t':
                    result += "\\t";
                    break;
                default:
                    if (byte < 32) {
                        result += "\\u" + hex(byte, 4);
                    } else {
                        result += character;
                    }
                }
            }
            result += '"';
        };
        const auto newline = [&](std::size_t depth) -> void {
            if (indent >= 0) {
                result += '\n';
                result.append(depth * static_cast<std::size_t>(indent), ' ');
            }
        };
        const auto encode = [&](this auto&& self, const Json& item, std::size_t depth) -> void {
            if (item.is_null()) {
                result += "null";
            } else if (item.is_boolean()) {
                result += item.get<bool>() ? "true" : "false";
            } else if (item.is_string()) {
                quote(item.get<std::string>());
            } else if (item.is_number()) {
                if (const auto* number = std::get_if<std::int64_t>(&item.value_)) {
                    result += decimal(*number);
                } else if (const auto* number = std::get_if<std::uint64_t>(&item.value_)) {
                    result += decimal(*number);
                } else {
                    result += decimal(item.access<double>());
                }
            } else {
                const bool object = item.is_object();
                result += object ? '{' : '[';
                for (std::size_t index{}; index < item.size(); ++index) {
                    if (index) {
                        result += ',';
                    }
                    newline(depth + 1);
                    if (object) {
                        quote(item.items()[index].first);
                        result += indent >= 0 ? ": " : ":";
                    }
                    self(object ? item.items()[index].second : item[index], depth + 1);
                }
                if (!item.empty()) {
                    newline(depth);
                }
                result += object ? '}' : ']';
            }
        };
        encode(*this, 0);
        return result;
    }
};

auto parse_document(std::string_view text, bool toml) -> Json {
    struct Builder {
        Json root;
        std::vector<Json*> stack;
        std::string key;
        std::string error;
    } builder;
    auto event = [](void* opaque, int kind, const char* data, std::size_t length, std::int64_t integer,
                    std::uint64_t positive, double number) noexcept -> bool {
        auto& state = *static_cast<Builder*>(opaque);
        try {
            if (kind == 8) {
                state.key.assign(data, length);
                return true;
            }
            if (kind == 9) {
                state.stack.pop_back();
                return true;
            }
            Json value;
            switch (kind) {
            case 0:
                break;
            case 1:
                value = integer != 0;
                break;
            case 2:
                value = integer;
                break;
            case 3:
                value = positive;
                break;
            case 4:
                value = number;
                break;
            case 5:
                value = std::string(data, length);
                break;
            case 6:
                value = Json::array();
                break;
            case 7:
                value = Json::object();
                break;
            default:
                throw std::invalid_argument("Invalid parser event");
            }
            Json* target = &state.root;
            if (!state.stack.empty()) {
                auto& parent = *state.stack.back();
                if (parent.is_array()) {
                    parent.push_back(std::move(value));
                    target = &parent.as_array().back();
                } else {
                    if (parent.contains(state.key)) {
                        throw std::invalid_argument("Duplicate JSON field: " + state.key);
                    }
                    parent[state.key] = std::move(value);
                    target = &parent[state.key];
                }
            } else {
                state.root = std::move(value);
            }
            if (kind == 6 || kind == 7) {
                if (state.stack.size() >= 512) {
                    throw std::invalid_argument("Document nesting exceeds 512 levels");
                }
                state.stack.push_back(target);
            }
            return true;
        } catch (const std::exception& error) {
            state.error = error.what();
            return false;
        } catch (...) {
            return false;
        }
    };
    std::array<char, 2048> error{};
    if (!cppe_data_parse(text.data(), text.size(), toml, event, &builder, error.data(), error.size())) {
        throw std::invalid_argument(builder.error.empty() ? error.data() : builder.error);
    }
    return std::move(builder.root);
}
auto parse_json(std::string_view text) -> Json {
    return parse_document(text, false);
}
auto parse_toml(std::string_view text) -> Json {
    return parse_document(text, true);
}
auto junit_summary(std::string_view text, const char* required = nullptr) -> Json {
    std::array<std::uint64_t, 6> counts{};
    std::array<char, 2048> error{};
    if (!cppe_junit_summary(text.data(), text.size(), counts.data(), required, error.data(), error.size())) {
        throw std::invalid_argument(error.data());
    }
    Json result{{"tests", counts[0]},
                {"failures", counts[1]},
                {"errors", counts[2]},
                {"skipped", counts[3]},
                {"disabled", counts[4]}};
    if (required) {
        result["required_test"] = required;
        result["required_passes"] = counts[5];
    }
    return result;
}
}
