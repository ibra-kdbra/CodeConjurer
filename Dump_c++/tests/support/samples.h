// The files that the build made from the sources in tests/samples with the compilers of this machine.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace abidump::test {

struct Sample {
    std::string source;    ///< `fleet`, without the ending
    std::string compiler;  ///< `gcc` or `clang`
    std::string kind;      ///< `object`, `shared`, `pie`, `fixed`, ...
    std::string path;
};

/// All samples that match; an empty text matches everything.
std::vector<Sample> samples(const std::string& source, const std::string& compiler = "", const std::string& kind = "");

/// The path of one sample. Empty if it could not be made here; `why_missing` then tells the reason.
std::string sample_path(const std::string& source, const std::string& compiler, const std::string& kind);
std::string why_missing(const std::string& source, const std::string& compiler, const std::string& kind);

}  // namespace abidump::test

/// Declares `const std::string variable` with the path of a sample or skips the test.
#define GET_SAMPLE(variable, source, compiler, kind)                                          \
    const std::string variable = ::abidump::test::sample_path(source, compiler, kind);        \
    if (variable.empty()) GTEST_SKIP() << ::abidump::test::why_missing(source, compiler, kind)
