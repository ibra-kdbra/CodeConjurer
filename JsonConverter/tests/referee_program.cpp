// The library's side of referee.py: answers each text on standard input with one line.

#include <jsonconverter/json.hpp>

#include <iostream>
#include <string>

int main() {
    std::ios::sync_with_stdio(false);
    jsonconverter::WriteOptions options;
    options.ascii_only = true;
    std::string length;
    while (std::getline(std::cin, length)) {
        std::string text(std::stoul(length), '\0');
        std::cin.read(text.data(), static_cast<std::streamsize>(text.size()));
        const jsonconverter::ReadResult result = jsonconverter::try_read(text);
        std::cout << (result ? "accepted " + jsonconverter::write(result.value(), options) : "refused") << '\n';
    }
    return std::cout.flush() ? 0 : 1;
}
