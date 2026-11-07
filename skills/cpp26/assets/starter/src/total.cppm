export module cppe_demo.total;
import std;

export namespace cppe_demo {
enum class total_error { invalid_number, overflow };

// Views borrow storage; neither function retains its input.
[[nodiscard]] auto parse_number(std::string_view text)
    -> std::expected<std::int64_t, total_error>;

// Reports overflow at the first overflowing prefix; does not reorder the inputs.
[[nodiscard]] auto checked_total(std::span<const std::int64_t> values)
    -> std::expected<std::int64_t, total_error>;
}
