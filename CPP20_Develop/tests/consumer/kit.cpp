#include <kit/serialize_std.hpp>
#include <kit/sorted.hpp>
#include <kit/stream.hpp>
int main() { return kit::from_bytes<kit::sorted_set<int>>(kit::to_bytes(kit::sorted_set<int>(2, 1))).size() == 2 ? 0 : 1; }
