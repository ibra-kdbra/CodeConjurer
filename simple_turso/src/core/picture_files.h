// The readers behind read_picture.
#pragma once

#include <string>
#include <string_view>

#include "lanthorn/picture.h"

namespace lanthorn {

Picture read_png(std::string_view file, const std::string& name);
Picture read_dds(std::string_view file, const std::string& name);
Picture read_ktx(std::string_view file, const std::string& name);

}  // namespace lanthorn
