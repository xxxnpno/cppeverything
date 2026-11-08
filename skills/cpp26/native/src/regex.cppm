export module cppe.regex;
import std;

extern "C" {
using cppe_regex_event = bool (*)(void*, std::size_t, std::size_t);
auto cppe_regex_scan(const char*, std::size_t, const char*, std::size_t, bool,
    cppe_regex_event, void*, char*, std::size_t) noexcept -> bool;
}

export namespace cppe {
struct TextMatch {
    std::size_t offset{};
    std::size_t count{};
    std::string text;
    [[nodiscard]] auto position() const noexcept -> std::size_t { return offset; }
    [[nodiscard]] auto length() const noexcept -> std::size_t { return count; }
    [[nodiscard]] auto str() const -> const std::string& { return text; }
};
auto regex_matches(std::string_view text, std::string_view pattern, bool full = false) -> std::vector<TextMatch> {
    struct State { std::vector<TextMatch> result; std::string_view source; std::exception_ptr error; } state{{}, text, {}};
    auto callback = [](void* opaque, std::size_t offset, std::size_t length) noexcept -> bool {
        auto& current = *static_cast<State*>(opaque);
        try { current.result.push_back({offset,length,std::string(current.source.substr(offset,length))}); return true; }
        catch (...) { current.error = std::current_exception(); return false; }
    };
    std::array<char,2048> error{};
    if (!cppe_regex_scan(text.data(),text.size(),pattern.data(),pattern.size(),full,callback,&state,error.data(),error.size())) {
        if (state.error) { std::rethrow_exception(state.error); }
        throw std::invalid_argument(error.data());
    }
    return std::move(state.result);
}
auto regex_full_match(std::string_view text, std::string_view pattern) -> bool { return !regex_matches(text,pattern,true).empty(); }
}
