#include "filelock/failure.hpp"

#include <system_error>

namespace filelock {

std::string errorText(int error) { return std::generic_category().message(error); }

void throwSystem(const std::string& what, int error)
{
    throw Failure(Reason::System, what + ": " + errorText(error));
}

} // namespace filelock
