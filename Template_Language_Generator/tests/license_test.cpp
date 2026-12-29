#include "core/license.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <sstream>

#include "core/embedded.hpp"

using namespace cgen;

namespace {

// SHA-256 as described in FIPS 180-4.
std::string sha256(std::string_view text) {
    // The constants are the first 32 bits of the fractional parts of the square and cube roots
    // of the first primes; they are calculated here with integers.
    std::array<std::uint32_t, 64> k{};
    std::array<std::uint32_t, 8> h{};
    int found = 0;
    for (std::uint32_t n = 2; found < 64; ++n) {
        bool prime = true;
        for (std::uint32_t d = 2; d * d <= n; ++d) {
            prime = prime && n % d != 0;
        }
        if (!prime) {
            continue;
        }
        const auto root = [&](int power, int bits) {  // floor(root(n) * 2^32), taken bit by bit
            unsigned __int128 low = 0;
            for (int bit = bits; bit >= 0; --bit) {
                const unsigned __int128 candidate = low | (static_cast<unsigned __int128>(1) << bit);
                // candidate^power <= n * 2^(32 * power), compared in long steps without overflow
                unsigned __int128 value = candidate * candidate;
                if (power == 3) {
                    const unsigned __int128 limit = static_cast<unsigned __int128>(n) << 96U;
                    if (value <= limit / candidate) {
                        low = candidate;
                    }
                } else if (value <= static_cast<unsigned __int128>(n) << 64U) {
                    low = candidate;
                }
            }
            return static_cast<std::uint32_t>(low);
        };
        if (found < 8) {
            h[static_cast<std::size_t>(found)] = root(2, 37);
        }
        k[static_cast<std::size_t>(found++)] = root(3, 35);
    }

    std::string data(text);
    data += '\x80';
    while (data.size() % 64 != 56) {
        data += '\0';
    }
    const std::uint64_t bits = static_cast<std::uint64_t>(text.size()) * 8;
    for (int shift = 56; shift >= 0; shift -= 8) {
        data += static_cast<char>(bits >> shift);
    }
    const auto rotate = [](std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (std::size_t block = 0; block < data.size(); block += 64) {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 64; ++i) {
            if (i < 16) {
                for (std::size_t j = 0; j < 4; ++j) {
                    w[i] = (w[i] << 8) | static_cast<unsigned char>(data[block + 4 * i + j]);
                }
            } else {
                const std::uint32_t a = w[i - 15];
                const std::uint32_t b = w[i - 2];
                w[i] = w[i - 16] + (rotate(a, 7) ^ rotate(a, 18) ^ (a >> 3)) + w[i - 7] +
                       (rotate(b, 17) ^ rotate(b, 19) ^ (b >> 10));
            }
        }
        std::array<std::uint32_t, 8> v = h;
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t t1 = v[7] + (rotate(v[4], 6) ^ rotate(v[4], 11) ^ rotate(v[4], 25)) +
                                     ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const std::uint32_t t2 = (rotate(v[0], 2) ^ rotate(v[0], 13) ^ rotate(v[0], 22)) +
                                     ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v = {t1 + t2, v[0], v[1], v[2], v[3] + t1, v[4], v[5], v[6]};
        }
        for (std::size_t i = 0; i < 8; ++i) {
            h[i] += v[i];
        }
    }
    std::string result;
    for (const std::uint32_t word : h) {
        char part[9];
        std::snprintf(part, sizeof part, "%08x", static_cast<unsigned>(word));
        result += part;
    }
    return result;
}

std::map<std::string, std::string> embedded() {
    std::map<std::string, std::string> result;
    for (const EmbeddedFile& file : embedded_licenses()) {
        result[std::string(file.path)] = std::string(file.content);
    }
    return result;
}

}  // namespace

