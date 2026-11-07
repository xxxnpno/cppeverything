import std;
auto main() -> int {
    auto result = std::this_thread::sync_wait(std::execution::just(42));
    return result && std::get<0>(*result) == 42 ? 0 : 1;
}
