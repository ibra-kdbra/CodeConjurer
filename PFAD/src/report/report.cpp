#include "report/report.h"

#include "values/text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <map>

namespace calltrace {

namespace {

const char* const gap = "   ";

std::string signalName(int number) {
    const char* name = sigabbrev_np(number);
    return name ? std::string("SIG") + name : "signal " + std::to_string(number);
}

class TextReport : public Report {
public:
    TextReport(Output& output, TextStyle style) : output_(output), style_(style) {}

    void severalThreads() override { several_ = true; }

    void call(const CallEvent& event) override {
        std::string line = start(event.origin, event.depth);
        const auto& functions = *event.functions;
        for (std::size_t i = 0; i < functions.size(); ++i) {
            if (i > 0) line += " | ";
            line += colored("1", harmless(functions[i]->name));
        }
        line += '(';
        bool first = true;
        for (const ShownArgument& argument : event.arguments) {
            if (!first) line += ", ";
            first = false;
            const std::string& head = style_.types ? argument.declaration : argument.name;
            if (!head.empty()) line += harmless(head) + " = ";
            line += colored("36", toText(argument.value));
        }
        if (event.variadic) line += first ? "..." : ", ...";
        line += ')';
        line += gap;
        line += colored("2", harmless(locationOf(*functions.front())));
        if (style_.addresses) line += gap + hexAddress(event.address);
        output_.write(line + "\n");
    }

    void returned(const ReturnEvent& event) override {
        if (!event.value && !event.wasLeft) return;
        std::string line = start(event.origin, event.depth) + "= ";
        line += event.wasLeft ? "(left by an exception or longjmp)" : colored("36", toText(*event.value));
        output_.write(line + "\n");
    }

    void signal(const SignalEvent& event) override {
        std::string line = start(event.origin, 0) + "ended by signal " + std::to_string(event.number) + ", " +
                           signalName(event.number);
        if (const char* text = sigdescr_np(event.number)) line += std::string(" (") + text + ")";
        if (event.address) line += " at address " + hexAddress(*event.address);
        output_.write(colored("31", line) + "\n");
    }

private:
    std::string start(const Origin& origin, int depth) const {
        // Deep recursion must not make the lines endless.
        constexpr int deepest = 200;
        std::string line;
        if (several_) line = "[" + std::to_string(origin.thread) + "] ";
        line.append(static_cast<std::size_t>(std::min(depth, deepest)) * 2, ' ');
        if (depth > deepest) line += "(" + std::to_string(depth) + ") ";
        return line;
    }

    std::string colored(const char* code, const std::string& text) const {
        if (!style_.color) return text;
        return std::string("\x1b[") + code + "m" + text + "\x1b[0m";
    }

    Output& output_;
    TextStyle style_;
    bool several_ = false;
};

class JsonReport : public Report {
public:
    JsonReport(Output& output, bool addresses) : output_(output), addresses_(addresses) {}

    void call(const CallEvent& event) override {
        std::string line = start("call", event.origin) + ",\"depth\":" + std::to_string(event.depth);
        const auto& functions = *event.functions;
        line += describe(*functions.front());
        if (functions.size() > 1) {
            line += ",\"also\":[";
            for (std::size_t i = 1; i < functions.size(); ++i)
                line += (i > 1 ? "," : "") + jsonString(functions[i]->name);
            line += "]";
        }
        if (addresses_) line += ",\"address\":\"" + hexAddress(event.address) + "\"";
        line += ",\"args\":[";
        for (std::size_t i = 0; i < event.arguments.size(); ++i) {
            const ShownArgument& argument = event.arguments[i];
            if (i > 0) line += ',';
            line += "{\"name\":" + jsonString(argument.name) + ",\"type\":" + jsonString(argument.type) +
                    ",\"value\":" + toJson(argument.value) + "}";
        }
        line += "]";
        if (event.variadic) line += ",\"variadic\":true";
        output_.write(line + "}\n");
    }

    void returned(const ReturnEvent& event) override {
        std::string line = start("return", event.origin) + ",\"depth\":" + std::to_string(event.depth) +
                           describe(*event.function);
        if (event.wasLeft) {
            line += ",\"left\":true";
        } else {
            line += ",\"type\":" + jsonString(event.type);
            if (event.value) line += ",\"value\":" + toJson(*event.value);
        }
        output_.write(line + "}\n");
    }

