#include "command.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <algorithm>
#include <fstream>
#include <istream>
#include <iterator>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace patterns::command {

const std::string& SeatingPlan::guest(std::size_t seat) const {
    if (seat < 1 || seat > guests_.size()) {
        throw std::out_of_range("there is no seat " + std::to_string(seat) + ", only 1 to " +
                                std::to_string(guests_.size()));
    }
    return guests_[seat - 1];
}

void SeatingPlan::take(std::size_t seat, std::string guest) {
    if (guest.empty()) throw std::invalid_argument("a guest needs a name");
    const std::string& sitting = this->guest(seat);
    if (!sitting.empty()) {
        throw std::logic_error("seat " + std::to_string(seat) + " is taken by " + text::quoted(sitting));
    }
    const auto same = std::find(guests_.begin(), guests_.end(), guest);
    if (same != guests_.end()) {
        throw std::logic_error(text::quoted(guest) + " sits on seat " + std::to_string(same - guests_.begin() + 1) +
                               " already");
    }
    trace::say(guest, " takes seat ", seat);
    guests_[seat - 1] = std::move(guest);
}

std::string SeatingPlan::leave(std::size_t seat) {
    if (guest(seat).empty()) throw std::logic_error("nobody sits on seat " + std::to_string(seat));
    trace::say(guest(seat), " leaves seat ", seat);
    return std::exchange(guests_[seat - 1], "");
}

void SeatingPlan::swap(std::size_t seat, std::size_t other) {
    guest(seat);  // both numbers are checked before anything changes
    guest(other);
    trace::say("the seats ", seat, " and ", other, " are swapped");
    guests_[seat - 1].swap(guests_[other - 1]);
}

void Party::add(CommandPtr command) {
    if (command == nullptr) throw std::invalid_argument("there is no command");
    commands_.push_back(std::move(command));
}

void Party::execute(SeatingPlan& plan) {
    const trace::Step step("a party of ", text::counted(commands_.size(), "command"));
    std::size_t executed = 0;
    try {
        for (; executed < commands_.size(); ++executed) commands_[executed]->execute(plan);
    } catch (...) {
        undo_first(executed, plan);
        throw;
    }
}

void Party::undo(SeatingPlan& plan) {
    const trace::Step step("a party of ", text::counted(commands_.size(), "command"), " is taken back");
    undo_first(commands_.size(), plan);
}

void Party::undo_first(std::size_t count, SeatingPlan& plan) {
    // Backwards: each command can only be taken back from the state that it left behind.
    while (count > 0) commands_[--count]->undo(plan);
}

void Planner::execute(CommandPtr command) {
    if (command == nullptr) throw std::invalid_argument("there is no command");
    // A list of its own, because it needs memory. After the change nothing may go wrong any more.
    std::list<CommandPtr> step;
    step.push_back(std::move(command));
    step.front()->execute(plan_);
    steps_.erase(next_, steps_.end());
    steps_.splice(steps_.end(), step);
    next_ = steps_.end();
}

bool Planner::undo() {
    if (next_ == steps_.begin()) return false;
    (*std::prev(next_))->undo(plan_);
    --next_;
    return true;
}

bool Planner::redo() {
    if (next_ == steps_.end()) return false;
    (*next_)->execute(plan_);
    ++next_;
    return true;
}

