constexpr auto positive(int value) -> int {
    if (value < 0) { throw value; }
    return value;
}

constexpr auto recover() -> int {
    try { return positive(-7); }
    catch (int value) { return -value; }
}

static_assert(recover() == 7);
auto main() -> int { if (recover() != 7) { return 1; } }
