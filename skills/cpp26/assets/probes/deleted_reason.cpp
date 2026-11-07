struct token {
    token() = default;
    token(const token&) = delete("tokens represent unique capabilities");
    auto operator=(const token&) -> token& = delete("tokens cannot be duplicated");
};

auto main() -> int { [[maybe_unused]] token value; }
