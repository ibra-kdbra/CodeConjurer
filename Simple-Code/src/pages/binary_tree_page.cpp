// The page for operations on any binary tree.
#include <algorithm>
#include <random>

#include "pages/page.hpp"
#include "structures/binary_tree.hpp"

namespace algo {
namespace {

struct BinaryTreeState {
    BinaryTree tree;
};

class BinaryTreePage : public StatePage<BinaryTreeState> {
public:
    using StatePage::StatePage;

    std::string kind() const override { return "binary-tree"; }
    std::string title() const override { return "Binary tree"; }
    std::string fieldTitle() const override { return "Tree"; }
    std::string fieldHint() const override { return "values by level, null for a missing child: 9,4,12,null,6,10"; }
    const std::vector<Operation>& operations() const override {
        static const std::vector<Operation> all{
            {"show", "Show tree", "Use the text in the field as the tree", true, {}, false},
            {"sorted", "Sorted list to tree", "Build a balanced search tree from the ascending list in the field", true,
             {}, false},
            {"facts", "Facts", "Number of nodes, height, sum, orders, search tree, balanced", false, {}, false},
            {"diameter", "Diameter", "Edges on the longest way between two nodes", false, {}, false},
            {"split", "Equal split", "Cut one edge so that both parts have the same sum", false, {}, false},
            {"flatten", "Flatten", "Make a chain of right children in pre-order", false, {}, false},
            {"mirror", "Mirror", "Exchange left and right everywhere", false, {}, false},
            {"ancestor-climb", "Ancestor (climbing)",
             "Lowest common ancestor: go up from both nodes until they meet", false, {"First node", "Second node"}, true},
            {"ancestor-count", "Ancestor (counting)",
             "Lowest common ancestor: the lowest part that has both nodes", false, {"First node", "Second node"}, true},
            {"distance", "Distance", "Edges between two nodes", false, {"First node", "Second node"}, true},
            {"range", "Values in range", "Nodes with a value between two limits", false, {"One limit", "Other limit"},
             false},
            {"shared", "Shared values", "Sum of the values that also occur in a second tree, or in the part below a node",
             false, {"Second tree"}, true}};
        return all;
    }
    bool selectsNodes() const override { return true; }
    std::size_t count() const override { return static_cast<std::size_t>(state_.tree.size()); }
    std::string countText() const override {
        return plural(count(), "node") + ", height " + std::to_string(state_.tree.height()) +
               " (nodes on the longest way down)";
    }
    std::string asText() const override { return state_.tree.toText(); }

    Picture picture() const override {
        Picture picture;
        const BinaryTree& tree = state_.tree;
        if (tree.empty()) {
            addLabel(picture, width_, 0, 0, "The tree is empty.");
            return picture;
        }
        TreeShape shape;
        shape.root = tree.root();
        for (int i = 0; i < tree.size(); ++i) {
            const BinaryTree::Node& node = tree.node(i);
            shape.nodes.push_back(valueNode(width_, {node.value, node.id}, Shape::Circle));
            shape.children.push_back({node.left, node.right});
        }
        placeBinaryTree(picture, std::move(shape), 0, 0);
        return picture;
    }

    Outcome example() override { return use("8,-3,5,7,null,null,2,4", "Example: a tree with six nodes."); }
    Outcome random(std::uint64_t seed) override {
        // Each new node goes to a free place that is chosen by chance.
        std::mt19937_64 engine(seed);
        const std::vector<std::int64_t> values = randomValues(seed + 1, 12, true);
        std::string text = std::to_string(values[0]);
        std::size_t used = 1;
        std::size_t open = 2;
        while (used < values.size()) {
            const bool node = engine() % 3 != 0 || open == 1;
            text += node ? "," + std::to_string(values[used]) : ",null";
            used += node ? 1 : 0;
            open += node ? 1 : 0;
            open -= node ? 0 : 1;
        }
        return use(text, "A random tree from the seed " + std::to_string(seed) + ".");
    }
    Outcome clear() override {
        change({});
        return Outcome::success("The tree was cleared.");
    }

