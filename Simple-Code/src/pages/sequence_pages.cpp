// The pages for the linked list, the stack, the ring queue and the queue from two stacks.
#include <algorithm>
#include <cmath>

#include "pages/page.hpp"
#include "structures/linked_list.hpp"
#include "structures/ring_queue.hpp"
#include "structures/two_stack_queue.hpp"

namespace algo {
namespace {

std::vector<std::int64_t> valuesOf(const std::vector<Entry>& entries) {
    std::vector<std::int64_t> values;
    for (const Entry& entry : entries) values.push_back(entry.value);
    return values;
}

std::string joinedValues(const std::vector<Entry>& entries) {
    std::string text;
    for (const Entry& entry : entries) text += (text.empty() ? "" : ",") + std::to_string(entry.value);
    return text;
}

// -- Linked list -------------------------------------------------------------------------

struct ListState {
    LinkedList<Entry> list;
    int nextId = 1;
};

class LinkedListPage : public StatePage<ListState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "linked-list"; }
    std::string title() const override { return "Linked list"; }
    std::string fieldTitle() const override { return "Value"; }
    std::string fieldHint() const override { return "one or more whole numbers, for example 4, 8, 15"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"add-front", "Add at the front", "Put each value in front of the first node", true, {}, false},
            {"add-back", "Add at the end", "Put each value behind the last node", true, {}, false},
            {"add-after", "Add after ...", "Put the values behind the first node with a certain value", true,
             {"After which value?"}, false},
            {"remove", "Remove", "Remove the first node with the value", true, {}, false},
            {"find", "Find", "Look for the first node with the value", true, {}, false},
            {"reverse", "Reverse", "Turn all links around", false, {}, false}};
        return all;
    }
    std::string asText() const override { return joinedValues(state_.list.values()); }
    std::size_t count() const override { return static_cast<std::size_t>(state_.list.size()); }
    std::string countText() const override { return plural(count(), "element"); }

    Picture picture() const override {
        Picture picture;
        std::vector<PictureNode> nodes;
        for (const Entry& entry : state_.list.values()) nodes.push_back(valueNode(width_, entry));
        if (nodes.empty()) {
            addLabel(picture, width_, 0, 0, "The list is empty.");
            return picture;
        }
        placeRow(picture, std::move(nodes), 0, true);
        addLabel(picture, width_, picture.nodes.front().x, picture.nodes.front().y - 46, "START", true);
        addLabel(picture, width_, picture.nodes.back().x, picture.nodes.back().y + 46, "END", true);
        return picture;
    }

    Outcome example() override {
        ListState next;
        for (const std::int64_t value : {12, 7, 31, 7, 25, 3}) next.list.addBack({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Example: a list with six elements.");
    }
    Outcome random(std::uint64_t seed) override {
        ListState next;
        for (const std::int64_t value : randomValues(seed, 9, true)) next.list.addBack({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Nine random values from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override {
        change({});
        return Outcome::success("The list was cleared.");
    }

    std::string save() const override { return writeFile(kind(), {}, joinedValues(state_.list.values())); }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        std::vector<std::int64_t> values;
        if (!content || !readNumbers(*content, values, problem)) return problem;
        ListState next;
        for (const std::int64_t value : values) next.list.addBack({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Loaded: " + plural(values.size(), "element") + ".");
    }

protected:
    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        std::string error;
        if (operation == "reverse") {
            if (count() == 0) return Outcome::refused("the list is empty, there is nothing to reverse");
            ListState next = state_;
            next.list.reverse();
            change(std::move(next));
            return Outcome::success("The list was reversed: " + valueText(valuesOf(state_.list.values())) + ".");
        }
        if (operation == "remove" || operation == "find") {
            std::int64_t value = 0;
            if (!parseValue(arguments.at(0).text, value, error)) return Outcome::refused(error);
            return search(value, operation == "remove");
        }
        std::vector<std::int64_t> values;
        // The answer to the question behind "Add after ..." may be right although there is nothing to add.
        if (operation == "add-after" && arguments.at(0).text.find_first_not_of(" \t\r\n") == std::string::npos)
            return Outcome::refused("nothing to add: the field Value is empty");
        if (!parseValues(arguments.at(0).text, values, error)) return Outcome::refused(error);
        if (count() + values.size() > kMostElements) return Outcome::refused("the list would get too long");
        ListState next = state_;
        if (operation == "add-front") {
            for (const std::int64_t value : values) next.list.addFront({value, next.nextId++});
            change(std::move(next));
            return Outcome::success("Added at the front: " + valueText(values) + ".");
        }
        if (operation == "add-back") {
            for (const std::int64_t value : values) next.list.addBack({value, next.nextId++});
            change(std::move(next));
            return Outcome::success("Added at the end: " + valueText(values) + ".");
        }
        std::int64_t target = 0;
        if (!parseValue(arguments.at(1).text, target, error)) return Outcome::refused(error);
        int place = next.list.first();
        while (place != LinkedList<Entry>::kNone && next.list.value(place).value != target) place = next.list.next(place);
        if (place == LinkedList<Entry>::kNone) return Outcome::refused(std::to_string(target) + " is not in the list");
        for (const std::int64_t value : values) {
            next.list.addAfter(place, {value, next.nextId++});
            place = next.list.next(place);
        }
        change(std::move(next));
        return Outcome::success("Added after " + std::to_string(target) + ": " + valueText(values) + ".");
    }

private:
    Outcome search(std::int64_t value, bool remove) {
        if (count() == 0) return Outcome::refused("the list is empty");
        std::vector<int> looked;
        std::vector<std::int64_t> seen;
        int before = LinkedList<Entry>::kNone;
        int node = state_.list.first();
        for (; node != LinkedList<Entry>::kNone; before = node, node = state_.list.next(node)) {
            looked.push_back(state_.list.value(node).id);
            seen.push_back(state_.list.value(node).value);
            if (state_.list.value(node).value == value) break;
        }
        const bool found = node != LinkedList<Entry>::kNone;
        const std::size_t position = looked.size() - 1;
        Animation animation = walk(std::make_shared<Picture>(picture()), looked, [seen, value](std::size_t i) {
            return "Looking at " + std::to_string(seen[i]) + (seen[i] == value ? ": found." : ": go on.");
        });
        Outcome outcome;
        if (!found) {
            outcome = Outcome::refused(std::to_string(value) + " is not in the list");
        } else if (remove) {
            ListState next = state_;
            next.list.removeAfter(before);
            change(std::move(next));
            outcome = Outcome::success("Removed " + std::to_string(value) + " from position " +
                                       std::to_string(position) + ".");
        } else {
            outcome = Outcome::success(std::to_string(value) + " was found at position " + std::to_string(position) + ".");
            outcome.marks = {{looked.back(), Mark::Found, "found"}};
        }
        outcome.animation = std::move(animation);
        return outcome;
    }
};

// -- Stack -------------------------------------------------------------------------------

constexpr int kBaseId = 0;

// Cards on a base, the last one on top. Returns the place of the topmost card or of the base.
double placeStack(Picture& picture, const TextWidth& width, const std::vector<Entry>& cards, double x, int baseId) {
    double widest = 110;
    std::vector<PictureNode> nodes;
    for (const Entry& card : cards) {
        nodes.push_back(valueNode(width, card));
        widest = std::max(widest, nodes.back().width);
    }
    PictureNode base;
    base.id = baseId;
    base.shape = Shape::Cell;
    base.x = x;
    base.y = 0;
    base.width = widest + 40;
    base.height = 10;
    base.tip = "the base";
    picture.nodes.push_back(base);
    double y = -base.height / 2 - 4;
    for (PictureNode& node : nodes) {
        node.x = x;
        node.width = widest;
        node.y = y - node.height / 2;
        y -= node.height + 4;
        picture.nodes.push_back(node);
    }
    return nodes.empty() ? 0 : nodes.back().y;
}

struct StackState {
    std::vector<Entry> cards; // the last one is on top
    int nextId = 1;
};

class StackPage : public StatePage<StackState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "stack"; }
    std::string title() const override { return "Stack"; }
    std::string fieldTitle() const override { return "Value"; }
    std::string fieldHint() const override { return "one or more whole numbers, the last one ends on top"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"push", "Push", "Put each value on top", true, {}, false},
            {"pop", "Pop", "Take the value on top away", false, {}, false},
            {"peek", "Peek", "Look at the value on top", false, {}, false}};
        return all;
    }
    std::string asText() const override { return joinedValues(state_.cards); }
    std::size_t count() const override { return state_.cards.size(); }
    std::string countText() const override { return plural(count(), "element"); }

    Picture picture() const override {
        Picture picture;
        const double top = placeStack(picture, width_, state_.cards, 0, kBaseId);
        if (state_.cards.empty()) {
            addLabel(picture, width_, 0, -26, "The stack is empty.");
        } else {
            addLabel(picture, width_, picture.nodes.back().width / 2 + 40, top, "TOP", true);
        }
        return picture;
    }

    Outcome example() override { return replace({5, 18, 2, 44, 9}, "Example: a stack with five elements."); }
    Outcome random(std::uint64_t seed) override {
        return replace(randomValues(seed, 7, true), "Seven random values from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override { return replace({}, "The stack was cleared."); }

    std::string save() const override { return writeFile(kind(), {}, joinedValues(state_.cards)); }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        std::vector<std::int64_t> values;
        if (!content || !readNumbers(*content, values, problem)) return problem;
        return replace(values, "Loaded: " + plural(values.size(), "element") + ".");
    }

protected:
    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        if (operation == "push") {
            std::vector<std::int64_t> values;
            std::string error;
            if (!parseValues(arguments.at(0).text, values, error)) return Outcome::refused(error);
            if (count() + values.size() > kMostElements) return Outcome::refused("the stack would get too high");
            StackState next = state_;
            for (const std::int64_t value : values) next.cards.push_back({value, next.nextId++});
            change(std::move(next));
            return Outcome::success("Pushed: " + valueText(values) + ".");
        }
        if (state_.cards.empty()) return Outcome::refused("the stack is empty");
        const Entry top = state_.cards.back();
        if (operation == "peek") {
            Outcome outcome = Outcome::success("On top is " + std::to_string(top.value) + ". It stays there.");
            outcome.marks = {{top.id, Mark::Found, "top"}};
            return outcome;
        }
        StackState next = state_;
        next.cards.pop_back();
        Frame frame = frameNow("Taking " + std::to_string(top.value) + " away.", {{top.id, Mark::Current, "out"}});
        change(std::move(next));
        Outcome outcome = Outcome::success("Popped: " + std::to_string(top.value) + ".");
        outcome.animation = animate({std::move(frame)});
        return outcome;
    }

private:
    Outcome replace(const std::vector<std::int64_t>& values, const std::string& message) {
        StackState next;
        for (const std::int64_t value : values) next.cards.push_back({value, next.nextId++});
        change(std::move(next));
        return Outcome::success(message);
    }
};

