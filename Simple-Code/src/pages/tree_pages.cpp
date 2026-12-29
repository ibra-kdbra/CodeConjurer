// The pages for the heap, the search tree and the trie.
#include <algorithm>

#include "core/utf8.hpp"
#include "pages/page.hpp"
#include "structures/heap.hpp"
#include "structures/search_tree.hpp"
#include "structures/trie.hpp"

namespace algo {
namespace {

std::string joinedValues(const std::vector<std::int64_t>& values) {
    std::string text;
    for (const std::int64_t value : values) text += (text.empty() ? "" : ",") + std::to_string(value);
    return text;
}

// -- Heap --------------------------------------------------------------------------------

struct HeapOrder {
    bool largest = false;
    bool operator()(const Entry& a, const Entry& b) const { return largest ? a.value > b.value : a.value < b.value; }
};
using EntryHeap = Heap<Entry, HeapOrder>;

struct HeapState {
    EntryHeap heap{HeapOrder{}};
    bool largest = false;
    int nextId = 1;
};

class HeapPage : public StatePage<HeapState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "heap"; }
    std::string title() const override { return "Heap"; }
    std::string fieldTitle() const override { return "Value"; }
    std::string fieldHint() const override { return "one or more whole numbers"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"insert", "Insert", "Insert each value and let it rise to its place", true, {}, false},
            {"extract", "Extract", "Take the first value away and repair the heap", false, {}, false}};
        return all;
    }
    std::optional<Choice> choice() const override {
        return Choice{"On top", {"smallest", "largest"}, state_.largest ? std::size_t{1} : std::size_t{0}};
    }
    std::size_t count() const override { return state_.heap.size(); }
    std::string countText() const override { return plural(count(), "element"); }
    std::string asText() const override { return joinedValues(valuesOf(state_.heap)); }
    Picture picture() const override { return pictureOf(state_.heap.elements()); }

    Outcome example() override { return replace({14, 3, 9, 27, 1, 30, 12}, false, "Example: a heap with seven elements."); }
    Outcome random(std::uint64_t seed) override {
        return replace(randomValues(seed, 12, true), state_.largest, "Twelve random values from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override { return replace({}, state_.largest, "The heap was cleared."); }

    std::string save() const override {
        return writeFile(kind(), {{"top", state_.largest ? "largest" : "smallest"}}, asText());
    }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        std::vector<std::int64_t> values;
        if (!content || !readNumbers(*content, values, problem)) return problem;
        const std::string* top = content->setting("top");
        if (top != nullptr && *top != "smallest" && *top != "largest")
            return Outcome::refused("top must be smallest or largest, not " + quote(*top));
        return replace(values, top != nullptr && *top == "largest", "Loaded: " + plural(values.size(), "element") + ".");
    }

protected:
    Outcome applyChoice(std::size_t value) override {
        HeapState next = state_;
        next.largest = value == 1;
        next.heap = EntryHeap(state_.heap.elements(), HeapOrder{next.largest});
        change(std::move(next));
        return Outcome::success(std::string("The ") + (state_.largest ? "largest" : "smallest") +
                                " value is on top now; the heap was rebuilt.");
    }

    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        HeapState next = state_;
        std::vector<Frame> frames;
        std::string caption;
        int watched = 0;
        const auto watch = [&] {
            frames.push_back({std::make_shared<Picture>(pictureOf(next.heap.elements())),
                              {{watched, Mark::Current, ""}, {watched + kCopyOffset, Mark::Current, ""}},
                              caption});
            caption = "Changed places.";
        };
        if (operation == "insert") {
            std::vector<std::int64_t> values;
            std::string error;
            if (!parseValues(arguments.at(0).text, values, error)) return Outcome::refused(error);
            if (count() + values.size() > kMostElements) return Outcome::refused("the heap would get too large");
            const bool animated = count() + values.size() <= kMostAnimated && values.size() <= 50;
            for (const std::int64_t value : values) {
                watched = next.nextId++;
                caption = std::to_string(value) + " is at the end; it rises while it comes before its parent.";
                next.heap.insert({value, watched}, animated ? std::function<void()>(watch) : nullptr);
            }
            change(std::move(next));
            Outcome outcome = Outcome::success("Inserted: " + valueText(values) + ".");
            outcome.animation = animate(std::move(frames));
            return outcome;
        }
        if (count() == 0) return Outcome::refused("the heap is empty");
        const Entry top = state_.heap.elements().front();
        const Entry last = state_.heap.elements().back();
        const bool animated = count() <= kMostAnimated;
        if (animated)
            frames.push_back(frameNow("Taking " + std::to_string(top.value) + " away.",
                                      {{top.id, Mark::Found, "out"}, {top.id + kCopyOffset, Mark::Found, "out"}}));
        watched = last.id;
        caption = std::to_string(last.value) + " takes the empty place; it sinks while a child comes before it.";
        next.heap.extract(animated && count() > 1 ? std::function<void()>(watch) : nullptr);
        change(std::move(next));
        Outcome outcome = Outcome::success("Extracted: " + std::to_string(top.value) + ".");
        outcome.animation = animate(std::move(frames));
        return outcome;
    }