    // The plain notation, so that other programs can use the file as well.
    std::string save() const override { return "# algoview 1 " + kind() + "\n" + asText() + "\n"; }
    Outcome load(const std::string& text, bool markdown) override {
        if (!markdown) {
            if (const std::string wrong = firstLineProblem(text); !wrong.empty()) return Outcome::refused(wrong);
            Outcome problem;
            if (guessKind(text) != kind() && !readFile(text, kind(), problem)) return problem;
        }
        // The lines are kept, comments become empty, so a position still belongs to its line.
        std::vector<std::string> lines(1);
        for (std::size_t i = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; i < text.size(); ++i) {
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
            if (text[i] == '\n' || text[i] == '\r') lines.emplace_back();
            else lines.back() += text[i];
        }
        std::string all;
        for (std::string& line : lines) {
            const std::size_t begin = line.find_first_not_of(" \t");
            if (begin == std::string::npos || line.compare(begin, 2, "# ") == 0) line.clear();
            TreeError error;
            if (markdown && !line.empty()) {
                const auto tree = BinaryTree::parse(line, error);
                if (tree && !tree->empty()) return use(line, "");
            }
            all += line + "\n";
        }
        if (markdown) return Outcome::refused("no line of this file is a tree");
        if (all.find_first_not_of(" \t\n") == std::string::npos)
            return Outcome::refused("this file has no tree; an empty tree is written as null");
        TreeError error;
        if (BinaryTree::parse(all, error)) return use(all, "");
        const std::size_t end = std::min(error.position - 1, all.size());
        const auto line = std::count(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(end), '\n') + 1;
        const std::size_t before = end == 0 ? std::string::npos : all.rfind('\n', end - 1);
        const std::size_t column = before == std::string::npos ? end + 1 : end - before;
        return Outcome::refused("line " + std::to_string(line) + ", character " + std::to_string(column) + ": " +
                                error.message);
    }

protected:
    Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) override {
        const BinaryTree& tree = state_.tree;
        if (operation == "show") {
            Outcome outcome = use(arguments.at(0).text, "");
            outcome.keepInput = true;
            return outcome;
        }
        if (operation == "sorted") return fromSorted(arguments.at(0).text);
        if (operation == "facts") return facts();
        if (tree.empty()) return Outcome::refused("the tree is empty");

        if (operation == "diameter") {
            const std::vector<int> way = tree.longestWay();
            Outcome outcome = Outcome::success("The diameter is " + plural(way.size() - 1, "edge") + ": " + wayText(way) + ".");
            outcome.marks = numbered(way);
            return outcome;
        }
        if (operation == "split") return split();
        if (operation == "flatten") {
            change({tree.flattened()});
            return Outcome::success("Flattened to a chain in pre-order: " +
                                    valueText(state_.tree.values(state_.tree.preOrder()), 200) + ".");
        }
        if (operation == "mirror") {
            change({tree.mirrored()});
            return Outcome::success("Left and right were exchanged everywhere.");
        }
        if (operation == "range") return range(arguments.at(0).text, arguments.at(1).text);
        if (operation == "shared") return shared(arguments.at(0));

        std::string note;
        std::string error;
        const int a = pick(arguments.at(0), note, error);
        const int b = pick(arguments.at(1), note, error);
        if (!error.empty()) return Outcome::refused(error);
        const std::string names = std::to_string(tree.node(a).value) + " and " + std::to_string(tree.node(b).value);
        if (operation == "distance") {
            const std::vector<int> way = tree.way(a, b);
            Outcome outcome = Outcome::success("The distance of " + names + " is " + plural(way.size() - 1, "edge") +
                                               ": " + wayText(way) + "." + note);
            outcome.marks = numbered(way);
            return outcome;
        }
        return ancestor(a, b, operation == "ancestor-climb", names, note);
    }

private:
    int idOf(int node) const { return state_.tree.node(node).id; }

    // Shows a tree with nodes that were never there before, so a node that was chosen in an
    // older tree does not stand for one of the new nodes.
    void showNew(BinaryTree tree) {
        tree.numberFrom(nextId_);
        nextId_ += tree.size();
        change({std::move(tree)});
    }

    std::vector<NodeMark> numbered(const std::vector<int>& nodes) const {
        std::vector<NodeMark> marks;
        for (std::size_t i = 0; i < nodes.size(); ++i)
            marks.push_back({idOf(nodes[i]), Mark::Found, std::to_string(i)});
        return marks;
    }
    std::string wayText(const std::vector<int>& way) const {
        std::string text;
        for (std::size_t i = 0; i < way.size() && i < 50; ++i)
            text += (i > 0 ? " - " : "") + std::to_string(state_.tree.node(way[i]).value);
        return text + (way.size() > 50 ? " - ..." : "");
    }

