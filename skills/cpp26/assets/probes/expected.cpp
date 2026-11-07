import std;
auto main() -> int { std::expected<int, int> x{42}; return x.value_or(0) == 42 ? 0 : 1; }
