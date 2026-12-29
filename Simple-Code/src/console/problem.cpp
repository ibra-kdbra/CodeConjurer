#include "console/problem.hpp"

#include <cmath>
#include <cstdio>

#include "core/number.hpp"

namespace algo {

std::int64_t Call::number(const std::string& option, Limits limits) const {
    const std::string& text = options.at(option);
    std::int64_t value = 0;
    if (parseNumber(text, value) != NumberState::Good)
        throw InputError(option + " needs a whole number, not " + quoted(text));
    if (value < limits.smallest || value > limits.largest)
        throw InputError(option + " " + std::to_string(value) + " is outside of " + std::to_string(limits.smallest) +
                         " to " + std::to_string(limits.largest));
    return value;
}

void Call::note(const std::string& text) const {
    std::fprintf(stderr, "algo %s: %s\n", problem.c_str(), text.c_str());
}

void Call::announceWork(double operations, double perSecond) const {
    const double seconds = operations / perSecond;
    if (!(seconds > 10)) return;
    const auto say = [&](double count, const char* unit) {
        note("this will take about " + std::to_string(static_cast<long long>(std::ceil(count))) + " " + unit);
    };
    if (seconds < 120) say(seconds, "seconds");
    else if (seconds < 7200) say(seconds / 60, "minutes");
    else if (seconds < 172800) say(seconds / 3600, "hours");
    else if (seconds < 3e7) say(seconds / 86400, "days");
    else note("this will take longer than a year");
}

const std::vector<Problem>& problems() {
    static const std::vector<Problem> all = [] {
        std::vector<Problem> list;
        for (const auto& group : {textProblems(), amountProblems(), graphProblems(), listProblems(), searchProblems()})
            list.insert(list.end(), group.begin(), group.end());
        return list;
    }();
    return all;
}

const Problem* findProblem(const std::string& name) {
    for (const Problem& problem : problems())
        if (problem.name == name) return &problem;
    return nullptr;
}

std::string pageBlock(const std::string& problem, const std::string& kind) {
    const char* page = helpPage(problem);
    if (page == nullptr) return "";
    const std::string text = page;
    const std::string begin = "```" + kind + "\n";
    const std::size_t from = text.find(begin);
    if (from == std::string::npos) return "";
    const std::size_t first = from + begin.size();
    return text.substr(first, text.find("```", first) - first);
}

} // namespace algo
