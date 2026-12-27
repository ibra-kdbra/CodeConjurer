// Reader for `.ufsec` files. That format has a fixed salt and no authentication; there is deliberately no
// function that writes it.
#pragma once

#include "filelock/files.hpp"
#include "filelock/stream.hpp"

#include <array>
#include <cstdint>

namespace filelock {

inline constexpr std::size_t kLegacyPrefixSize = 16;
using LegacyPrefix = std::array<std::uint8_t, kLegacyPrefixSize>;

/// True if the length field in the first 16 bytes matches the size of the file. There is no other mark.
bool looksLegacy(const LegacyPrefix& start, std::uint64_t fileSize);

struct LegacyPassword {
    SecretBytes effective;  // may be empty
    bool shortened = false; // something that was typed does not count
};

/// Those files were protected by the first word of what was typed, without the white space around it.
LegacyPassword legacyPassword(ByteView typed);

class LegacyReader {
public:
    /// Reads and checks the first 16 bytes. Accepts regular files only, because the size is part of the check.
    explicit LegacyReader(InputFile& container);

    std::uint64_t contentSize() const { return contentSize_; }

    /// Decrypts into `content`, which must not be used before the function has returned: whether the password
    /// was right is known only at the end. The check finds accidents, not deliberate changes.
    void readContent(ByteView effectivePassword, ByteSink& content, const Progress& progress = {});

private:
    InputFile& container_;
    std::array<std::uint8_t, 16> counterBlock_{};
    std::uint64_t contentSize_ = 0;
};

} // namespace filelock