    Outcome use(const std::string& text, const std::string& message) {
        TreeError error;
        std::optional<BinaryTree> tree = BinaryTree::parse(text, error);
        if (!tree) return Outcome::refused("character " + std::to_string(error.position) + ": " + error.message);
        if (static_cast<std::size_t>(tree->size()) > kMostElements)
            return Outcome::refused("a tree can have " + std::to_string(kMostElements) + " nodes at most");
        showNew(std::move(*tree));
        return Outcome::success(message.empty() ? "The tree has " + countText() + "." : message);
    }

    Outcome fromSorted(const std::string& text) {
        std::vector<std::int64_t> values;
        std::string error;
        if (!parseValues(text, values, error)) return Outcome::refused(error);
        std::vector<std::int64_t> sorted = values;
        std::sort(sorted.begin(), sorted.end());
        if (sorted != values) {
            const auto wrong = std::is_sorted_until(values.begin(), values.end());
            Outcome outcome = Outcome::refused("the list is not sorted: " + std::to_string(*wrong) + " comes after " +
                                               std::to_string(*(wrong - 1)));
            std::string list;
            for (const std::int64_t value : sorted) list += (list.empty() ? "" : ",") + std::to_string(value);
            Offer offer;
            offer.title = "Sort it";
            offer.operation = "sorted";
            offer.arguments = {{list, std::nullopt}};
            outcome.offer = offer;
            return outcome;
        }
        const auto twice = std::adjacent_find(values.begin(), values.end());
        showNew(BinaryTree::fromSorted(values));
        return Outcome::success("A balanced tree with " + countText() + "." +
                                (twice == values.end() ? "" : " It is no strict search tree, because " +
                                                                  std::to_string(*twice) + " occurs more than once."));
    }

    Outcome facts() const {
        const BinaryTree& tree = state_.tree;
        const auto order = [&](const std::vector<int>& nodes) { return valueText(tree.values(nodes), 200); };
        std::string text = "Nodes: " + std::to_string(tree.size()) + "\nHeight: " + std::to_string(tree.height()) +
                           " (nodes on the longest way down)\nSum: " + tree.sum().toString() +
                           "\nSearch tree: " + (tree.isSearchTree() ? "yes" : "no") +
                           "\nBalanced: " + (tree.isBalanced() ? "yes" : "no");
        if (!tree.empty())
            text += "\nPre-order: " + order(tree.preOrder()) + "\nIn-order: " + order(tree.inOrder()) +
                    "\nPost-order: " + order(tree.postOrder()) + "\nBy level: " + order(tree.levelOrder());
        return Outcome::success(text);
    }

    Outcome split() const {
        const BinaryTree& tree = state_.tree;
        const int cut = tree.equalCut();
        const std::string total = tree.sum().toString();
        if (cut == BinaryTree::kNone)
            return Outcome::success("No cut leaves two parts with the same sum. The sum of all values is " + total + ".");
        std::vector<bool> below(count(), false);
        std::vector<NodeMark> marks;
        // Parents come before their children, so each node only has to look at its parent.
        for (const int node : tree.levelOrder()) {
            const int parent = tree.node(node).parent;
            const bool lower = node == cut || (parent != BinaryTree::kNone && below[static_cast<std::size_t>(parent)]);
            below[static_cast<std::size_t>(node)] = lower;
            marks.push_back({idOf(node), lower ? Mark::Second : Mark::First, lower ? "2" : "1"});
        }
        Outcome outcome = Outcome::success("Cut above " + std::to_string(tree.node(cut).value) + ": both parts have the sum " +
                                           tree.subtree(cut).sum().toString() + ".");
        outcome.marks = std::move(marks);
        return outcome;
    }

