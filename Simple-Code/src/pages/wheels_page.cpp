// The page for the puzzle with four number wheels.
#include <algorithm>
#include <array>
#include <random>

#include "methods/wheels.hpp"
#include "pages/page.hpp"

namespace algo {
namespace {

// Three rows of four wheels: where the puzzle begins, where the player is, and where to go.
enum Group { kStart, kNow, kTarget, kGroups };
constexpr int kWheels = 4;

struct WheelsState {
    WheelsPuzzle puzzle;
    Combination now = 0;
    int presses = 0;
};

struct ExamplePuzzle {
    Combination start;
    Combination target;
    std::vector<Combination> forbidden;
};

const std::vector<ExamplePuzzle>& examplePuzzles() {
    static const std::vector<ExamplePuzzle> all{
        {986, 9070, {9079, 9170, 8070}},
        {0, 3, {1}},
        {3000, 0, {1, 10, 100, 1000, 9, 90, 900}},
        {3000, 0, {1, 10, 100, 1000, 9, 90, 900, 9000}},
    };
    return all;
}

class WheelsPage : public StatePage<WheelsState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "four-wheels"; }
    std::string title() const override { return "Four wheels"; }
    std::string fieldTitle() const override { return "Combination"; }
    std::string fieldHint() const override { return "four digits, for example 0986"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"forbid", "Forbid", "Add the combinations in the field to the forbidden ones", true, {}, false},
            {"start", "Set start", "Begin with the combination in the field", true, {}, false},
            {"target", "Set target", "Go to the combination in the field", true, {}, false},
            {"solve", "Solve", "Show a shortest way, one press after the other", false, {}, false},
            {"search", "Show search", "Show the combinations that the search looks at", false, {}, false},
            {"reset", "Back to start", "Turn the wheels back to the start and count from 0", false, {}, false}};
        return all;
    }
    std::string notesTitle() const override { return "Forbidden combinations"; }
    std::string notes() const override { return forbiddenText("\n"); }

    std::size_t count() const override { return state_.puzzle.forbidden.count(); }
    std::string countText() const override {
        return plural(count(), "forbidden combination") + ", " +
               std::to_string(state_.presses) + (state_.presses == 1 ? " press" : " presses");
    }
    std::string asText() const override { return forbiddenText(","); }

    Picture picture() const override { return pictureOf(state_.now, state_.presses); }

    bool takesKeys() const override { return true; }

    std::optional<Outcome> press(int node) override {
        const int wheel = wheelOf(node);
        if (wheel < 0) return std::nullopt;
        selected_ = wheel;
        const int part = node % kParts;
        if (part == kDigit) return Outcome::success("");
        return turnWheel(wheel, part == kUp ? 1 : -1);
    }
    std::optional<Outcome> turn(int node, int direction) override {
        const int wheel = wheelOf(node);
        if (wheel < 0) return std::nullopt;
        selected_ = wheel;
        return turnWheel(wheel, direction);
    }
    std::optional<Outcome> key(Key key) override {
        constexpr int all = kGroups * kWheels;
        switch (key) {
        case Key::Left: selected_ = (selected_ + all - 1) % all; return Outcome::success("");
        case Key::Right: selected_ = (selected_ + 1) % all; return Outcome::success("");
        case Key::Up: return turnWheel(selected_, 1);
        case Key::Down: return turnWheel(selected_, -1);
        }
        return std::nullopt;
    }
    std::optional<Outcome> digit(int digit) override {
        const int group = selected_ / kWheels;
        const int wheel = selected_ % kWheels;
        if (group == kNow) return Outcome::refused("this wheel can only be turned, press by press");
        static constexpr std::array<int, kWheels> weight{1000, 100, 10, 1};
        const std::size_t place = static_cast<std::size_t>(wheel);
        Combination combination = group == kStart ? state_.puzzle.start : state_.puzzle.target;
        combination += (digit - digitOf(combination, wheel)) * weight[place];
        if (wheel + 1 < kWheels) ++selected_;
        ++operationCount_;
        return set(static_cast<Group>(group), combination);
    }

    Outcome example() override {
        const ExamplePuzzle& next = examplePuzzles()[nextExample_++ % examplePuzzles().size()];
        WheelsState state;
        state.puzzle.start = state.now = next.start;
        state.puzzle.target = next.target;
        for (const Combination combination : next.forbidden) state.puzzle.forbidden.set(static_cast<std::size_t>(combination));
        change(std::move(state));
        return Outcome::success("Example: from " + combinationText(next.start) + " to " + combinationText(next.target) +
                                ", " + plural(next.forbidden.size(), "forbidden combination") + ".");
    }
    Outcome random(std::uint64_t seed) override {
        std::mt19937_64 engine(seed);
        const auto any = [&] { return static_cast<Combination>(engine() % kCombinations); };
        WheelsState state;
        state.puzzle.start = state.now = any();
        state.puzzle.target = any();
        // Obstacles around the target make a detour likely; two neighbours stay free.
        for (int i = 0; i < 6; ++i)
            state.puzzle.forbidden.set(static_cast<std::size_t>(turned(state.puzzle.target, i % kWheels, i < kWheels ? 1 : -1)));
        for (int i = 0; i < 20; ++i) state.puzzle.forbidden.set(static_cast<std::size_t>(any()));
        state.puzzle.forbidden.reset(static_cast<std::size_t>(state.puzzle.start));
        state.puzzle.forbidden.reset(static_cast<std::size_t>(state.puzzle.target));
        change(std::move(state));
        return Outcome::success("A random puzzle from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override {
        change({});
        return Outcome::success("All wheels show 0 and nothing is forbidden.");
    }

    std::string save() const override {
        return writeFile(kind(),
                         {{"start", combinationText(state_.puzzle.start)},
                          {"target", combinationText(state_.puzzle.target)},
                          {"now", combinationText(state_.now)},
                          {"presses", std::to_string(state_.presses)}},
                         forbiddenText(","));
    }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        if (!content) return problem;
        WheelsState next;
        for (const auto& [name, target] : {std::pair<const char*, Combination*>{"start", &next.puzzle.start},
                                           {"target", &next.puzzle.target}, {"now", &next.now}}) {
            const std::string* setting = content->setting(name);
            if (setting == nullptr && target == &next.now) next.now = next.puzzle.start;
            else if (setting == nullptr) return Outcome::refused(std::string("the line ") + quote(std::string(name) + ":") + " is missing");
            else if (!parseCombination(*setting, *target))
                return Outcome::refused(std::string(name) + ": " + quote(*setting) + " is no combination of four digits");
        }
        if (const std::string* setting = content->setting("presses")) {
            std::int64_t presses = 0;
            std::string error;
            if (!parseValue(*setting, presses, error)) return Outcome::refused("presses: " + error);
            if (presses < 0 || presses > 1000000000) return Outcome::refused("presses: this number is not possible");
            next.presses = static_cast<int>(presses);
        }
        for (const auto& [number, line] : content->data) {
            std::string error;
            if (!parseList(line, next.puzzle.forbidden, error))
                return Outcome::refused("line " + std::to_string(number) + ": " + error);
        }
        change(std::move(next));
        return Outcome::success("Loaded: a puzzle with " + plural(count(), "forbidden combination") + ".");
    }

