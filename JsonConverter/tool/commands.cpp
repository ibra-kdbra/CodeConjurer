#include "commands.hpp"

#include "standard_streams.hpp"

#include <jsonconverter/json.hpp>

#include <algorithm>
#include <string>
#include <utility>

namespace jsonconv {

namespace {

namespace json = jsonconverter;

// Where the text comes from: a file, or standard input for "-".
struct Source {
    std::string file;

    bool is_standard_input() const { return file == "-"; }
    std::string name() const { return is_standard_input() ? "<stdin>" : file; }
    std::string text() const { return is_standard_input() ? read_standard_input() : json::load_text(file); }
};

// An error together with the name of the text it was found in.
struct Failure {
    std::string source;
    json::Error error;
};

int status_for(json::ErrorCode code) {
    switch (code) {
        case json::ErrorCode::cannot_read:
        case json::ErrorCode::cannot_write: return file_failed;
        case json::ErrorCode::invalid_path: return wrong_use;
        default: return negative;
    }
}

int report(const Failure& failure) {
    const json::Error& error = failure.error;
    std::string line = json::printable(error.file().empty() ? failure.source : error.file()) + ":";
    if (error.position()) {
        line += std::to_string(error.position()->line) + ":" + std::to_string(error.position()->column) + ":";
    }
    if (error.path() && !error.path()->empty()) {
        line += " " + json::printable(*error.path(), 200) + ":";
    }
    print_message(line + " " + error.message());
    return status_for(error.code());
}

// Does something with the data of a source, and adds the name of the source to an error.
template <class Action>
auto with_name(const std::string& name, Action action) {
    try {
        return action();
    } catch (const json::Error& error) {
        throw Failure{name, error};
    }
}

json::Value read(const Source& source, const Arguments& arguments) {
    return with_name(source.name(), [&] { return json::read(source.text(), arguments.reading); });
}

json::Value read_as(Format format, const Source& source, const Arguments& arguments) {
    return with_name(source.name(), [&] {
        const std::string text = source.text();
        switch (format) {
            case Format::json: return json::read(text, arguments.reading);
            case Format::json_lines: return json::read_lines(text, arguments.reading);
            case Format::csv: break;
        }
        return json::read_csv(text, json::CsvOptions{arguments.numbers, arguments.reading.huge_integers});
    });
}

std::string write_as(Format format, const json::Value& value, const Arguments& arguments) {
    switch (format) {
        case Format::json: break;
        case Format::json_lines: return json::write_lines(value, arguments.writing);
        case Format::csv: return json::write_csv(value);
    }
    json::WriteOptions options = arguments.writing;
    options.final_line_break = true;
    return json::write(value, options);
}

int deliver(const std::string& text, const Source& source, const Arguments& arguments) {
    const std::string target = arguments.in_place ? source.file : arguments.output.value_or("-");
    with_name(target == "-" ? "<stdout>" : target, [&] {
        if (target == "-") {
            write_standard_output(text);
        } else {
            json::save_text(target, text);
        }
    });
    return success;
}

int check(const Arguments& arguments) {
    std::vector<std::string> files = arguments.operands;
    if (files.empty()) {
        files.emplace_back("-");
    }
    int status = success;
    for (const std::string& file : files) {
        try {
            read(Source{file}, arguments);
        } catch (const Failure& failure) {
            status = std::max(status, report(failure));
        }
    }
    return status;
}

int format(const Arguments& arguments, const Source& source, json::Layout layout) {
    json::WriteOptions options = arguments.writing;
    options.layout = layout;
    options.final_line_break = true;
    const json::Value document = read(source, arguments);
    return deliver(with_name(source.name(), [&] { return json::write(document, options); }), source, arguments);
}

int get(const Arguments& arguments, const Source& source) {
    const json::Value document = read(source, arguments);
    const std::string text = with_name(source.name(), [&] {
        const json::Value& value = document.at_path(arguments.operands[0]);
        return arguments.raw && value.is_string() ? value.as_string() + "\n" : write_as(Format::json, value, arguments);
    });
    return deliver(text, source, arguments);
}

int set(const Arguments& arguments, const Source& source) {
    const std::string& text = arguments.operands[1];
    json::Value value = with_name("VALUE", [&] {
        if (!arguments.value_is_text) {
            return json::read(text, arguments.reading);
        }
        json::write(text);  // refuses bytes that are not UTF-8 before the document is touched
        return json::Value(text);
    });
    json::Value document = read(source, arguments);
    const std::string result = with_name(source.name(), [&] {
        document.set_path(arguments.operands[0], std::move(value));
        return write_as(Format::json, document, arguments);
    });
    return deliver(result, source, arguments);
}

int remove(const Arguments& arguments, const Source& source) {
    json::Value document = read(source, arguments);
    const std::string result = with_name(source.name(), [&] {
        document.remove_path(arguments.operands[0]);
        return write_as(Format::json, document, arguments);
    });
    return deliver(result, source, arguments);
}

int convert(const Arguments& arguments, const Source& source) {
    const json::Value document = read_as(*arguments.from, source, arguments);
    return deliver(with_name(source.name(), [&] { return write_as(*arguments.to, document, arguments); }), source,
                   arguments);
}

int equal(const Arguments& arguments) {
    const json::Value left = read(Source{arguments.operands[0]}, arguments);
    const json::Value right = read(Source{arguments.operands[1]}, arguments);
    const std::optional<std::string> path = json::first_difference(left, right);
    if (!path) {
        return success;
    }
    with_name("<stdout>", [&] { write_standard_output(json::printable(*path) + "\n"); });
    return negative;
}

int dispatch(const Arguments& arguments) {
    // The place of FILE in "get POINTER [FILE]" and so on.
    const auto source_at = [&arguments](std::size_t place) {
        return Source{arguments.operands.size() > place ? arguments.operands[place] : "-"};
    };
    // A wrong POINTER is wrong use, whatever is in the file.
    const auto check_pointer = [&arguments] {
        const json::Value nothing;
        static_cast<void>(nothing.find_path(arguments.operands[0]));
    };

    const std::string& command = arguments.command;
    if (command == "check") {
        return check(arguments);
    }
    if (command == "format") {
        return format(arguments, source_at(0), arguments.writing.layout);
    }
    if (command == "compact") {
        return format(arguments, source_at(0), json::Layout::compact);
    }
    if (command == "convert") {
        return convert(arguments, source_at(0));
    }
    if (command == "equal") {
        return equal(arguments);
    }
    check_pointer();
    if (command == "get") {
        return get(arguments, source_at(1));
    }
    if (command == "set") {
        return set(arguments, source_at(2));
    }
    return remove(arguments, source_at(1));
}

}  // namespace

int run(const Arguments& arguments) {
    try {
        return dispatch(arguments);
    } catch (const Failure& failure) {
        return report(failure);
    } catch (const json::Error& error) {
        return report({"jsonconv", error});
    }
}

}  // namespace jsonconv