private:
    static std::vector<std::int64_t> valuesOf(const EntryHeap& heap) {
        std::vector<std::int64_t> values;
        for (const Entry& entry : heap.elements()) values.push_back(entry.value);
        return values;
    }

    Outcome replace(const std::vector<std::int64_t>& values, bool largest, const std::string& message) {
        HeapState next;
        next.largest = largest;
        std::vector<Entry> entries;
        for (const std::int64_t value : values) entries.push_back({value, next.nextId++});
        next.heap = EntryHeap(std::move(entries), HeapOrder{largest});
        change(std::move(next));
        return Outcome::success(message);
    }

    // The tree on the left, the array with the numbers of its places on the right.
    Picture pictureOf(const std::vector<Entry>& elements) const {
        Picture picture;
        if (elements.empty()) {
            addLabel(picture, width_, 0, 0, "The heap is empty.");
            return picture;
        }
        TreeShape shape;
        shape.root = 0;
        const std::size_t size = elements.size();
        for (std::size_t i = 0; i < size; ++i) {
            shape.nodes.push_back(valueNode(width_, elements[i], Shape::Circle));
            const auto child = [&](std::size_t place) { return place < size ? static_cast<int>(place) : TreeShape::kGap; };
            shape.children.push_back({child(2 * i + 1), child(2 * i + 2)});
        }
        placeBinaryTree(picture, std::move(shape), 0, 0);
        const Rect tree = picture.bounds();

        std::vector<PictureNode> cells;
        double widest = 0;
        for (Entry entry : elements) {
            entry.id += kCopyOffset;
            cells.push_back(valueNode(width_, entry, Shape::Cell));
            widest = std::max(widest, cells.back().width);
        }
        // As many columns as are needed to be about as high as the tree.
        const std::size_t rows = std::max<std::size_t>(8, static_cast<std::size_t>((tree.bottom - tree.top) / kNodeHeight));
        const std::size_t columnHeight = std::max(rows, size / 40 + 1);
        const double numberWidth = width_(std::to_string(size)) + 14;
        const double columnWidth = numberWidth + widest + 24;
        const double left = tree.right + 40;
        for (std::size_t i = 0; i < size; ++i) {
            const double x = left + static_cast<double>(i / columnHeight) * columnWidth;
            const double y = kNodeHeight / 2 + static_cast<double>(i % columnHeight) * kNodeHeight;
            cells[i].width = widest;
            cells[i].x = x + numberWidth + widest / 2;
            cells[i].y = y;
            cells[i].tip = "place " + std::to_string(i) + ": " + cells[i].text;
            addLabel(picture, width_, x + numberWidth / 2, y, std::to_string(i));
        }
        addLabel(picture, width_, left + numberWidth + widest / 2, -20, "Array", true);
        picture.nodes.insert(picture.nodes.end(), cells.begin(), cells.end());
        return picture;
    }
};

