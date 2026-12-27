// Private to the library's tests: headers with a chosen salt and nonce prefix, for known answers. Using the same
// pair twice for real files would reveal their content, which is why no public header offers this.
#pragma once

#include "filelock/container.hpp"

namespace filelock::test_access {

struct Factory {
    static KeyedHeader withFixedRandomness(ByteView password, const HeaderFields& fields);
    /// Skips the key derivation, but not the check of the MAC.
    static KeyedHeader withKnownKeys(const RawHeader& raw, const ReadLimits& limits, const ContainerKeys& keys);
};

} // namespace filelock::test_access
