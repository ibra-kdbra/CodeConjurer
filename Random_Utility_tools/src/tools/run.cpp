#include "tools/run.hpp"

#include <algorithm>
#include <new>
#include <ostream>
#include <utility>

#include "tools/tools.hpp"

#ifndef FM_VERSION
#define FM_VERSION "unknown"
#endif

namespace fm {
namespace {

std::vector<Option> withCommonOptions(std::vector<Option> options) {
    const std::vector<Option> common = {
        {"strict", 0, "", "write nothing if there is a warning (exit status 3)"},
        {"no-clobber", 0, "", "do not replace existing files"},
        {"quiet", 'q', "", "no warnings"},
        {"verbose", 'v', "", "show a summary"},
        {"help", 'h', "", "show this text"},
        {"version", 0, "", "show the version"},
    };
    options.insert(options.end(), common.begin(), common.end());
    return options;
}

std::string helpText(const std::string& name, const Description& description) {
    std::string text;
    for (const std::string& usage : description.usage) text += (text.empty() ? "Usage: " : "       ") + name + " " + usage + "\n";
    return text + "\n" + description.text + "\n\nOptions:\n" + describe(withCommonOptions(description.options)) + "\nExample:\n  " + name + " " +
           description.example + "\n";
}

} // namespace

Run::Run(const std::string& name, const Description& description, const std::vector<std::string>& arguments, Streams& streams)
    : name_(name), streams_(streams), line_(withCommonOptions(description.options), arguments) {
    if (line_.has("help") || line_.has("version")) {
        answered_ = true;
        Outputs answer;
        answer.add("-", line_.has("help") ? helpText(name, description) : name + " " + FM_VERSION + "\n");
        answer.write(streams_);
        return;
    }
    const std::size_t count = line_.operands().size();
    if (count < description.leastOperands) throw UsageError(count == 0 ? "the name of the input is missing" : "an argument is missing");
    if (count > description.mostOperands) throw UsageError("\"" + line_.operands()[description.mostOperands] + "\" is one argument too many");
}

std::string Run::operand(std::size_t index, const std::string& otherwise) const {
    return index < line_.operands().size() ? line_.operands()[index] : otherwise;
}

int Run::finish(const std::string& input, const Outputs& outputs) {
    const std::vector<std::string> warnings = report_.warnings();
    if (!line_.has("quiet")) {
        for (const std::string& hint : report_.hints()) streams_.err << name_ << ": " << hint << "\n";
        for (const std::string& warning : warnings) streams_.err << name_ << ": " << warning << "\n";
    }
    if (line_.has("strict") && !warnings.empty()) {
        streams_.err << name_ << ": nothing is written because of --strict\n";
        return 3;
    }
    outputs.check(input, line_.has("no-clobber"));
    outputs.write(streams_);
    if (line_.has("verbose") && !summary_.empty()) streams_.err << name_ << ": " << summary_ << "\n";
    return 0;
}

namespace {

const std::vector<std::pair<std::string, Tool>>& tools() {
    static const std::vector<std::pair<std::string, Tool>> all = {
        {"bnk2mml", bankToMusic}, {"ibk2mml", bankToMusic},    {"bnk2opl", bankToOpl}, {"ibk2opl", bankToOpl}, {"bnk2sbi", bankToSbi},
        {"ibk2sbi", bankToSbi},   {"csvtowjini", tableToList}, {"opndumper", dumpOpn}, {"fmdemo", makeDemo},
    };
    return all;
}

} // namespace

const std::vector<std::string>& toolNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> result;
        for (const auto& tool : tools()) result.push_back(tool.first);
        return result;
    }();
    return names;
}

int runTool(const std::string& name, const std::vector<std::string>& arguments, Streams streams) {
    const auto message = [&](const std::string& text) { streams.err << name << ": " << text << "\n"; };
    try {
        const auto tool = std::find_if(tools().begin(), tools().end(), [&](const auto& one) { return one.first == name; });
        if (tool == tools().end()) throw UsageError("there is no such command");
        return tool->second(name, arguments, streams);
    } catch (const UsageError& error) {
        message(error.what());
        message("\"" + name + " --help\" shows the usage");
        return 2;
    } catch (const std::bad_alloc&) {
        message("not enough memory");
    } catch (const std::exception& error) {
        message(error.what());
    }
    return 1;
}

} // namespace fm
