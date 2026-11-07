struct counter {
    int value{};
    [[nodiscard]] constexpr auto read(this const counter& self) -> int { return self.value; }
};

static_assert(counter{42}.read() == 42);
auto main() -> int { if (counter{7}.read() != 7) { return 1; } }
