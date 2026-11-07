import std;

auto main() -> int {
    std::hive<int> values{1, 2, 3};
    auto retained = values.begin();
    const auto saved = *retained;
    values.insert(4);
    if (*retained != saved || values.size() != 4) { return 1; }
}
