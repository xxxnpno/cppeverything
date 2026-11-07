import std;

auto main() -> int {
    auto value = 7;
    std::optional<int&> reference{value};
    *reference = 42;
    if (value != 42) { return 1; }
    reference.reset();
    if (reference || value != 42) { return 2; }
}
