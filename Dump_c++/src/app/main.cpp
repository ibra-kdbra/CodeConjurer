// abidump: shows names, virtual tables and classes of compiled C++ files. This file only connects the command line,
// the files and the terminal with the core library.

#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <new>
#include <set>
#include <sstream>

#include "../core/archive.h"
#include "../core/comparison.h"
#include "../core/errors.h"
#include "../core/report.h"
#include "../core/text.h"
#include "command_line.h"
#include "files.h"

namespace {

using namespace abidump;

enum Status { success = 0, nothing_found = 1, failure = 2, bad_file = 3 };
constexpr const char* version = "1.0.0";

void say(const std::string& path, const std::string& text) {
    std::cerr << "abidump: ";
    if (!path.empty()) std::cerr << printable(path) << ": ";
    std::cerr << printable(text) << '\n';
}

/// The message has been written; only the exit status is left to do.
struct Reported {
    int status;
};

[[noreturn]] void stop(const std::string& path, const std::string& text, int status) {
    say(path, text);
    throw Reported{status};
}

std::string shown_path(const std::string& path) { return path == "-" ? "standard input" : path; }

/// A file of its own or a member of an archive.
struct Item {
    std::string title;
    ByteView bytes;
};

struct Input {
    std::vector<unsigned char> bytes;
    std::vector<Item> items;
    bool is_archive = false;
};

Input open_input(const std::string& path) {
    const std::string title = shown_path(path);
    Input input;
    try {
        input.bytes = read_input(path);
        const ByteView view(input.bytes.data(), input.bytes.size());
        input.is_archive = is_archive(view);
        if (!input.is_archive) {
            input.items.push_back({title, view});
            return input;
        }
        for (const ArchiveMember& member : read_archive(view)) input.items.push_back({title + "(" + member.name + ")", member.bytes});
        if (input.items.empty()) throw DamagedFile("the archive has no members");
    } catch (const InputError& error) {
        stop(title, error.what(), failure);
    } catch (const std::runtime_error& error) {  // DamagedFile and UnsupportedFile
        stop(title, error.what(), bad_file);
    }
    return input;
}

ReportResult report(const CommandLine& line, const ElfFile& file, const NameOptions& names, const ReportTarget& target) {
    switch (line.command) {
        case CommandLine::Command::symbols: return report_symbols(file, line.symbols, names, target);
        case CommandLine::Command::vtables: return report_tables(file, line.tables, names, target);
        default: return report_classes(file, line.classes, names, target);
    }
}

int show_file(const CommandLine& line, const NameOptions& names, ReportTarget target) {
    const Input input = open_input(line.file);
    bool found = false, damaged = false;
    std::set<std::string> reasons;
    if (target.json != nullptr) {
        target.json->key("files");
        target.json->begin_array();
    }
    for (const Item& item : input.items) {
        target.title = item.title;
        target.heading = input.is_archive ? printable(item.title) + ":" : "";
        try {
            const ElfFile file(item.bytes);
            const ReportResult result = report(line, file, names, target);
            for (const std::string& note : result.notes) say(item.title, note);
            if (!result.reason.empty()) reasons.insert(result.reason);
            found = found || result.found;
            damaged = damaged || result.damaged;
        } catch (const std::runtime_error& error) {  // DamagedFile and UnsupportedFile; other members may be fine
            damaged = true;
            say(item.title, error.what());
            if (target.json != nullptr) {
                target.json->begin_object();
                target.json->member("file", item.title);
                target.json->member("error", error.what());
                target.json->end_object();
            }
        }
    }
    if (target.json != nullptr) target.json->end_array();
    // In an archive it is normal that most members have nothing to show.
    if (!found) {
        for (const std::string& reason : reasons) say(shown_path(line.file), reason);
    }
    return damaged ? bad_file : found ? success : nothing_found;
}

LibrarySurface read_surface(const std::string& path, bool readable) {
    const Input input = open_input(path);
    LibrarySurface surface;
    for (const Item& item : input.items) {
        const std::size_t old_notes = surface.notes.size();
        try {
            surface.add(ElfFile(item.bytes), readable);
        } catch (const std::runtime_error& error) {
            stop(item.title, error.what(), bad_file);  // half a library would look like a list of removed functions
        }
        for (std::size_t i = old_notes; i < surface.notes.size(); ++i) say(item.title, surface.notes[i]);
    }
    return surface;
}

int show_differences(const CommandLine& line, const NameOptions& names, const ReportTarget& target) {
    const LibrarySurface before = read_surface(line.file, names.readable), after = read_surface(line.new_file, names.readable);
    const std::string old_title = shown_path(line.file), new_title = shown_path(line.new_file);
    if (before.machine != after.machine) {
        stop("", "the files cannot be compared: " + old_title + " is for " + before.machine + ", " + new_title + " for " + after.machine, failure);
    }
    if (target.json != nullptr) target.json->key("comparison");
    const ReportResult result = report_differences(before, after, old_title, new_title, line.compare, names, target);
    for (const std::string& note : result.notes) say("", note);
    if (!result.reason.empty()) say("", result.reason);
    return before.damaged || after.damaged ? bad_file : result.found ? nothing_found : success;
}

int run(const std::vector<std::string>& arguments, std::ostream& out) {
    const CommandLine line = parse_command_line(arguments);
    if (line.command == CommandLine::Command::help) {
        out << help_text();
        return success;
    }
    if (line.command == CommandLine::Command::version) {
        out << "abidump " << version << '\n';
        return success;
    }

    NamePattern filter;
    NameOptions names;
    names.readable = !line.no_demangle;
    if (line.filter) {
        const auto syntax = line.plain_text ? NamePattern::Syntax::plain_text : NamePattern::Syntax::regular_expression;
        try {
            filter = NamePattern(*line.filter, syntax, line.ignore_case);
        } catch (const PatternError& error) {
            throw UsageError("the filter is not a valid regular expression: " + std::string(error.what()) + "; -F takes it as plain text");
        }
        names.filter = &filter;
    }

    ReportTarget target;
    std::stringstream document;  // a document is only written when it is complete
    JsonWriter json(document);
    target.text = &out;
    if (line.json) {
        static const char* const names_of_commands[] = {"help", "version", "symbols", "vtables", "classes", "diff"};
        target.json = &json;
        json.begin_object();
        json.member("program", "abidump");
        json.member("version", version);
        json.member("command", names_of_commands[static_cast<int>(line.command)]);
    }
    const int status = line.command == CommandLine::Command::diff ? show_differences(line, names, target) : show_file(line, names, target);
    if (line.json) {
        json.end_object();
        out << document.rdbuf();
    }
    return status;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(SIGPIPE)
    std::signal(SIGPIPE, SIG_IGN);  // a reader that has seen enough is reported by the failed write instead
#endif
    OutputBuffer buffer(stdout);
    std::ostream out(&buffer);
    int status = failure;
    try {
        status = run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc), out);
    } catch (const Reported& reported) {
        return reported.status;
    } catch (const UsageError& error) {
        say("", error.what());
        std::cerr << "Try 'abidump --help'.\n";
        return failure;
    } catch (const std::bad_alloc&) {
        say("", "there is not enough memory for this file");
        return failure;
    } catch (const std::exception& error) {
        say("", error.what());
        return failure;
    }
    if (!buffer.finish()) {
        if (buffer.error() == EPIPE) return status;  // `abidump ... | head` has what it wanted
        say("", "the output cannot be written: " + std::string(std::strerror(buffer.error())));
        return failure;
    }
    return status;
}