namespace {

std::size_t read_seat(std::istream& words) {
    std::string word;
    words >> word;
    const auto number = text::whole_number(word);
    if (!number || *number < 0) throw InputError(text::quoted(word) + " is no number of a seat");
    return static_cast<std::size_t>(*number);
}

/// The rest of the line without the spaces around it.
std::string read_name(std::istream& words) {
    std::string name;
    std::getline(words >> std::ws, name);
    name.erase(name.find_last_not_of(" \t") + 1);
    if (text::length(name) > 40) throw InputError("a name can have up to 40 characters");
    return text::encode(text::decode(name).characters);
}

/// Role: client. Creates the command for a line and leaves it to others to execute it. Null if the line does not
/// describe a change.
CommandPtr read_change(const std::string& verb, std::istream& words) {
    if (verb == "seat") {
        const std::size_t seat = read_seat(words);
        return std::make_unique<Seat>(seat, read_name(words));
    }
    if (verb == "free") return std::make_unique<Free>(read_seat(words));
    if (verb == "swap") {
        const std::size_t seat = read_seat(words);
        return std::make_unique<Swap>(seat, read_seat(words));
    }
    return nullptr;
}

void print(const SeatingPlan& plan, std::ostream& out) {
    std::vector<std::string> taken;
    for (std::size_t seat = 1; seat <= plan.size(); ++seat) {
        if (!plan.guest(seat).empty()) taken.push_back(std::to_string(seat) + " " + plan.guest(seat));
    }
    out << (taken.empty() ? "all seats are free" : text::joined(taken)) << '\n';
}

/// Executes one line. `party` is the one that is being put together, if there is one.
void run_line(std::istream& words, Planner& planner, std::unique_ptr<Party>& party, std::ostream& out) {
    std::string verb;
    if (!(words >> verb)) return;
    CommandPtr change = read_change(verb, words);
    if (change == nullptr && verb != "party" && verb != "end" && verb != "undo" && verb != "redo" && verb != "show") {
        throw InputError("unknown command " + text::quoted(verb));
    }
    if (words >> std::ws; !words.eof()) throw InputError("there is too much behind " + text::quoted(verb));
    if (change != nullptr) {
        if (party != nullptr) {
            party->add(std::move(change));
        } else {
            planner.execute(std::move(change));
        }
    } else if (verb == "end") {
        if (party == nullptr) throw InputError("\"end\" without \"party\"");
        planner.execute(std::move(party));
    } else if (party != nullptr) {
        throw InputError(text::quoted(verb) + " is not possible before the \"end\" of a party");
    } else if (verb == "party") {
        party = std::make_unique<Party>();
    } else if (verb == "show") {
        print(planner.plan(), out);
    } else if (verb == "undo") {
        if (!planner.undo()) out << "nothing to take back\n";
    } else if (!planner.redo()) {
        out << "nothing to do again\n";
    }
}

}  // namespace

void run_script(std::istream& script, Planner& planner, std::ostream& out, bool echo) {
    std::unique_ptr<Party> party;
    std::string line;
    for (std::size_t number = 1; std::getline(script, line); ++number) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (echo) out << "> " << line << '\n';
        std::istringstream words(line);
        try {
            run_line(words, planner, party, out);
        } catch (const std::exception& error) {
            throw InputError("line " + std::to_string(number) + ": " + error.what());
        }
    }
    if (script.bad()) throw InputError("the script cannot be read");
    if (party != nullptr) throw InputError("the \"end\" of a party is missing");
}

std::vector<Option> options() {
    return {Option::number("seats", "how many seats there are", {1, 1000}).with_default("6"),
            Option::text("script", "FILE",
                         "file with one command in each line, - for standard input: seat N NAME, free N, swap N M, "
                         "party (all or nothing up to end), end, undo, redo, show; without it a built-in script runs")};
}

void run(const Options& options, Console& console) {
    Planner planner(static_cast<std::size_t>(options.number("seats")));
    if (!options.given("script")) {
        std::istringstream script(
            "seat 1 Anna\nseat 2 Ben\nshow\n"
            "party\nswap 1 5\nseat 1 Clara\nseat 3 David\nend\nshow\n"
            "undo\nshow\nredo\nshow\n"
            "undo\nfree 2\nshow\nredo\n"
            "undo\nundo\nundo\nundo\n");
        run_script(script, planner, console.out, true);
    } else if (options.text("script") == "-") {
        run_script(console.in, planner, console.out, false);
    } else {
        std::ifstream file(options.text("script"), std::ios::binary);
        if (!file) throw InputError("cannot open " + text::quoted(options.text("script")));
        run_script(file, planner, console.out, false);
    }
}

}  // namespace patterns::command
