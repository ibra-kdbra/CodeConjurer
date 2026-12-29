// Shows how loud the instruments of an AdLib bank are.
#include <fstream>
#include <iostream>
#include <iterator>

#include <formats/banks.hpp>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream file(argv[1], std::ios::binary);
    const std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    fm::Report report;
    try {
        for (const fm::Instrument& instrument : fm::readBnk(data, report).instruments)
            if (instrument.used) std::cout << instrument.name << " is " << 0.75 * instrument.carrier.totalLevel << " dB below the maximum\n";
    } catch (const fm::FormatError& error) {
        std::cerr << argv[1] << ": " << error.what() << "\n";
        return 1;
    }
}
