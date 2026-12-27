#include "base/budget.h"

#include "base/fault.h"

namespace jsteps {

std::string sizeToText(std::size_t bytes) {
    constexpr std::size_t kMiB = std::size_t{1} << 20;
    return bytes != 0 && bytes % kMiB == 0 ? std::to_string(bytes / kMiB) + " MiB" : std::to_string(bytes) + " bytes";
}

void Budget::usedUp() const {
    throw LimitReached("the program is too large, reading it needs more than " + sizeToText(limit_) + " of memory");
}

}  // namespace jsteps
