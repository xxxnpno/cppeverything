import std;

// Reflection, expansion statements and static storage for reflected enumerators.
template <typename E> requires std::is_enum_v<E>
constexpr auto enum_name(E value) -> std::string_view {
    template for (constexpr auto item :
                  std::define_static_array(std::meta::enumerators_of(^^E))) {
        if (value == [:item:]) {
            return std::meta::identifier_of(item);
        }
    }
    return "<unknown>";
}

enum class job_state { ready, working, done };
static_assert(enum_name(job_state::working) == "working");
static_assert(enum_name(static_cast<job_state>(999)) == "<unknown>");

int main() {
    return enum_name(job_state::ready) == "ready" &&
           enum_name(job_state::done) == "done" ? 0 : 1;
}
