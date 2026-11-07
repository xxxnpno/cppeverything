import std;
auto main() -> int {
    std::inplace_stop_source source;
    int calls{};
    const auto token = source.get_token();
    std::inplace_stop_callback callback{token, [&calls]() noexcept { ++calls; }};
    if (!source.request_stop() || calls != 1 || !token.stop_requested()) { return 1; }
    std::inplace_stop_callback late{token, [&calls]() noexcept { ++calls; }};
    if (calls != 2 || source.request_stop() || calls != 2) { return 2; }
}