    void signal(const SignalEvent& event) override {
        std::string line = start("signal", event.origin) + ",\"signal\":" + jsonString(signalName(event.number)) +
                           ",\"number\":" + std::to_string(event.number);
        if (event.address) line += ",\"address\":\"" + hexAddress(*event.address) + "\"";
        if (event.dumpedCore) line += ",\"core\":true";
        output_.write(line + "}\n");
    }

    void exit(const ExitEvent& event) override {
        output_.write(start("exit", event.origin) + ",\"status\":" + std::to_string(event.status) + "}\n");
    }

private:
    static std::string start(const char* kind, const Origin& origin) {
        return std::string("{\"event\":\"") + kind + "\",\"pid\":" + std::to_string(origin.process) +
               ",\"tid\":" + std::to_string(origin.thread);
    }

    static std::string describe(const Function& function) {
        return ",\"function\":" + jsonString(function.name) + ",\"file\":" + jsonString(function.file) +
               ",\"line\":" + std::to_string(function.line);
    }

    Output& output_;
    bool addresses_;
};

class CountReport : public Report {
public:
    CountReport(Output& output, bool json, bool time) : output_(output), json_(json), time_(time) {}

    bool wantsValues() const override { return false; }

    void call(const CallEvent& event) override {
        for (const Function* function : *event.functions) ++entryOf(*function).calls;
    }

    void returned(const ReturnEvent& event) override {
        if (event.time) entryOf(*event.function).time += *event.time;
    }

    void signal(const SignalEvent&) override {}

    void finish() override {
        // Variants of a constructor are one function of the source.
        std::map<std::pair<std::string, std::string>, Entry> table;
        for (const auto& [function, entry] : entries_) {
            Entry& sum = table[{function->name, locationOf(*function)}];
            sum.calls += entry.calls;
            sum.time += entry.time;
            sum.function = function;
        }
        std::vector<std::pair<std::pair<std::string, std::string>, Entry>> rows(table.begin(), table.end());
        std::stable_sort(rows.begin(), rows.end(),
                         [](const auto& a, const auto& b) { return a.second.calls > b.second.calls; });
        if (json_) {
            for (const auto& [key, entry] : rows) {
                std::string line = "{\"event\":\"count\",\"function\":" + jsonString(key.first) +
                                   ",\"file\":" + jsonString(entry.function->file) +
                                   ",\"line\":" + std::to_string(entry.function->line) +
                                   ",\"calls\":" + std::to_string(entry.calls);
                if (time_) line += ",\"seconds\":" + seconds(entry);
                output_.write(line + "}\n");
            }
            return;
        }
        std::size_t width = std::strlen("function");
        for (const auto& row : rows) width = std::max(width, harmless(row.first.first).size());
        width = std::min<std::size_t>(width, 60) + 4;
        const auto padded = [&](std::string text) {
            text.append(text.size() < width ? width - text.size() : 1, ' ');
            return text;
        };
        std::string text = "   calls" + std::string(time_ ? "     seconds" : "") + "  " + padded("function") + "file\n";
        for (const auto& [key, entry] : rows) {
            char number[32];
            std::snprintf(number, sizeof number, "%8llu", static_cast<unsigned long long>(entry.calls));
            text += number;
            if (time_) {
                std::snprintf(number, sizeof number, "%12s", seconds(entry).c_str());
                text += number;
            }
            text += "  " + padded(harmless(key.first)) + harmless(key.second) + "\n";
        }
        output_.write(text);
    }

private:
    struct Entry {
        std::uint64_t calls = 0;
        std::chrono::nanoseconds time{0};
        const Function* function = nullptr;
    };

    Entry& entryOf(const Function& function) { return entries_[&function]; }

    static std::string seconds(const Entry& entry) {
        char text[32];
        std::snprintf(text, sizeof text, "%.6f", std::chrono::duration<double>(entry.time).count());
        return text;
    }

    Output& output_;
    bool json_;
    bool time_;
    std::map<const Function*, Entry> entries_;
};

}  // namespace

std::unique_ptr<Report> makeTextReport(Output& output, TextStyle style) {
    return std::make_unique<TextReport>(output, style);
}

std::unique_ptr<Report> makeJsonReport(Output& output, bool addresses) {
    return std::make_unique<JsonReport>(output, addresses);
}

std::unique_ptr<Report> makeCountReport(Output& output, bool json, bool time) {
    return std::make_unique<CountReport>(output, json, time);
}

std::string locationOf(const Function& function) { return function.file + ":" + std::to_string(function.line); }

}  // namespace calltrace