// -- Search tree -------------------------------------------------------------------------

struct SearchTreeState {
    SearchTree tree;
    int nextId = 1;
};

class SearchTreePage : public StatePage<SearchTreeState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "search-tree"; }
    std::string title() const override { return "Search tree"; }
    std::string fieldTitle() const override { return "Value"; }
    std::string fieldHint() const override { return "one or more whole numbers"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"insert", "Insert", "Insert each value that is not there yet", true, {}, false},
            {"remove", "Remove", "Remove the value", true, {}, false},
            {"find", "Find", "Go down from the root to the value", true, {}, false},
            {"pre-order", "Pre-order", "Each node before its left and its right side", false, {}, false},
            {"in-order", "In-order", "Each node between its left and its right side: ascending", false, {}, false},
            {"post-order", "Post-order", "Each node after its left and its right side", false, {}, false},
            {"level-order", "By level", "From top to bottom, each level from left to right", false, {}, false}};
        return all;
    }
    std::size_t count() const override { return static_cast<std::size_t>(state_.tree.size()); }
    std::string countText() const override {
        const int height = state_.tree.height();
        return plural(count(), "element") + ", height " + std::to_string(height) + " (nodes on the longest way down)";
    }
    // In this order they form the same tree again when they are inserted.
    std::string asText() const override { return joinedValues(valuesOf(state_.tree.levelOrder())); }

    Picture picture() const override {
        Picture picture;
        if (count() == 0) {
            addLabel(picture, width_, 0, 0, "The tree is empty.");
            return picture;
        }
        const SearchTree& tree = state_.tree;
        const std::vector<int> order = tree.levelOrder();
        std::vector<int> position(static_cast<std::size_t>(*std::max_element(order.begin(), order.end())) + 1);
        for (std::size_t i = 0; i < order.size(); ++i) position[static_cast<std::size_t>(order[i])] = static_cast<int>(i);
        TreeShape shape;
        shape.root = 0;
        const auto child = [&](int node) {
            return node == SearchTree::kNone ? TreeShape::kGap : position[static_cast<std::size_t>(node)];
        };
        for (const int index : order) {
            const SearchTree::Node& node = tree.node(index);
            shape.nodes.push_back(valueNode(width_, {node.value, node.id}, Shape::Circle));
            shape.children.push_back({child(node.left), child(node.right)});
        }
        placeBinaryTree(picture, std::move(shape), 0, 0);
        return picture;
    }

    Outcome example() override {
        return replace({40, 25, 60, 10, 33, 50, 71, 65}, "Example: a tree with eight elements.");
    }
    Outcome random(std::uint64_t seed) override {
        std::vector<std::int64_t> values;
        for (const std::int64_t value : randomValues(seed, 14, true))
            if (std::find(values.begin(), values.end(), value) == values.end()) values.push_back(value);
        return replace(values, "Random values from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override { return replace({}, "The tree was cleared."); }

    std::string save() const override { return writeFile(kind(), {}, asText()); }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        std::vector<std::int64_t> values;
        if (!content || !readNumbers(*content, values, problem)) return problem;
        return replace(values, "Loaded: " + plural(values.size(), "element") + ".");
    }

protected:
    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        std::string error;
        if (operation == "insert") {
            std::vector<std::int64_t> values;
            if (!parseValues(arguments.at(0).text, values, error)) return Outcome::refused(error);
            if (count() + values.size() > kMostElements) return Outcome::refused("the tree would get too large");
            return insert(values);
        }
        if (operation == "remove" || operation == "find") {
            std::int64_t value = 0;
            if (!parseValue(arguments.at(0).text, value, error)) return Outcome::refused(error);
            return search(value, operation == "remove");
        }
        if (operation == "pre-order") return traverse("Pre-order", state_.tree.preOrder());
        if (operation == "in-order") return traverse("In-order", state_.tree.inOrder());
        if (operation == "post-order") return traverse("Post-order", state_.tree.postOrder());
        return traverse("By level", state_.tree.levelOrder());
    }