protected:
    Outcome applyNotes(const std::string& text) override {
        WheelsState next = state_;
        next.puzzle.forbidden.reset();
        std::string error;
        if (!parseList(text, next.puzzle.forbidden, error)) return Outcome::refused(error);
        if (next.puzzle.forbidden == state_.puzzle.forbidden) return Outcome::success("The forbidden combinations are the same.");
        change(std::move(next));
        return Outcome::success(plural(count(), "forbidden combination") + ".");
    }

    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        if (operation == "solve") return solve();
        if (operation == "search") return showSearch();
        if (operation == "reset") {
            WheelsState next = state_;
            next.now = next.puzzle.start;
            next.presses = 0;
            change(std::move(next));
            return Outcome::success("Back at the start " + combinationText(state_.now) + ".");
        }
        const std::string& text = arguments.at(0).text;
        std::bitset<kCombinations> list;
        std::string error;
        if (!parseList(text, list, error)) return Outcome::refused(error);
        if (list.none()) return Outcome::refused("enter four digits first");
        if (operation == "forbid") {
            WheelsState next = state_;
            next.puzzle.forbidden |= list;
            const std::size_t added = next.puzzle.forbidden.count() - count();
            if (added == 0) return Outcome::refused("already forbidden");
            change(std::move(next));
            return Outcome::success(plural(added, "combination") + " more, " + std::to_string(count()) + " in total.");
        }
        if (list.count() != 1) return Outcome::refused("enter only one combination");
        Combination combination = 0;
        while (!list.test(static_cast<std::size_t>(combination))) ++combination;
        return set(operation == "start" ? kStart : kTarget, combination);
    }

