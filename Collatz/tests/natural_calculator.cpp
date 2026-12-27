// Reads one operation per line from standard input and prints the result, so that a script can compare the arithmetic
// with that of another implementation. Numbers are decimal.

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

#include "hailstone/natural.hpp"

using hailstone::Natural;

int main() {
    std::ios::sync_with_stdio(false);
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream words(line);
        std::string operation;
        std::string first;
        std::string second;
        words >> operation >> first >> second;
        try {
            const Natural a = Natural::from_decimal(first);
            const Natural b = Natural::from_decimal(second.empty() ? "0" : second);
            const std::uint64_t word = b.to_u64().value_or(0);
            if (operation == "add") {
                std::cout << (a + b).to_decimal();
            } else if (operation == "sub") {
                std::cout << (a - b).to_decimal();
            } else if (operation == "mul") {
                std::cout << (a * b).to_decimal();
            } else if (operation == "mulword") {
                std::cout << Natural(a).multiply_by(word).to_decimal();
            } else if (operation == "divword") {
                Natural quotient = a;
                const std::uint64_t remainder = quotient.divide_by(word);
                std::cout << quotient.to_decimal() << ' ' << remainder;
            } else if (operation == "shl") {
                std::cout << (a << word).to_decimal();
            } else if (operation == "shr") {
                std::cout << (a >> word).to_decimal();
            } else if (operation == "cmp") {
                std::cout << a.compare(b);
            } else if (operation == "pow") {
                std::cout << Natural::power(a, word).to_decimal();
            } else if (operation == "facts") {
                std::cout << a.to_hex() << ' ' << a.bit_length() << ' ' << a.decimal_length() << ' ' << a.is_even();
            } else if (operation == "hex") {
                std::cout << Natural::from_hex(a.to_hex()).to_decimal();
            } else {
                std::cout << "unknown operation";
            }
        } catch (const hailstone::Error& error) {
            std::cout << "error " << static_cast<int>(error.kind());
        }
        std::cout << '\n';
    }
    return 0;
}
