import std;

// Reflection, expansion statements and static storage for reflected enumerators.
template <typename Enum> requires std::is_enum_v<Enum>
constexpr auto enum_name(Enum value) -> std::string_view {
    template for (constexpr auto item :
                  std::define_static_array(std::meta::enumerators_of(^^Enum))) {
        if (value == [:item:]) {
            return std::meta::identifier_of(item);
        }
    }
    return "<unknown>";
}

enum class job_state { ready, working, done };
static_assert(enum_name(job_state::working) == "working");
static_assert(enum_name(static_cast<job_state>(999)) == "<unknown>");

auto main() -> int {
    return enum_name(job_state::ready) == "ready" &&
           enum_name(job_state::done) == "done" ? 0 : 1;
}
