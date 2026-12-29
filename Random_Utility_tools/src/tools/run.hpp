// What all commands have in common: help, messages, and the way from the input to the outputs.
#pragma once

#include <string>
#include <vector>

#include "model/report.hpp"
#include "tools/command_line.hpp"
#include "tools/files.hpp"

namespace fm {

struct Description {
    std::vector<std::string> usage; // without the name of the command
    std::string text;
    std::vector<Option> options; // without the common ones
    std::string example;         // without the name of the command
    std::size_t leastOperands = 1;
    std::size_t mostOperands = 1;
};

class Run {
public:
    Run(const std::string& name, const Description& description, const std::vector<std::string>& arguments, Streams& streams);

    const std::string& name() const { return name_; }
    const CommandLine& line() const { return line_; }
    // --help or --version was given and has been answered.
    bool isAnswered() const { return answered_; }
    // An operand, or `otherwise` if it is not there.
    std::string operand(std::size_t index, const std::string& otherwise = "") const;

    Report& report() { return report_; }
    // A line for -v.
    void summarize(const std::string& text) { summary_ = text; }
    // Prints the messages, then writes the files. Returns the exit status.
    int finish(const std::string& input, const Outputs& outputs);
    // Calls `convert` and puts the name of the input in front of a FormatError.
    template <typename Function>
    static auto about(const std::string& input, Function convert) {
        try {
            return convert();
        } catch (const FormatError& error) {
            throw FileError((input == "-" ? std::string("standard input") : input) + ": " + error.what());
        }
    }

protected:
    Streams& streams() { return streams_; }

private:
    std::string name_;
    Streams& streams_;
    CommandLine line_;
    bool answered_ = false;
    Report report_;
    std::string summary_;
};

using Tool = int (*)(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);

// Each of these is one command or a pair of commands that differ in the kind of the bank.
int bankToMusic(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);
int bankToOpl(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);
int bankToSbi(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);
int tableToList(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);
int dumpOpn(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);
int makeDemo(const std::string& name, const std::vector<std::string>& arguments, Streams& streams);

} // namespace fm