    Outcome range(const std::string& first, const std::string& second) const {
        std::int64_t low = 0;
        std::int64_t high = 0;
        std::string error;
        if (!parseValue(first, low, error) || !parseValue(second, high, error)) return Outcome::refused(error);
        if (low > high) std::swap(low, high);
        const std::vector<int> nodes = state_.tree.inRange(low, high);
        Outcome outcome = Outcome::success(plural(nodes.size(), "node") + " with a value from " + std::to_string(low) +
                                           " to " + std::to_string(high) +
                                           (nodes.empty() ? "." : ": " + valueText(state_.tree.values(nodes), 100) + "."));
        for (const int node : nodes) outcome.marks.push_back({idOf(node), Mark::Found, ""});
        return outcome;
    }

    Outcome shared(const Argument& argument) const {
        BinaryTree second;
        std::string name = "the second tree";
        if (argument.node) {
            const int node = nodeOf(*argument.node);
            if (node == BinaryTree::kNone) return Outcome::refused("this node is not there any more");
            second = state_.tree.subtree(node);
            name = "the part below " + std::to_string(state_.tree.node(node).value);
        } else {
            TreeError error;
            const std::optional<BinaryTree> parsed = BinaryTree::parse(argument.text, error);
            if (!parsed)
                return Outcome::refused("second tree, character " + std::to_string(error.position) + ": " + error.message);
            second = *parsed;
        }
        const std::vector<int> nodes = state_.tree.sharedWith(second);
        Wide sum;
        for (const int node : nodes) sum += Wide(state_.tree.node(node).value);
        Outcome outcome = Outcome::success(plural(nodes.size(), "node") + (nodes.size() == 1 ? " has" : " have") +
                                           " a value that also occurs in " + name + ". Their sum is " + sum.toString() +
                                           ", modulo 1000000007: " + std::to_string(moduloLargePrime(sum)) + ".");
        for (const int node : nodes) outcome.marks.push_back({idOf(node), Mark::Found, ""});
        return outcome;
    }

    Outcome ancestor(int a, int b, bool climb, const std::string& names, const std::string& note) const {
        const BinaryTree& tree = state_.tree;
        const int top = climb ? tree.ancestorByClimbing(a, b) : tree.ancestorByCounting(a, b);
        Outcome outcome = Outcome::success("The lowest common ancestor of " + names + " is " +
                                           std::to_string(tree.node(top).value) + "." + note);
        outcome.marks = {{idOf(a), Mark::First, "A"}, {idOf(b), Mark::Second, "B"}, {idOf(top), Mark::Found, "found"}};
        if (climb) {
            const std::vector<int> way = tree.way(a, b);
            std::vector<int> ids;
            std::vector<std::int64_t> values;
            // From both ends towards the common ancestor.
            const auto turn = std::find(way.begin(), way.end(), top);
            for (auto node = way.begin(); node != turn; ++node) ids.push_back(idOf(*node)), values.push_back(tree.node(*node).value);
            for (auto node = way.end(); node != turn;) {
                --node;
                ids.push_back(idOf(*node));
                values.push_back(tree.node(*node).value);
            }
            outcome.animation = walk(std::make_shared<Picture>(picture()), std::move(ids),
                                     [values](std::size_t i) { return "Climbing: at " + std::to_string(values[i]) + "."; });
        }
        return outcome;
    }

    int nodeOf(int id) const {
        for (int i = 0; i < state_.tree.size(); ++i)
            if (idOf(i) == id) return i;
        return BinaryTree::kNone;
    }
    // The node that an answer means. Fills `error` if there is none, and `note` if it was a choice.
    int pick(const Argument& argument, std::string& note, std::string& error) const {
        if (!error.empty()) return BinaryTree::kNone;
        if (argument.node) {
            const int node = nodeOf(*argument.node);
            if (node == BinaryTree::kNone) error = "this node is not there any more";
            return node;
        }
        std::int64_t value = 0;
        if (!parseValue(argument.text, value, error)) return BinaryTree::kNone;
        int number = 0;
        const int node = state_.tree.find(value, &number);
        if (node == BinaryTree::kNone) error = std::to_string(value) + " is not in the tree";
        const std::string text = " " + std::to_string(value) + " occurs " + std::to_string(number) +
                                 " times; the first one by level was taken.";
        if (number > 1 && note.find(text) == std::string::npos) note += text;
        return node;
    }

    int nextId_ = 1;
};

} // namespace

std::unique_ptr<Page> makeBinaryTreePage(TextWidth width) { return std::make_unique<BinaryTreePage>(std::move(width)); }

} // namespace algo