private:
    std::vector<std::int64_t> valuesOf(const std::vector<int>& nodes) const {
        std::vector<std::int64_t> values;
        for (const int node : nodes) values.push_back(state_.tree.node(node).value);
        return values;
    }
    std::vector<int> idsOf(const std::vector<int>& nodes) const {
        std::vector<int> ids;
        for (const int node : nodes) ids.push_back(state_.tree.node(node).id);
        return ids;
    }

    Outcome replace(const std::vector<std::int64_t>& values, const std::string& message) {
        SearchTreeState next;
        for (const std::int64_t value : values)
            if (!next.tree.insert(value, next.nextId++))
                return Outcome::refused(std::to_string(value) + " occurs twice, but a search tree holds each value once");
        change(std::move(next));
        return Outcome::success(message);
    }

    Outcome insert(const std::vector<std::int64_t>& values) {
        SearchTreeState next = state_;
        std::vector<std::int64_t> added;
        std::vector<std::int64_t> known;
        for (const std::int64_t value : values)
            (next.tree.insert(value, next.nextId++) ? added : known).push_back(value);
        const std::string already = known.empty() ? "" : "Already in the tree: " + valueText(known) + ".";
        if (added.empty()) return Outcome::refused("already in the tree: " + valueText(known));
        // One value: show the way that it takes.
        Animation animation;
        if (values.size() == 1 && count() > 0) {
            const std::vector<int> way = state_.tree.searchWay(values[0]);
            animation = walkTo(values[0], way);
        }
        change(std::move(next));
        Outcome outcome = Outcome::success("Inserted: " + valueText(added) + "." + (known.empty() ? "" : " " + already));
        outcome.animation = std::move(animation);
        return outcome;
    }

    Animation walkTo(std::int64_t value, const std::vector<int>& way) const {
        const std::vector<std::int64_t> seen = valuesOf(way);
        return walk(std::make_shared<Picture>(picture()), idsOf(way), [seen, value](std::size_t i) {
            const std::string text = std::to_string(value) + (value == seen[i] ? " = " : value < seen[i] ? " < " : " > ") +
                                     std::to_string(seen[i]);
            return text + (value == seen[i] ? ": found." : value < seen[i] ? ": go left." : ": go right.");
        });
    }

    Outcome search(std::int64_t value, bool remove) {
        if (count() == 0) return Outcome::refused("the tree is empty");
        const std::vector<int> way = state_.tree.searchWay(value);
        const std::string name = std::to_string(value);
        Animation animation = walkTo(value, way);
        Outcome outcome;
        if (state_.tree.node(way.back()).value != value) {
            outcome = Outcome::refused(name + " is not in the tree; " + plural(way.size(), "node") + " looked at");
        } else if (remove) {
            const SearchTree::Node& node = state_.tree.node(way.back());
            std::string how = "Removed " + name + ".";
            if (node.left != SearchTree::kNone && node.right != SearchTree::kNone) {
                int next = node.right;
                while (state_.tree.node(next).left != SearchTree::kNone) next = state_.tree.node(next).left;
                how = "Removed " + name + "; it had two children, so the next larger value " +
                      std::to_string(state_.tree.node(next).value) + " took its place.";
            }
            SearchTreeState next = state_;
            next.tree.remove(value);
            change(std::move(next));
            outcome = Outcome::success(how);
        } else {
            outcome = Outcome::success(name + " was found; " + plural(way.size(), "node") + " looked at.");
            outcome.marks = {{state_.tree.node(way.back()).id, Mark::Found, "found"}};
        }
        outcome.animation = std::move(animation);
        return outcome;
    }

    Outcome traverse(const std::string& name, const std::vector<int>& nodes) {
        if (count() == 0) return Outcome::refused("the tree is empty");
        const std::vector<std::int64_t> values = valuesOf(nodes);
        Outcome outcome = Outcome::success(name + ": " + valueText(values, 500));
        outcome.animation = walk(std::make_shared<Picture>(picture()), idsOf(nodes), [name, values](std::size_t i) {
            return name + ": " + std::to_string(values[i]) + " is number " + std::to_string(i + 1) + " of " +
                   std::to_string(values.size()) + ".";
        });
        return outcome;
    }
};