// -- Ring queue --------------------------------------------------------------------------

constexpr std::size_t kLargestRing = 64;

struct RingState {
    RingQueue<Entry> ring{10};
    int nextId = 1;
};

class RingQueuePage : public StatePage<RingState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "ring-queue"; }
    std::string title() const override { return "Ring queue"; }
    std::string fieldTitle() const override { return "Value"; }
    std::string fieldHint() const override { return "one or more whole numbers"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"enqueue", "Enqueue", "Put each value behind the last one", true, {}, false},
            {"dequeue", "Dequeue", "Take the oldest value away", false, {}, false},
            {"front", "Front", "Look at the oldest value", false, {}, false}};
        return all;
    }
    std::optional<Choice> choice() const override {
        Choice choice;
        choice.title = "Capacity";
        for (std::size_t size = 1; size <= kLargestRing; ++size) choice.values.push_back(std::to_string(size));
        choice.current = state_.ring.capacity() - 1;
        return choice;
    }
    std::string asText() const override { return joinedValues(state_.ring.values()); }
    std::size_t count() const override { return state_.ring.size(); }
    std::string countText() const override {
        return std::to_string(count()) + " of " + plural(state_.ring.capacity(), "place") + " used";
    }

    Picture picture() const override {
        const std::size_t capacity = state_.ring.capacity();
        std::vector<PictureNode> nodes;
        double diagonal = 0;
        for (std::size_t place = 0; place < capacity; ++place) {
            PictureNode node;
            if (const auto& entry = state_.ring.at(place)) {
                node = valueNode(width_, *entry);
            } else {
                node.id = -static_cast<int>(place) - 1;
                node.shape = Shape::Empty;
                node.width = 46;
                node.height = kNodeHeight;
            }
            node.tip = "place " + std::to_string(place) + (node.text.empty() ? ": empty" : ": " + node.text);
            diagonal = std::max(diagonal, std::hypot(node.width, node.height));
            nodes.push_back(node);
        }
        // Neighbours are at least a diagonal apart, so they cannot overlap at any angle.
        constexpr double pi = 3.14159265358979323846;
        const double chord = diagonal + 12;
        const double radius =
            std::max(90.0, capacity > 1 ? chord / (2 * std::sin(pi / static_cast<double>(capacity))) : 0.0);

        Picture picture;
        const auto labelAt = [&](std::size_t place, double distance, const std::string& text, bool strong) {
            const double angle = 2 * pi * static_cast<double>(place) / static_cast<double>(capacity) - pi / 2;
            addLabel(picture, width_, (radius + distance) * std::cos(angle), (radius + distance) * std::sin(angle), text,
                     strong);
        };
        for (std::size_t place = 0; place < capacity; ++place) {
            const double angle = 2 * pi * static_cast<double>(place) / static_cast<double>(capacity) - pi / 2;
            nodes[place].x = radius * std::cos(angle);
            nodes[place].y = radius * std::sin(angle);
            labelAt(place, diagonal / 2 + 16, std::to_string(place), false);
        }
        // REAR moves outwards if it would lie on FRONT, so both can be read at the same place.
        labelAt(state_.ring.frontPlace(), diagonal / 2 + 62, "FRONT", true);
        labelAt(state_.ring.rearPlace(), diagonal / 2 + 62, "REAR", true);
        const PictureLabel& front = picture.labels[picture.labels.size() - 2];
        const PictureLabel& rear = picture.labels.back();
        if (std::abs(front.x - rear.x) < (front.width + rear.width) / 2 + 12 && std::abs(front.y - rear.y) < kLabelHeight + 6) {
            picture.labels.pop_back();
            labelAt(state_.ring.rearPlace(), diagonal / 2 + 126, "REAR", true);
        }
        picture.nodes = std::move(nodes);
        if (count() == 0) addLabel(picture, width_, 0, 0, "empty");
        return picture;
    }

    Outcome example() override {
        // Three have left already, so the queue goes over the end of the array.
        RingState next;
        for (const std::int64_t value : {1, 2, 3, 40, 50, 60, 70, 80, 90, 100}) next.ring.enqueue({value, next.nextId++});
        for (int i = 0; i < 3; ++i) next.ring.dequeue();
        for (const std::int64_t value : {110, 120}) next.ring.enqueue({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Example: the queue begins at place 3 and goes on at place 0.");
    }
    Outcome random(std::uint64_t seed) override {
        RingState next;
        next.ring = RingQueue<Entry>(state_.ring.capacity(), static_cast<std::size_t>(seed % 7));
        for (const std::int64_t value : randomValues(seed, (state_.ring.capacity() * 2 + 2) / 3, true))
            next.ring.enqueue({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Random values from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override {
        RingState next;
        next.ring = RingQueue<Entry>(state_.ring.capacity());
        change(std::move(next));
        return Outcome::success("The queue was cleared.");
    }

    std::string save() const override {
        return writeFile(kind(),
                         {{"capacity", std::to_string(state_.ring.capacity())},
                          {"front", std::to_string(state_.ring.frontPlace())}},
                         joinedValues(state_.ring.values()));
    }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        std::vector<std::int64_t> values;
        if (!content || !readNumbers(*content, values, problem)) return problem;
        std::int64_t capacity = 10;
        std::int64_t front = 0;
        std::string error;
        if (const std::string* setting = content->setting("capacity"))
            if (!parseValue(*setting, capacity, error)) return Outcome::refused("capacity: " + error);
        if (capacity < 1 || capacity > static_cast<std::int64_t>(kLargestRing))
            return Outcome::refused("the capacity must be from 1 to 64, not " + std::to_string(capacity));
        if (const std::string* setting = content->setting("front"))
            if (!parseValue(*setting, front, error)) return Outcome::refused("front: " + error);
        if (front < 0 || front >= capacity) return Outcome::refused("there is no place " + std::to_string(front));
        if (values.size() > static_cast<std::size_t>(capacity))
            return Outcome::refused(plural(values.size(), "value") + " do not fit into " +
                                    plural(static_cast<std::size_t>(capacity), "place"));
        RingState next;
        next.ring = RingQueue<Entry>(static_cast<std::size_t>(capacity), static_cast<std::size_t>(front));
        for (const std::int64_t value : values) next.ring.enqueue({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Loaded: " + plural(values.size(), "element") + ".");
    }

protected:
    Outcome applyChoice(std::size_t value) override {
        const std::size_t capacity = value + 1;
        if (capacity == state_.ring.capacity()) return Outcome::success("The capacity is " + std::to_string(capacity) + ".");
        if (count() > capacity)
            return Outcome::refused(plural(count(), "element") + " do not fit into " + plural(capacity, "place"));
        RingState next;
        next.nextId = state_.nextId;
        next.ring = RingQueue<Entry>(capacity);
        for (const Entry& entry : state_.ring.values()) next.ring.enqueue(entry);
        change(std::move(next));
        return Outcome::success("The capacity is " + std::to_string(capacity) + " now; the front is at place 0.");
    }

    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        if (operation == "enqueue") {
            std::vector<std::int64_t> values;
            std::string error;
            if (!parseValues(arguments.at(0).text, values, error)) return Outcome::refused(error);
            const std::size_t free = state_.ring.capacity() - count();
            if (free == 0) return Outcome::refused("the queue is full");
            if (values.size() > free)
                return Outcome::refused(plural(values.size(), "value") + " are too many, only " + plural(free, "place") +
                                        (free == 1 ? " is" : " are") + " free");
            RingState next = state_;
            for (const std::int64_t value : values) next.ring.enqueue({value, next.nextId++});
            change(std::move(next));
            return Outcome::success("Enqueued: " + valueText(values) + ". The rear is at place " +
                                    std::to_string(state_.ring.rearPlace()) + ".");
        }
        if (count() == 0) return Outcome::refused("the queue is empty");
        const Entry oldest = *state_.ring.front();
        const std::string place = std::to_string(state_.ring.frontPlace());
        if (operation == "front") {
            Outcome outcome =
                Outcome::success("In front is " + std::to_string(oldest.value) + " at place " + place + ". It stays there.");
            outcome.marks = {{oldest.id, Mark::Found, "front"}};
            return outcome;
        }
        Frame frame = frameNow("Taking " + std::to_string(oldest.value) + " away.", {{oldest.id, Mark::Current, "out"}});
        RingState next = state_;
        next.ring.dequeue();
        change(std::move(next));
        Outcome outcome = Outcome::success("Dequeued: " + std::to_string(oldest.value) + ". Place " + place + " is empty now.");
        outcome.animation = animate({std::move(frame)});
        return outcome;
    }
};

// -- Queue from two stacks ---------------------------------------------------------------

constexpr int kOutputBaseId = -1;

struct TwoStacksState {
    TwoStackQueue<Entry> queue;
    int nextId = 1;
};

class TwoStacksPage : public StatePage<TwoStacksState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "two-stacks"; }
    std::string title() const override { return "Queue from two stacks"; }
    std::string fieldTitle() const override { return "Value"; }
    std::string fieldHint() const override { return "one or more whole numbers"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"enqueue", "Enqueue", "Push each value onto the input stack", true, {}, false},
            {"dequeue", "Dequeue", "Pop from the output stack; move the input stack over first if it is empty", false,
             {}, false},
            {"front", "Front", "Look at the oldest value", false, {}, false}};
        return all;
    }
    std::string asText() const override { return joinedValues(state_.queue.values()); }
    std::size_t count() const override { return state_.queue.size(); }
    std::string countText() const override { return plural(count(), "element"); }

    Picture picture() const override { return pictureOf(state_.queue); }

    Outcome example() override {
        TwoStacksState next;
        for (const std::int64_t value : {1, 2, 3, 4}) next.queue.enqueue({value, next.nextId++});
        next.queue.dequeue();
        for (const std::int64_t value : {5, 6}) next.queue.enqueue({value, next.nextId++});
        change(std::move(next));
        return Outcome::success("Example: 2, 3, 4 were moved over already, 5 and 6 are still on the input stack.");
    }
    Outcome random(std::uint64_t seed) override {
        TwoStacksState next;
        const std::vector<std::int64_t> values = randomValues(seed, 9, true);
        for (std::size_t i = 0; i < values.size(); ++i) {
            next.queue.enqueue({values[i], next.nextId++});
            if (i == 4) next.queue.dequeue();
        }
        change(std::move(next));
        return Outcome::success("Random values from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override {
        change({});
        return Outcome::success("The queue was cleared.");
    }

    std::string save() const override {
        return writeFile(kind(), {{"output", joinedValues(state_.queue.output())}}, joinedValues(state_.queue.input()));
    }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        std::vector<std::int64_t> values;
        if (!content || !readNumbers(*content, values, problem)) return problem;
        TwoStacksState next;
        std::vector<Entry> input;
        std::vector<Entry> output;
        for (const std::int64_t value : values) input.push_back({value, next.nextId++});
        const std::string* setting = content->setting("output");
        if (setting != nullptr && !setting->empty()) {
            std::string error;
            if (!parseValues(*setting, values, error)) return Outcome::refused("output: " + error);
            for (const std::int64_t value : values) output.push_back({value, next.nextId++});
        }
        if (input.size() + output.size() > kMostElements)
            return Outcome::refused("a queue can have " + std::to_string(kMostElements) + " elements at most");
        next.queue = TwoStackQueue<Entry>(std::move(input), std::move(output));
        change(std::move(next));
        return Outcome::success("Loaded: " + plural(count(), "element") + ".");
    }

protected:
    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        if (operation == "enqueue") {
            std::vector<std::int64_t> values;
            std::string error;
            if (!parseValues(arguments.at(0).text, values, error)) return Outcome::refused(error);
            if (count() + values.size() > kMostElements) return Outcome::refused("the queue would get too long");
            TwoStacksState next = state_;
            for (const std::int64_t value : values) next.queue.enqueue({value, next.nextId++});
            change(std::move(next));
            return Outcome::success("Pushed onto the input stack: " + valueText(values) + ".");
        }
        if (count() == 0) return Outcome::refused("the queue is empty");

        TwoStacksState next = state_;
        std::vector<Frame> frames;
        const bool moved = next.queue.prepare();
        const Entry oldest = next.queue.output().back();
        const std::string name = std::to_string(oldest.value);
        if (moved && count() <= kMostAnimated) {
            frames.push_back(frameNow("The output stack is empty, so the whole input stack is moved over."));
            frames.push_back({std::make_shared<Picture>(pictureOf(next.queue)),
                              {{oldest.id, Mark::Current, "oldest"}},
                              "Moving turned the order around: the oldest value is on top."});
        }
        const std::string prefix = moved ? "The input stack was moved over. " : "";
        Outcome outcome;
        if (operation == "front") {
            if (moved) change(std::move(next));
            outcome = Outcome::success(prefix + "In front is " + name + ". It stays there.");
            outcome.marks = {{oldest.id, Mark::Found, "front"}};
        } else {
            next.queue.dequeue();
            change(std::move(next));
            outcome = Outcome::success(prefix + "Dequeued: " + name + ".");
        }
        outcome.animation = animate(std::move(frames));
        return outcome;
    }

