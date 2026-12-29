// A limit for the memory of the whole program.
//
// The console program replaces the global operator new with one that counts. When the limit
// would be exceeded, it throws std::bad_alloc, and main() ends with a message and status 3,
// before the system gets into trouble.
#pragma once

#include <cstdint>

namespace algo {

void setMemoryLimit(std::uint64_t bytes);
std::uint64_t memoryLimit();
std::uint64_t memoryLeft();

} // namespace algo
