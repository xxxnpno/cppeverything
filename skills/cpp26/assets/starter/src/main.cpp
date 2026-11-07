import std;
import cppe_demo.total;

int main(int argc, char* argv[]) {
    std::vector<std::int64_t> values;
    values.reserve(static_cast<std::size_t>(argc - 1));
    for (int index = 1; index < argc; ++index) {
        auto value = cppe_demo::parse_number(argv[index]);
        if (!value) {
            std::cerr << std::format("invalid or out-of-range integer: {}\n", argv[index]);
            return 2;
        }
        values.push_back(*value);
    }
    auto total = cppe_demo::checked_total(values);
    if (!total) {
        std::cerr << "sum exceeds the signed 64-bit range\n";
        return 2;
    }
    std::println("total={}", *total);
}