private:
    Picture pictureOf(const TwoStackQueue<Entry>& queue) const {
        double widest = 110;
        for (const Entry& entry : queue.values()) widest = std::max(widest, nodeWidth(width_, std::to_string(entry.value)));
        const double distance = widest + 90;
        Picture picture;
        const double topIn = placeStack(picture, width_, queue.input(), 0, kBaseId);
        const double topOut = placeStack(picture, width_, queue.output(), distance, kOutputBaseId);
        addLabel(picture, width_, 0, 24, "INPUT", true);
        addLabel(picture, width_, distance, 24, "OUTPUT", true);
        if (queue.input().empty()) addLabel(picture, width_, 0, topIn - 24, "empty");
        if (queue.output().empty()) addLabel(picture, width_, distance, topOut - 24, "empty");
        if (queue.size() == 0) return picture;

        std::vector<PictureNode> row;
        for (Entry entry : queue.values()) {
            entry.id += kCopyOffset;
            row.push_back(valueNode(width_, entry, Shape::Cell));
        }
        addLabel(picture, width_, distance / 2, 62, "Order of the queue, the oldest first:");
        placeRow(picture, std::move(row), 84, false);
        return picture;
    }
};

} // namespace

std::unique_ptr<Page> makeLinkedListPage(TextWidth width) { return std::make_unique<LinkedListPage>(std::move(width)); }
std::unique_ptr<Page> makeStackPage(TextWidth width) { return std::make_unique<StackPage>(std::move(width)); }
std::unique_ptr<Page> makeRingQueuePage(TextWidth width) { return std::make_unique<RingQueuePage>(std::move(width)); }
std::unique_ptr<Page> makeTwoStacksPage(TextWidth width) { return std::make_unique<TwoStacksPage>(std::move(width)); }

} // namespace algo
