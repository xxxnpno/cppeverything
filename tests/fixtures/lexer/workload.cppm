export module cppe.workload;
import std;
import hotpath.total;

export namespace workload {
struct Token {
    std::string_view text;
    std::size_t offset;
};
auto before_lex(std::string_view code) -> std::vector<Token>;
inline constexpr auto baseline = &before_lex;
inline constexpr auto candidate = &hotpath::new_lex;

struct expected_tokens {
    std::vector<Token> expected;
    template <class Element> auto operator==(const std::vector<Element>& actual) const -> bool {
        if (expected.size() != actual.size()) {
            return false;
        }
        for (std::size_t index{}; index < expected.size(); ++index) {
            const auto& wanted = expected[index];
            std::string_view view;
            if constexpr (std::same_as<Element, Token>) {
                view = actual[index].text;
                if (actual[index].offset != wanted.offset) {
                    return false;
                }
            } else {
                view = actual[index];
            }
            if (view.data() != wanted.text.data() || view.size() != wanted.text.size()) {
                return false;
            }
        }
        return true;
    }
};
struct sample {
    sample() = default;
    sample(sample&&) noexcept = default;
    auto operator=(sample&&) noexcept -> sample& = default;
    sample(const sample&) = delete("Input and expected views borrow this sample's storage");
    auto operator=(const sample&) -> sample& = delete("Views borrow this sample's storage");

    std::string id;
    std::size_t calls{};
    std::vector<char> storage;
    std::string_view input;
    expected_tokens expected;
};

auto parse(std::string_view line) -> std::optional<sample> {
    std::istringstream stream{std::string(line)};
    sample s;
    std::size_t length{}, tokens{};
    std::string hex;
    if (!(stream >> s.id >> s.calls >> length >> hex >> tokens) || length > 1000000 || s.calls > 1000000 ||
        tokens > length || (length ? hex.size() != length * 2 : hex != "-")) {
        return {};
    }
    s.storage.resize(length + 1);
    for (std::size_t i{}; i < length; ++i) {
        const auto begin = hex.data() + i * 2;
        unsigned value{};
        const auto [end, error] = std::from_chars(begin, begin + 2, value, 16);
        if (end != begin + 2 || error != std::errc{}) {
            return {};
        }
        s.storage[i] = static_cast<char>(value);
    }
    s.input = std::string_view(s.storage.data(), length);
    for (std::size_t i{}; i < tokens; ++i) {
        std::size_t offset{}, count{};
        if (!(stream >> offset >> count) || offset > length || !count || count > length - offset) {
            return {};
        }
        s.expected.expected.push_back({s.input.substr(offset, count), offset});
    }
    stream >> std::ws;
    if (!stream.eof()) {
        return {};
    }
    return s;
}
}
