#include <kit/bits.hpp>
#include <kit/record.hpp>
int main() { return kit::sparse_record<int, char>('a').size() == 1 ? 0 : 1; }
