import std;

int main() {
    std::inplace_vector<int, 2> pending;
    pending.push_back(7);
    pending.push_back(9);
    // Bounded storage needs explicit capacity-failure behavior.
    if (pending.try_push_back(11)) { return 1; }
    if (pending.size() != 2 || pending[0] != 7 || pending[1] != 9) { return 2; }
    pending.pop_back();
    if (auto inserted = pending.try_push_back(13); !inserted || *inserted != 13) { return 3; }
    return 0;
}
