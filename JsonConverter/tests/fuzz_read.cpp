// A libFuzzer target. The first byte chooses the options, the rest is the text.

#include <jsonconverter/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace json = jsonconverter;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const unsigned choice = data[0];
    const std::string_view text(reinterpret_cast<const char*>(data) + 1, size - 1);
    json::ReadOptions reading;
    reading.allow_comments = (choice & 1U) != 0;
    reading.allow_trailing_commas = (choice & 2U) != 0;
    reading.replace_lone_surrogates = (choice & 4U) != 0;
    reading.repeated_names = (choice & 8U) != 0 ? json::RepeatedNames::use_first : json::RepeatedNames::use_last;
    json::WriteOptions writing;
    writing.layout = (choice & 16U) != 0 ? json::Layout::spaces : json::Layout::compact;
    writing.one_line_width = (choice & 32U) != 0 ? 30 : 0;
    writing.ascii_only = (choice & 64U) != 0;

    if (const json::ReadResult result = json::try_read(text, reading)) {
        // What was read can be written, and reads as the same value again.
        const json::ReadResult again = json::try_read(json::write(result.value(), writing));
        if (!again || again.value() != result.value()) {
            std::abort();
        }
    } else if (result.error().position()->offset > text.size()) {
        std::abort();
    }
    try {
        json::CsvOptions options;
        options.numbers = (choice & 128U) != 0;
        const json::Value table = json::read_csv(text, options);
        if (!table.empty() && json::read_csv(json::write_csv(table), options) != table) {
            std::abort();
        }
    } catch (const json::Error&) {
    }
    return 0;
}
