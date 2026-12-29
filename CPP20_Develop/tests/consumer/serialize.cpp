#include <kit/serialize.hpp>
#include <kit/serialize_std.hpp>
int main() { return kit::from_bytes<int>(kit::to_bytes(0)); }
