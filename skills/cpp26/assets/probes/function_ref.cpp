import std;
auto apply(std::span<const int> values, std::function_ref<int(int)> transform) -> std::vector<int> {
    std::vector<int> result;
    result.reserve(values.size());
    for (const auto value : values) { result.push_back(transform(value)); }
    return result;
}
auto main() -> int {
    int calls{};
    auto transform = [&calls](int value) -> int { ++calls; return value + 2; };
    const std::array values{1, 2, 3};
    const auto result = apply(values, transform);
    if (calls != 3 || result != std::vector{3, 4, 5}) { return 1; }
}
