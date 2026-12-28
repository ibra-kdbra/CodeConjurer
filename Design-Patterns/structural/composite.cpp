#include "composite.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"

#include <algorithm>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace patterns::composite {

const std::vector<std::unique_ptr<Activity>>& Activity::steps() const {
    static const std::vector<std::unique_ptr<Activity>> nothing;
    return nothing;
}

Activity& Activity::add(std::unique_ptr<Activity>&&) {
    throw std::logic_error(text::quoted(name_) + " is a single task; it cannot have steps");
}

std::unique_ptr<Activity> Activity::remove(const Activity&) {
    throw std::logic_error(text::quoted(name_) + " is a single task; it has no steps");
}

long long Activity::work() const { return hours(false); }

long long Activity::duration() const { return hours(true); }

long long Activity::hours(bool only_duration) const {
    // In this list a stage stands before its steps. From the end to the beginning, the hours of an activity are
    // therefore complete when they are added to those of its stage.
    struct Entry {
        const Activity* activity;
        std::size_t stage;  // the place in this list
        long long hours;
    };
    std::vector<Entry> entries = {{this, 0, own_hours()}};
    for (std::size_t i = 0; i < entries.size(); ++i) {
        for (const auto& step : entries[i].activity->steps()) entries.push_back({step.get(), i, step->own_hours()});
    }
    for (std::size_t i = entries.size(); --i > 0;) {
        const long long hours = entries[i].hours;
        Entry& stage = entries[entries[i].stage];
        if (only_duration && stage.activity->at_once()) {
            stage.hours = std::max(stage.hours, hours);
        } else if (hours > std::numeric_limits<long long>::max() - stage.hours) {
            throw std::overflow_error("the hours of " + text::quoted(stage.activity->name()) + " are too many");
        } else {
            stage.hours += hours;
        }
    }
    if (entries.size() > 1) {
        trace::say(name_, " asks ", text::counted(entries.size() - 1, "step"), " for the ",
                   only_duration ? "duration" : "work", ", which is ", entries[0].hours, " h");
    }
    return entries[0].hours;
}

Task::Task(std::string name, long long hours) : Activity(std::move(name)), hours_(hours) {
    if (hours < 0) throw std::invalid_argument("a task cannot take less than 0 hours");
}

std::string Stage::describe() const { return name() + (order_ == Order::in_turn ? ", in turn" : ", at once"); }

Activity& Stage::add(std::unique_ptr<Activity>&& step) {
    if (step == nullptr) throw std::invalid_argument("there is no step to add");
    bool is_around = step.get() == this;
    // Without steps it cannot contain this stage, and the way to the top is not needed. That is so in most cases.
    if (!step->steps().empty()) {
        for (const Stage* outer = stage(); outer != nullptr; outer = outer->stage()) is_around |= outer == step.get();
    }
    if (is_around) throw std::invalid_argument(text::quoted(step->name()) + " cannot be a step of itself");
    steps_.push_back(std::move(step));
    steps_.back()->stage_ = this;
    return *steps_.back();
}

std::unique_ptr<Activity> Stage::remove(const Activity& step) {
    const auto place =
        std::find_if(steps_.begin(), steps_.end(), [&step](const auto& own) { return own.get() == &step; });
    if (place == steps_.end()) {
        throw std::invalid_argument(text::quoted(step.name()) + " is not a step of " + text::quoted(name()));
    }
    std::unique_ptr<Activity> result = std::move(*place);
    steps_.erase(place);
    result->stage_ = nullptr;
    return result;
}

Stage::~Stage() {
    // If each stage just destroyed its steps, there would be one call inside the other for every level. So the last
    // activity at the bottom goes first, until this stage is empty. That needs no additional memory either.
    Stage* stage = this;
    while (stage != this || !steps_.empty()) {
        if (stage->steps_.empty()) {
            stage = stage->stage_;
            stage->steps_.pop_back();
        } else if (Stage* const inner = stage->steps_.back()->as_stage()) {
            stage = inner;
        } else {
            stage->steps_.pop_back();
        }
    }
}

void walk(const Activity& top, const std::function<void(const Activity&, std::size_t)>& action) {
    std::vector<std::pair<const Activity*, std::size_t>> waiting = {{&top, 0}};
    while (!waiting.empty()) {
        const auto [activity, depth] = waiting.back();
        waiting.pop_back();
        action(*activity, depth);
        const auto& steps = activity->steps();
        for (auto step = steps.rbegin(); step != steps.rend(); ++step) waiting.emplace_back(step->get(), depth + 1);
    }
}

