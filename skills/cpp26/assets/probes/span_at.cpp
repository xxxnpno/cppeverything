import std;
auto main() -> int {
    const std::array values{4, 7};
    const std::span<const int> view{values};
    if (view.at(1) != 7) { return 1; }
    try {
        static_cast<void>(view.at(view.size()));
        return 2;
    } catch (const std::out_of_range&) {}
}