TEST(License, Sha256OfTheTest) {
    EXPECT_EQ(sha256("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(sha256(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(License, TextsAreThoseOfTheList) {
    const auto files = embedded();
    std::istringstream list(files.at("SOURCES.txt"));
    std::size_t checked = 0;
    for (std::string line; std::getline(list, line);) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        std::istringstream fields(line);
        std::string sum;
        std::string name;
        std::string address;
        fields >> sum >> name >> address;
        ASSERT_EQ(files.count(name), 1U) << name;
        EXPECT_EQ(sha256(files.at(name)), sum) << name;
        EXPECT_EQ(address.rfind("https://", 0), 0U) << name;
        ++checked;
    }
    EXPECT_EQ(checked, files.size() - 1);  // every text is in the list
}

TEST(License, Identifiers) {
    std::vector<std::string> ids;
    for (const License& license : all_licenses()) {
        ids.emplace_back(license.id);
    }
    EXPECT_EQ(ids, (std::vector<std::string>{"Unlicense", "CC0-1.0", "MIT", "ISC", "0BSD", "BSD-1-Clause", "BSD-2-Clause",
                                             "BSD-3-Clause", "Apache-2.0", "MPL-2.0", "LGPL-3.0-only", "LGPL-3.0-or-later",
                                             "GPL-2.0-only", "GPL-2.0-or-later", "GPL-3.0-only", "GPL-3.0-or-later",
                                             "AGPL-3.0-only", "AGPL-3.0-or-later", "none"}));
    EXPECT_EQ(find_license("apache-2.0")->id, "Apache-2.0");
    EXPECT_EQ(find_license("NONE")->id, "none");
    EXPECT_EQ(find_license("GPL-3.0"), nullptr);
    EXPECT_EQ(find_license(""), nullptr);
}

TEST(License, HolderAndYear) {
    const std::map<std::string, std::string> lines = {
        {"MIT", "Copyright (c) 2031 José & Co\n"},
        {"ISC", "Copyright 2031 José & Co\n"},
        {"0BSD", "Copyright (C) 2031 by José & Co\n"},
        {"BSD-1-Clause", "Copyright (c) 2031 José & Co. All rights reserved.\n"},
        {"BSD-2-Clause", "Copyright (c) 2031 José & Co\n"},
        {"BSD-3-Clause", "Copyright (c) 2031 José & Co.\n"},
    };
    for (const License& license : all_licenses()) {
        const std::string text = license_text(license, "2031", "José & Co");
        const auto line = lines.find(std::string(license.id));
        EXPECT_EQ(license.text_names_holder(), line != lines.end()) << license.id;
        if (line == lines.end()) {
            EXPECT_EQ(text.find("2031"), std::string::npos) << license.id;
            continue;
        }
        EXPECT_NE(text.find(line->second), std::string::npos) << text.substr(0, 200);
        for (const char* placeholder : {"[", "<", ">", "YEAR", "AUTHOR EMAIL", "yyyy"}) {
            EXPECT_EQ(text.find(placeholder), std::string::npos) << license.id << " " << placeholder;
        }
    }
}

TEST(License, NoSecondFullStop) {
    const std::string text = license_text(*find_license("BSD-3-Clause"), "2031", "Example Inc.");
    EXPECT_NE(text.find("2031 Example Inc.\n"), std::string::npos) << text.substr(0, 100);
}

// The beginning and the end of the texts that have no place for a holder.
TEST(License, TextsAreComplete) {
    const auto ends_with = [](const std::string& text, const std::string& end) {
        return text.size() > end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
    };
    const auto text = [](const char* id) { return license_text(*find_license(id), "2031", ""); };
    EXPECT_NE(text("Apache-2.0").find("END OF TERMS AND CONDITIONS"), std::string::npos);
    EXPECT_TRUE(ends_with(text("Apache-2.0"), "limitations under the License."));
    EXPECT_NE(text("GPL-2.0-only").find("How to Apply These Terms to Your New Programs"), std::string::npos);
    EXPECT_TRUE(ends_with(text("GPL-2.0-only"), "Public License instead of this License."));
    EXPECT_NE(text("GPL-3.0-or-later").find("How to Apply These Terms to Your New Programs"), std::string::npos);
    EXPECT_TRUE(ends_with(text("GPL-3.0-or-later"), "<https://www.gnu.org/licenses/why-not-lgpl.html>."));
    EXPECT_NE(text("AGPL-3.0-only").find("GNU AFFERO GENERAL PUBLIC LICENSE"), std::string::npos);
    EXPECT_TRUE(ends_with(text("AGPL-3.0-only"), "<https://www.gnu.org/licenses/>."));
    EXPECT_TRUE(ends_with(text("LGPL-3.0-only"), "Library."));
    EXPECT_EQ(text("none"), "");
}

TEST(License, LgplComesWithTheGpl) {
    for (const License& license : all_licenses()) {
        const bool lgpl = license.id.substr(0, 4) == "LGPL";
        EXPECT_EQ(license_extra_text(license), lgpl ? license_text(*find_license("GPL-3.0-only"), "", "") : "");
    }
}