private:
    // Each wheel has three nodes in the picture. kFirstId is a multiple of kParts, so id % kParts is the part.
    enum Part { kUp, kDigit, kDown, kParts };
    static constexpr int kFirstId = kParts * 40;
    static int idOf(int wheel, Part part) { return kFirstId + wheel * kParts + part; }
    static int wheelOf(int node) {
        const int wheel = (node - kFirstId) / kParts;
        return node >= kFirstId && wheel < kGroups * kWheels ? wheel : -1;
    }

    std::string forbiddenText(const std::string& between) const {
        std::string text;
        for (int i = 0; i < kCombinations; ++i)
            if (state_.puzzle.forbidden.test(static_cast<std::size_t>(i)))
                text += (text.empty() ? "" : between) + combinationText(i);
        return text;
    }

    // Combinations separated by commas or white space. The digits of one combination can stand
    // alone, with spaces between them: "0 9 8 6".
    static bool parseList(const std::string& text, std::bitset<kCombinations>& list, std::string& error) {
        std::string digits;
        std::string part;
        for (std::size_t i = 0; i <= text.size(); ++i) {
            const char c = i < text.size() ? text[i] : ',';
            const bool space = c == ' ' || (c >= '\t' && c <= '\r');
            if (!space && c != ',') {
                part += c;
                continue;
            }
            const bool ends = c == ',' || c == '\n' || c == '\r';
            if (part.size() == 1 && part[0] >= '0' && part[0] <= '9' && digits.size() < 4) {
                digits += part;
                part.clear();
            }
            if (!part.empty()) {
                Combination combination = 0;
                if (!digits.empty() || !parseCombination(part, combination)) {
                    error = quote(digits.empty() ? part : digits + " " + part) + " is no combination of four digits";
                    return false;
                }
                list.set(static_cast<std::size_t>(combination));
                part.clear();
            }
            if (digits.size() == 4) {
                Combination combination = 0;
                parseCombination(digits, combination);
                list.set(static_cast<std::size_t>(combination));
                digits.clear();
            } else if (ends && !digits.empty()) {
                error = quote(digits) + " is no combination of four digits";
                return false;
            }
        }
        return true;
    }

    Outcome set(Group group, Combination combination) {
        WheelsState next = state_;
        if (group == kStart) {
            next.puzzle.start = next.now = combination;
            next.presses = 0;
        } else {
            next.puzzle.target = combination;
        }
        change(std::move(next));
        const bool forbidden = state_.puzzle.forbidden.test(static_cast<std::size_t>(combination));
        return Outcome::success(std::string(group == kStart ? "Start: " : "Target: ") + combinationText(combination) +
                                (forbidden ? ". This combination is forbidden, so there is no way." : "."));
    }

    Outcome turnWheel(int index, int direction) {
        const int wheel = index % kWheels;
        const Group group = static_cast<Group>(index / kWheels);
        if (group != kNow) {
            ++operationCount_;
            return set(group, turned(group == kStart ? state_.puzzle.start : state_.puzzle.target, wheel, direction));
        }
        const Combination next = turned(state_.now, wheel, direction);
        if (state_.puzzle.forbidden.test(static_cast<std::size_t>(next))) {
            Outcome outcome = Outcome::refused(combinationText(next) + " is forbidden");
            outcome.marks = {{idOf(index, kDigit), Mark::Refused, "forbidden"}};
            return outcome;
        }
        WheelsState state = state_;
        state.now = next;
        ++state.presses;
        change(std::move(state));
        ++operationCount_;
        std::string text = "Press " + std::to_string(state_.presses) + ": " + combinationText(next) + ".";
        if (next == state_.puzzle.target) {
            const std::vector<Combination> best = solveWheels(state_.puzzle);
            text += " This is the target!";
            if (!best.empty()) {
                const int least = static_cast<int>(best.size()) - 1;
                text += state_.presses == least ? " Nobody can do it with fewer presses."
                                                : " The best way needs " + std::to_string(least) + ".";
            }
        }
        return Outcome::success(text);
    }

    std::string unreachable() const {
        const auto forbidden = [&](Combination c) { return state_.puzzle.forbidden.test(static_cast<std::size_t>(c)); };
        std::string text = "The target " + combinationText(state_.puzzle.target) + " cannot be reached from " +
                           combinationText(state_.puzzle.start);
        if (forbidden(state_.puzzle.start)) return text + ", because the start is forbidden.";
        if (forbidden(state_.puzzle.target)) return text + ", because the target is forbidden.";
        return text + ".";
    }

    Outcome solve() const {
        const std::vector<Combination> way = solveWheels(state_.puzzle);
        if (way.empty()) return Outcome::success(unreachable());
        std::string text;
        for (const Combination combination : way) text += (text.empty() ? "" : " ") + combinationText(combination);
        const std::size_t presses = way.size() - 1;
        const std::string number = std::to_string(presses) + (presses == 1 ? " press" : " presses");
        Outcome outcome = Outcome::success("At least " + number + (presses == 1 ? " is" : " are") + " needed: " + text + ".");
        outcome.animation.size = way.size();
        outcome.animation.frame = [this, way](std::size_t i) {
            Frame frame;
            frame.picture = std::make_shared<Picture>(pictureOf(way[i], static_cast<int>(i)));
            frame.caption = "Press " + std::to_string(i) + " of " + std::to_string(way.size() - 1) + ": " + combinationText(way[i]) + ".";
            for (int wheel = 0; i > 0 && wheel < kWheels; ++wheel)
                if (digitOf(way[i], wheel) != digitOf(way[i - 1], wheel))
                    frame.marks = {{idOf(kNow * kWheels + wheel, kDigit), Mark::Current, std::to_string(i)}};
            return frame;
        };
        return outcome;
    }

    Outcome showSearch() const {
        std::vector<WheelsProgress> steps;
        const std::vector<Combination> way =
            solveWheels(state_.puzzle, [&](const WheelsProgress& progress) { steps.push_back(progress); });
        const std::string looked = "The search has ended. It looked at " + plural(steps.size(), "combination") + ". ";
        Outcome outcome = Outcome::success(
            looked + (way.empty() ? unreachable()
                                  : "The target needs " + std::to_string(way.size() - 1) + (way.size() == 2 ? " press." : " presses.")));
        outcome.animation.size = steps.size();
        outcome.animation.frame = [this, steps](std::size_t i) {
            const WheelsProgress& step = steps[i];
            Frame frame;
            frame.picture = std::make_shared<Picture>(pictureOf(step.combination, step.presses));
            for (int wheel = 0; wheel < kWheels; ++wheel)
                frame.marks.push_back({idOf(kNow * kWheels + wheel, kDigit), Mark::Current, ""});
            frame.caption = "Looking at " + combinationText(step.combination) + ", " + std::to_string(step.presses) +
                            " from the start; waiting: " + std::to_string(step.waiting) + ", done: " + std::to_string(step.done) + ".";
            return frame;
        };
        return outcome;
    }

    Picture pictureOf(Combination now, int presses) const {
        constexpr double size = 46;
        constexpr double step = 56;
        constexpr double groupWidth = kWheels * step + 44;
        Picture picture;
        const std::array<Combination, kGroups> shown{state_.puzzle.start, now, state_.puzzle.target};
        const std::array<std::string, kGroups> titles{"START", "NOW", "TARGET"};
        for (int group = 0; group < kGroups; ++group) {
            const std::size_t g = static_cast<std::size_t>(group);
            const double left = group * groupWidth;
            addLabel(picture, width_, left + 1.5 * step, -96, titles[g], true);
            for (int wheel = 0; wheel < kWheels; ++wheel) {
                const int index = group * kWheels + wheel;
                const int digit = digitOf(shown[g], wheel);
                const double x = left + wheel * step;
                const std::string place = titles[g] + ", wheel " + std::to_string(wheel + 1);
                const auto add = [&](Part part, Shape shape, double y, double height, const std::string& text, const std::string& tip) {
                    PictureNode node;
                    node.id = idOf(index, part);
                    node.shape = shape;
                    node.x = x;
                    node.y = y;
                    node.width = size;
                    node.height = height;
                    node.text = text;
                    node.tip = tip;
                    node.strong = part == kDigit && index == selected_;
                    picture.nodes.push_back(node);
                };
                add(kUp, Shape::Button, -54, 30, "+", place + ": one digit up");
                add(kDigit, Shape::Digit, 0, 62, std::to_string(digit), place + " shows " + std::to_string(digit));
                add(kDown, Shape::Button, 54, 30, "-", place + ": one digit down");
            }
        }
        addLabel(picture, width_, groupWidth + 1.5 * step, 96, std::to_string(presses) + (presses == 1 ? " press" : " presses"));
        return picture;
    }

    int selected_ = kNow * kWheels; // the wheel that the keys turn
    std::size_t nextExample_ = 0;
};

} // namespace

std::unique_ptr<Page> makeWheelsPage(TextWidth width) { return std::make_unique<WheelsPage>(std::move(width)); }

} // namespace algo
