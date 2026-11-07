import std;
union storage { std::string value; };
static_assert(std::is_trivially_default_constructible_v<storage>);
static_assert(std::is_trivially_destructible_v<storage>);
int main() { [[maybe_unused]] storage value; return 0; }
