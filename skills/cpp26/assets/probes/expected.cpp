import std;
int main() { std::expected<int, int> x{42}; return x.value_or(0) == 42 ? 0 : 1; }
