// Answer: the result of a problem and its details, printed as text or as JSON.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/steps.hpp"

namespace algo {

// Writes to standard output and notices when that fails.
void writeOut(const std::string& text);
void finishOut();

std::string jsonString(const std::string& text);

class Answer {
public:
    Answer(std::string problem, bool json, bool quiet) : problem_(std::move(problem)), json_(json), quiet_(quiet) {}

    bool json() const { return json_; }
    bool quiet() const { return quiet_; }

    // The first call gives the result, the first line. Later ones give details. A list becomes
    // one line; a list of lists becomes one line for each.
    template <typename T>
    void result(const T& value) {
        add("result", value, "");
    }
    template <typename T>
    void detail(const std::string& key, const T& value, const std::string& label = "") {
        if (!quiet_) add(key, value, label);
    }
    // A detail that only appears in JSON.
    template <typename T>
    void hidden(const std::string& key, const T& value) {
        if (json_) detail(key, value);
    }
    // One element in a line of its own.
    template <typename T>
    void column(const std::vector<T>& values) {
        if (json_) result(values);
        else
            for (const T& value : values) text_ += textOf(value) + '\n';
        if (!json_ && values.empty()) text_ += '\n';
    }
    // No solution: the word "none" and status 1.
    void none() {
        solved_ = false;
        if (json_) entries_ += ",\"result\":null";
        else text_ += "none\n";
    }

    // Several results at once, one line for each; missing ones are printed as `missing`.
    template <typename T>
    void many(const std::vector<std::optional<T>>& values, const std::string& missing) {
        if (json_) return result(values);
        for (const auto& value : values) text_ += (value ? toText(*value) : missing) + '\n';
        if (values.empty()) text_ += '\n';
    }
    void markUnsolved() { solved_ = false; }

    bool solved() const { return solved_; }
    void print() const;

private:
    static std::string textOf(const std::string& value) { return value; }
    template <typename T>
    static std::string textOf(const std::optional<T>& value) {
        return value ? toText(*value) : "-";
    }
    template <typename T>
    static std::string textOf(const std::vector<T>& list) {
        std::string line;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (i > 0) line += ' ';
            line += textOf(list[i]);
        }
        return line;
    }
    template <typename T>
    static std::string textOf(const T& value) {
        return toText(value);
    }

    static std::string jsonOf(const std::string& value) { return jsonString(value); }
    template <typename T>
    static std::string jsonOf(const std::optional<T>& value) {
        return value ? toText(*value) : "null";
    }
    template <typename T>
    static std::string jsonOf(const std::vector<T>& list) {
        std::string line = "[";
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (i > 0) line += ',';
            line += jsonOf(list[i]);
        }
        return line + ']';
    }
    template <typename T>
    static std::string jsonOf(const T& value) {
        return toText(value);
    }

    template <typename T>
    void add(const std::string& key, const T& value, const std::string& label) {
        if (json_) entries_ += "," + jsonString(key) + ":" + jsonOf(value);
        else text_ += label + textOf(value) + '\n';
    }
    template <typename T>
    void add(const std::string& key, const std::vector<std::vector<T>>& table, const std::string& label) {
        if (json_) {
            entries_ += "," + jsonString(key) + ":" + jsonOf(table);
            return;
        }
        text_ += label;
        for (const auto& row : table) text_ += textOf(row) + '\n';
        if (table.empty()) text_ += '\n';
    }

    std::string problem_;
    bool json_;
    bool quiet_;
    bool solved_ = true;
    std::string text_;
    std::string entries_;
};

} // namespace algo
