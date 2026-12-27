#ifndef JSONCONVERTER_FORMATS_HPP
#define JSONCONVERTER_FORMATS_HPP

#include <jsonconverter/export.hpp>
#include <jsonconverter/read.hpp>
#include <jsonconverter/text_view.hpp>
#include <jsonconverter/value.hpp>
#include <jsonconverter/write.hpp>

#include <string>

namespace jsonconverter {

/// JSON Lines: one value on each line. The result is an array; empty lines are skipped. An Error
/// has the number of the line in the whole text.
JSONCONVERTER_API Value read_lines(TextView text, const ReadOptions& options = {});

/// The items of an array, one on each line, always in the compact layout. Of the options, those
/// for the layout and the final line break have no effect.
JSONCONVERTER_API std::string write_lines(const Value& array, const WriteOptions& options = {});

struct CsvOptions {
    /// Fields that are JSON numbers become numbers; without it every field is a string.
    bool numbers = false;
    /// What happens to integers beyond 64 bits if fields become numbers.
    HugeIntegers huge_integers = HugeIntegers::use_nearest_double;
};

/// CSV (RFC 4180) with the names in the first line. The result is an array of objects. Lines may
/// end with CR LF or LF; empty lines are skipped.
JSONCONVERTER_API Value read_csv(TextView text, const CsvOptions& options = {});

/// An array of objects as CSV with CR LF at the end of each line. The columns are the names in the
/// order in which they first appear. A missing member and null give an empty field; an array or an
/// object inside a member is an Error that names its path.
JSONCONVERTER_API std::string write_csv(const Value& table);

}  // namespace jsonconverter

#endif