namespace {

class PlanReader {
public:
    explicit PlanReader(const std::string& text) {
        const text::Decoded decoded = text::decode(text);
        if (decoded.replaced > 0) throw InputError("the plan is not valid UTF-8");
        text_ = decoded.characters;
    }

    std::unique_ptr<Activity> read() {
        std::unique_ptr<Activity> result = activity(1);
        next();
        if (place_ < text_.size()) fail("there is something behind the plan");
        return result;
    }

private:
    static constexpr std::size_t deepest = 100;
    static constexpr std::size_t longest_name = 100;

    [[noreturn]] void fail(const std::string& what) const {
        throw InputError("position " + std::to_string(place_ + 1) + ": " + what);
    }

    /// The next character that is not a space, or 0 at the end; it stays where it is.
    char32_t next() {
        while (place_ < text_.size() && text_[place_] == U' ') ++place_;
        return place_ < text_.size() ? text_[place_] : U'\0';
    }

    std::unique_ptr<Activity> activity(std::size_t depth) {
        next();
        const std::size_t first = place_;
        std::size_t last = first;  // behind the last character that is not a space
        while (place_ < text_.size() &&
               std::u32string_view(U"[]{},").find(text_[place_]) == std::u32string_view::npos) {
            if (text_[place_] < U' ' || text_[place_] == U'\x7f') fail("a control character cannot be in a plan");
            if (text_[place_++] != U' ') last = place_;
        }
        const std::string words = text::encode(std::u32string_view(text_).substr(first, last - first));
        const char32_t mark = next();
        if (mark != U'[' && mark != U'{') return task(words, first);

        check_name(words, first);
        if (depth > deepest) fail("more than " + std::to_string(deepest) + " stages inside each other");
        ++place_;
        auto stage = std::make_unique<Stage>(words, mark == U'[' ? Stage::Order::in_turn : Stage::Order::at_once);
        const char32_t closing = mark == U'[' ? U']' : U'}';
        if (next() != closing) {
            stage->add(activity(depth + 1));
            while (next() == U',') {
                ++place_;
                stage->add(activity(depth + 1));
            }
            if (next() != closing) fail("expected , or " + std::string(1, static_cast<char>(closing)));
        }
        ++place_;
        return stage;
    }

    std::unique_ptr<Activity> task(const std::string& words, std::size_t first) {
        const std::size_t space = words.rfind(' ');
        const auto hours = text::whole_number(words.substr(space + 1));  // all of it if there is no space
        if (words.empty()) {
            place_ = first;
            fail("a name is missing");
        }
        if (!hours || *hours < 0 || space == std::string::npos) {
            place_ = first;
            fail(text::quoted(words) + " needs a name and its hours, or steps in [ ] or { }");
        }
        const std::string name = words.substr(0, words.find_last_not_of(' ', space) + 1);
        check_name(name, first);
        return std::make_unique<Task>(name, *hours);
    }

    void check_name(const std::string& name, std::size_t first) {
        const std::size_t length = text::length(name);
        if (length > 0 && length <= longest_name) return;
        place_ = first;
        fail(length == 0 ? "a name is missing" : "a name has at most " + std::to_string(longest_name) + " characters");
    }

    std::u32string text_;
    std::size_t place_ = 0;
};

}  // namespace

std::unique_ptr<Activity> read_plan(const std::string& text) { return PlanReader(text).read(); }

std::vector<Option> options() {
    return {Option::text("plan", "PLAN", "NAME HOURS for a task; NAME [STEP, STEP] in turn, NAME {STEP, STEP} at once")
                .with_default("moving house [pack {books 3, kitchen 5}, drive 2, unpack 4]")};
}

void run(const Options& options, Console& console) {
    const std::unique_ptr<Activity> plan = read_plan(options.text("plan"));
    // Asked first, so that hours that are too many lead to a message and not to half a plan.
    const long long work = plan->work();
    const long long duration = plan->duration();
    walk(*plan, [&console](const Activity& activity, std::size_t depth) {
        const std::string hours = std::to_string(activity.duration());
        console.out << text::padded(std::string(2 * depth, ' ') + activity.describe(), 22) << "  " << hours << " h\n";
    });
    console.out << "work " << work << " h, duration " << duration << " h\n";
}

}  // namespace patterns::composite
