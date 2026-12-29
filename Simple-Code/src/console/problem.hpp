// The list of problems, and what a problem gets when it is run.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "console/answer.hpp"
#include "console/input.hpp"
#include "core/steps.hpp"

namespace algo {

struct Call {
    std::string problem;
    Input& input;
    Answer& answer;
    Steps steps;
    std::map<std::string, std::string> options;

    bool has(const std::string& option) const { return options.count(option) != 0; }
    // The value of an option as a whole number.
    std::int64_t number(const std::string& option, Limits limits) const;

    // A line on standard error: "algo PROBLEM: text".
    void note(const std::string& text) const;
    // Says so if the work will take more than about ten seconds.
    void announceWork(double operations, double perSecond) const;
};

struct Option {
    std::string name;     // "--coins"
    std::string argument; // "LIST", or empty
    std::string text;
};

struct Problem {
    std::string name;
    std::string group;
    std::string summary;
    bool hasList; // the input has a number of elements that --no-count can switch off
    std::vector<Option> options;
    void (*run)(Call&);
};

// In the order of `algo list`.
const std::vector<Problem>& problems();
const Problem* findProblem(const std::string& name);

std::vector<Problem> textProblems();
std::vector<Problem> amountProblems();
std::vector<Problem> graphProblems();
std::vector<Problem> listProblems();
std::vector<Problem> searchProblems();

// The page docs/problems/NAME.md, built into the program.
const char* helpPage(const std::string& problem);
// The part of a page between ```KIND and ```.
std::string pageBlock(const std::string& problem, const std::string& kind);

} // namespace algo
