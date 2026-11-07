template <typename... T>
constexpr auto first(T... values) { return values...[0]; }
static_assert(first(42, 1.0) == 42);
int main() { return first(0, 1); }
