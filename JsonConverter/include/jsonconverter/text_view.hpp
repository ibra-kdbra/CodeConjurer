#ifndef JSONCONVERTER_TEXT_VIEW_HPP
#define JSONCONVERTER_TEXT_VIEW_HPP

#include <jsonconverter/export.hpp>

#include <string>
#include <string_view>

namespace jsonconverter {

/// Parameter type for texts, names and paths. It accepts a literal, a std::string and a
/// std::string_view, and turns a null pointer into an Error (ErrorCode::null_pointer), where
/// std::string_view alone would read from address zero.
class JSONCONVERTER_API TextView {
public:
    TextView(const char* text);
    TextView(const std::string& text) noexcept : view_(text) {}
    TextView(std::string_view text) noexcept : view_(text) {}

    std::string_view view() const noexcept { return view_; }

private:
    std::string_view view_;
};

}  // namespace jsonconverter

#endif
