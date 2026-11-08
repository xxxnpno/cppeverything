export module candidate.selection;
import std;

export namespace candidate {
struct record {
    std::int64_t value;
    std::size_t id;
    constexpr record(std::int64_t payload, std::size_t identifier) noexcept : value(payload), id(identifier) {}
    record(const record&) = delete("Records have identity; borrow instead of copying");
    auto operator=(const record&) -> record& = delete("Records have identity; borrow instead of copying");
    record(record&&) noexcept = default;
    auto operator=(record&&) noexcept -> record& = default;
};

[[nodiscard]] auto select_best(std::span<const record> records,
                               std::function_ref<std::int64_t(const record&)> rank)
    -> std::optional<const record&>;
}
