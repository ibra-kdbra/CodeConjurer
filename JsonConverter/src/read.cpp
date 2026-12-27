#include <jsonconverter/read.hpp>

#include "limits.hpp"
#include "parser.hpp"
#include "position.hpp"

#include <istream>
#include <new>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <utility>

namespace jsonconverter {

namespace {

std::string content_of(std::istream& stream, std::size_t max_bytes) {
    if (!stream.good() || stream.rdbuf() == nullptr) {
        throw Error({ErrorCode::cannot_read, "the stream cannot be read"});
    }
    std::string text;
    char buffer[16384];
    for (;;) {
        std::streamsize count = 0;
        try {
            count = stream.rdbuf()->sgetn(buffer, sizeof buffer);
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& failure) {
            throw Error({ErrorCode::cannot_read, "the stream cannot be read: " + printable(failure.what())});
        }
        if (count <= 0) {
            return text;
        }
        text.append(buffer, static_cast<std::size_t>(count));
        check_size(text.size(), max_bytes);
    }
}

}  // namespace

void check_size(std::size_t bytes, std::size_t max_bytes) {
    if (bytes > max_bytes) {
        throw Error({ErrorCode::input_too_large, "more than " + std::to_string(max_bytes) + " bytes"});
    }
}

const Value& ReadResult::value() const& {
    if (!ok()) {
        throw Error(std::get<Error>(content_));
    }
    return std::get<Value>(content_);
}

Value& ReadResult::value() & { return const_cast<Value&>(std::as_const(*this).value()); }
Value ReadResult::value() && { return std::move(value()); }

const Error& ReadResult::error() const {
    if (ok()) {
        throw std::logic_error("ReadResult::error() without an error");
    }
    return std::get<Error>(content_);
}

Value read(TextView text, const ReadOptions& options) {
    const std::string_view view = text.view();
    check_size(view.size(), options.max_bytes);
    const bool has_mark = view.substr(0, byte_order_mark.size()) == byte_order_mark;
    return Parser(view, has_mark ? byte_order_mark.size() : 0, options).run();
}

Value read(std::istream& stream, const ReadOptions& options) {
    const std::string text = content_of(stream, options.max_bytes);
    return read(text, options);
}

ReadResult try_read(TextView text, const ReadOptions& options) {
    try {
        return read(text, options);
    } catch (const Error& error) {
        return error;
    }
}

ReadResult try_read(std::istream& stream, const ReadOptions& options) {
    try {
        return read(stream, options);
    } catch (const Error& error) {
        return error;
    }
}

}  // namespace jsonconverter