// -- Trie --------------------------------------------------------------------------------

constexpr std::size_t kLongestWord = 1000;

struct TrieState {
    Trie trie;
};

class TriePage : public StatePage<TrieState> {
public:
    TriePage(TextWidth width, FoldCase fold) : StatePage(std::move(width)), fold_(std::move(fold)) {}

    std::string kind() const override { return "trie"; }
    std::string title() const override { return "Trie"; }
    std::string fieldTitle() const override { return "Word"; }
    std::string fieldHint() const override { return "one or more words, for example car, care, cat"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"insert", "Insert", "Insert each word; capital letters become small", true, {}, false},
            {"remove", "Remove", "Remove the word and the nodes that no other word needs", true, {}, false},
            {"find", "Find word", "Look for the whole word", true, {}, false},
            {"prefix", "Words with prefix", "List all words with this beginning; all words if the field is empty", true,
             {}, false}};
        return all;
    }
    std::size_t count() const override { return static_cast<std::size_t>(state_.trie.nodeCount()); }
    std::string countText() const override {
        return plural(static_cast<std::size_t>(state_.trie.wordCount()), "word") + " in " + plural(count(), "node");
    }
    std::string asText() const override { return joined(state_.trie.wordsWith({}), ","); }

    Picture picture() const override {
        Picture picture;
        const Trie& trie = state_.trie;
        if (trie.wordCount() == 0) {
            addLabel(picture, width_, 0, 0, "The trie is empty.");
            return picture;
        }
        TreeShape shape;
        shape.root = 0;
        std::vector<int> order{Trie::kRoot};
        for (std::size_t front = 0; front < order.size(); ++front) {
            const Trie::Node& node = trie.node(order[front]);
            PictureNode drawn;
            drawn.id = idOf(order[front]);
            drawn.shape = Shape::Circle;
            if (front == 0) {
                drawn.text = "start";
                drawn.tip = "all words begin here";
            } else {
                drawn.text = shown(node.character);
                drawn.tip = shortened(trie.textOf(order[front])) + (node.endOfWord ? ": a word ends here" : "");
                drawn.strong = node.endOfWord;
            }
            drawn.width = nodeWidth(width_, drawn.text);
            drawn.height = kNodeHeight;
            shape.nodes.push_back(std::move(drawn));
            std::vector<int> children;
            for (const auto& [character, child] : node.children) {
                children.push_back(static_cast<int>(order.size()));
                order.push_back(child);
            }
            shape.children.push_back(std::move(children));
        }
        placeWideTree(picture, std::move(shape), 0, 0);
        return picture;
    }

    Outcome example() override {
        return replace({U"car", U"care", U"cat", U"dog", U"do"}, "Example: five words; car and care share their nodes.");
    }
    Outcome random(std::uint64_t seed) override {
        // Words of alternating consonants and vowels share many beginnings.
        const std::vector<std::int64_t> numbers = randomValues(seed, 48);
        std::vector<std::u32string> words;
        for (std::size_t i = 0; i + 3 < numbers.size(); i += 4) {
            std::u32string word;
            word += U"bdt"[numbers[i] % 3];
            word += U"aeo"[numbers[i + 1] % 3];
            word += U"nrst"[numbers[i + 2] % 4];
            if (numbers[i + 3] % 2 == 0) word += U"aei"[numbers[i + 3] % 3];
            words.push_back(word);
        }
        return replace(words, "Random words from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override { return replace({}, "The trie was cleared."); }

    std::string save() const override { return writeFile(kind(), {}, joined(state_.trie.wordsWith({}), "\n")); }
    Outcome load(const std::string& text, bool) override {
        Outcome problem;
        const auto content = readFile(text, kind(), problem);
        if (!content) return problem;
        std::vector<std::u32string> words;
        for (const auto& [number, line] : content->data) {
            std::vector<std::u32string> some;
            std::string error;
            if (!parseWords(line, some, error)) return Outcome::refused("line " + std::to_string(number) + ": " + error);
            words.insert(words.end(), some.begin(), some.end());
        }
        return replace(words, "");
    }

protected:
    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        std::vector<std::u32string> words;
        std::string error;
        const std::string& input = arguments.at(0).text;
        const bool all = operation == "prefix" && input.find_first_not_of(" \t\r\n") == std::string::npos;
        if (all) words.emplace_back();
        else if (!parseWords(input, words, error)) return Outcome::refused(error);
        if (operation == "insert") return insert(words);
        if (words.size() != 1) return Outcome::refused("enter only one word");
        const std::u32string& word = words[0];
        if (operation == "prefix") return list(word);
        return search(word, operation == "remove");
    }

private:
    static int idOf(int node) { return node + 1; }

    // Combining marks need something to stand on.
    static std::string shown(char32_t c) {
        const std::string text = encodeUtf8(c);
        return c >= 0x300 && c <= 0x36F ? "\xE2\x97\x8C" + text : text;
    }
    static std::string shortened(const std::u32string& word) {
        constexpr std::size_t most = 40;
        return "\"" + encodeUtf8(word.substr(0, most)) + (word.size() > most ? "...\"" : "\"");
    }
    static std::string joined(const std::vector<std::u32string>& words, const std::string& between) {
        std::string text;
        for (std::size_t i = 0; i < words.size(); ++i) text += (i > 0 ? between : "") + encodeUtf8(words[i]);
        return text;
    }
    static std::string listed(const std::vector<std::u32string>& words) {
        std::string text;
        for (std::size_t i = 0; i < words.size() && i < 200; ++i)
            text += (i > 0 ? ", " : "") + (words[i].size() > 40 ? shortened(words[i]) : encodeUtf8(words[i]));
        return text + (words.size() > 200 ? ", ..." : "");
    }

    bool parseWords(const std::string& text, std::vector<std::u32string>& words, std::string& error) const {
        std::u32string decoded;
        if (decodeUtf8(text, decoded) != kUtf8Good) {
            error = "this is no valid UTF-8 text";
            return false;
        }
        words.clear();
        std::u32string word;
        for (std::size_t i = 0; i <= decoded.size(); ++i) {
            const char32_t c = i < decoded.size() ? decoded[i] : U',';
            const bool space = c == U' ' || (c >= 9 && c <= 13) || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A);
            if (c == U',' || space) {
                if (word.empty()) continue;
                words.push_back(fold_(word)); // this can make a word longer
                word.clear();
                if (words.back().size() > kLongestWord) {
                    error = "a word can have " + std::to_string(kLongestWord) + " characters at most";
                    return false;
                }
                continue;
            }
            // Characters that cannot be seen would make two different words look the same.
            if (c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) ||
                (c >= 0x2060 && c <= 0x2069) || c == 0xFEFF) {
                error = "the text has a character that cannot be seen";
                return false;
            }
            word += c;
        }
        if (words.empty()) error = "enter a word first";
        return !words.empty();
    }

    Outcome replace(const std::vector<std::u32string>& words, const std::string& message) {
        TrieState next;
        for (const std::u32string& word : words) {
            next.trie.insert(word);
            if (static_cast<std::size_t>(next.trie.nodeCount()) > kMostElements)
                return Outcome::refused("these words need more than " + std::to_string(kMostElements) + " nodes");
        }
        change(std::move(next));
        return Outcome::success(message.empty() ? "Loaded: " + countText() + "." : message);
    }

    Outcome insert(const std::vector<std::u32string>& words) {
        TrieState next = state_;
        std::vector<std::u32string> added;
        std::vector<std::u32string> known;
        for (const std::u32string& word : words) {
            (next.trie.insert(word) ? added : known).push_back(word);
            if (static_cast<std::size_t>(next.trie.nodeCount()) > kMostElements)
                return Outcome::refused("the trie would get too large");
        }
        if (added.empty()) return Outcome::refused("already in the trie: " + listed(known));
        const int nodes = next.trie.nodeCount() - state_.trie.nodeCount();
        change(std::move(next));
        Outcome outcome = Outcome::success("Inserted: " + listed(added) + ", with " +
                                           plural(static_cast<std::size_t>(nodes), "new node") + "." +
                                           (known.empty() ? "" : " Already there: " + listed(known) + "."));
        if (added.size() == 1) outcome.animation = walkOver(added[0]);
        return outcome;
    }

    Animation walkOver(const std::u32string& word) const {
        std::vector<int> ids;
        for (const int node : state_.trie.wayOf(word)) ids.push_back(idOf(node));
        return walk(std::make_shared<Picture>(picture()), ids, [word](std::size_t i) {
            return "Character " + std::to_string(i + 1) + ": " + shown(word[i]) + ".";
        });
    }

    Outcome search(const std::u32string& word, bool remove) {
        const std::string name = shortened(word);
        const std::vector<int> way = state_.trie.wayOf(word);
        Animation animation;
        if (!way.empty()) animation = walkOver(word);
        Outcome outcome;
        if (!state_.trie.contains(word)) {
            const std::size_t longer = state_.trie.wordsWith(word).size();
            outcome = Outcome::refused(name + " is no word in the trie" +
                                       (longer > 0 ? ", only the beginning of " + plural(longer, "word") : ""));
        } else if (remove) {
            TrieState next = state_;
            next.trie.remove(word);
            const int nodes = state_.trie.nodeCount() - next.trie.nodeCount();
            change(std::move(next));
            outcome = Outcome::success("Removed: " + name + ", with " + plural(static_cast<std::size_t>(nodes), "node") + ".");
        } else {
            outcome = Outcome::success(name + " is a word in the trie.");
            outcome.marks = {{idOf(way.back()), Mark::Found, "found"}};
        }
        outcome.animation = std::move(animation);
        return outcome;
    }

    Outcome list(const std::u32string& prefix) {
        const std::vector<std::u32string> words = state_.trie.wordsWith(prefix);
        if (words.empty())
            return Outcome::refused(prefix.empty() ? "the trie is empty" : "no word begins with " + shortened(prefix));
        Outcome outcome = Outcome::success(
            (prefix.empty() ? "All " + plural(words.size(), "word") : plural(words.size(), "word") + " with the beginning " + shortened(prefix)) +
            ": " + listed(words) + ".");
        if (!prefix.empty()) outcome.animation = walkOver(prefix);
        for (std::size_t i = 0; i < words.size(); ++i)
            outcome.marks.push_back({idOf(state_.trie.wayOf(words[i]).back()), Mark::Found, std::to_string(i + 1)});
        return outcome;
    }

    FoldCase fold_;
};

} // namespace

std::unique_ptr<Page> makeHeapPage(TextWidth width) { return std::make_unique<HeapPage>(std::move(width)); }
std::unique_ptr<Page> makeSearchTreePage(TextWidth width) { return std::make_unique<SearchTreePage>(std::move(width)); }
std::unique_ptr<Page> makeTriePage(TextWidth width, FoldCase fold) {
    return std::make_unique<TriePage>(std::move(width), std::move(fold));
}

} // namespace algo
