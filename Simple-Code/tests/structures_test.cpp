// The data structures, compared with those of the standard library and with simple methods.
#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <list>
#include <map>
#include <set>

#include "random.hpp"
#include "structures/binary_tree.hpp"
#include "structures/heap.hpp"
#include "structures/linked_list.hpp"
#include "structures/ring_queue.hpp"
#include "structures/search_tree.hpp"
#include "structures/trie.hpp"
#include "structures/two_stack_queue.hpp"

using namespace algo;

namespace {

using Values = std::vector<std::int64_t>;

BinaryTree tree(const std::string& text) {
    TreeError error;
    const auto result = BinaryTree::parse(text, error);
    EXPECT_TRUE(result) << text << ": " << error.message;
    return result.value_or(BinaryTree());
}

std::string errorOf(const std::string& text) {
    TreeError error;
    if (BinaryTree::parse(text, error)) return "no error";
    return std::to_string(error.position) + ": " + error.message;
}

std::string randomTreeText(Random& random, int most, int range) {
    const int size = random.integer(1, most);
    std::string text = std::to_string(random.integer(-range, range));
    for (int used = 1, open = 2; used < size;) {
        const bool node = open == 1 || random.integer(0, 2) > 0;
        text += node ? "," + std::to_string(random.integer(-range, range)) : ",null";
        used += node ? 1 : 0;
        open += node ? 1 : -1;
    }
    return text;
}

// Edges between all pairs, by Floyd and Warshall.
std::vector<std::vector<int>> allDistances(const BinaryTree& t) {
    const std::size_t n = static_cast<std::size_t>(t.size());
    std::vector<std::vector<int>> d(n, std::vector<int>(n, 1000));
    for (std::size_t i = 0; i < n; ++i) {
        d[i][i] = 0;
        const int parent = t.node(static_cast<int>(i)).parent;
        if (parent != BinaryTree::kNone) d[i][static_cast<std::size_t>(parent)] = d[static_cast<std::size_t>(parent)][i] = 1;
    }
    for (std::size_t k = 0; k < n; ++k)
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < n; ++j) d[i][j] = std::min(d[i][j], d[i][k] + d[k][j]);
    return d;
}

bool isAbove(const BinaryTree& t, int above, int node) {
    for (; node != BinaryTree::kNone; node = t.node(node).parent)
        if (node == above) return true;
    return false;
}

// The indices that belong together must do so in both directions.
void expectSound(const BinaryTree& t) {
    int children = 0;
    for (int i = 0; i < t.size(); ++i)
        for (const int child : {t.node(i).left, t.node(i).right})
            if (child != BinaryTree::kNone) {
                ++children;
                ASSERT_EQ(t.node(child).parent, i);
            }
    ASSERT_EQ(children, std::max(0, t.size() - 1));
    ASSERT_EQ(static_cast<int>(t.levelOrder().size()), t.size());
}

} // namespace

TEST(RingQueue, UsesThePlaceThatBecameFree) {
    RingQueue<int> queue(3);
    EXPECT_TRUE(queue.enqueue(1) && queue.enqueue(2) && queue.enqueue(3));
    EXPECT_FALSE(queue.enqueue(4));
    EXPECT_EQ(queue.dequeue(), 1);
    EXPECT_FALSE(queue.at(0).has_value());
    EXPECT_TRUE(queue.enqueue(4));
    EXPECT_EQ(queue.at(0), 4);
    EXPECT_EQ(queue.rearPlace(), 0u);
    EXPECT_EQ(queue.dequeue(), 2);
    EXPECT_EQ(queue.dequeue(), 3);
    EXPECT_EQ(queue.dequeue(), 4);
    EXPECT_EQ(queue.dequeue(), std::nullopt);
}

TEST(Queues, BehaveLikeADeque) {
    Random random(1);
    for (int round = 0; round < 200; ++round) {
        const std::size_t capacity = static_cast<std::size_t>(random.integer(1, 9));
        RingQueue<int> ring(capacity, static_cast<std::size_t>(random.integer(0, 20)));
        TwoStackQueue<int> stacks;
        std::deque<int> expected;
        for (int step = 0; step < 60; ++step) {
            if (random.integer(0, 1) == 1) {
                const int value = random.integer(-9, 9);
                const bool fits = expected.size() < capacity;
                ASSERT_EQ(ring.enqueue(value), fits);
                if (fits) {
                    stacks.enqueue(value);
                    expected.push_back(value);
                }
            } else {
                std::optional<int> oldest;
                if (!expected.empty()) {
                    oldest = expected.front();
                    expected.pop_front();
                }
                ASSERT_EQ(ring.dequeue(), oldest);
                ASSERT_EQ(stacks.dequeue(), oldest);
            }
            const std::vector<int> content(expected.begin(), expected.end());
            ASSERT_EQ(ring.values(), content);
            ASSERT_EQ(stacks.values(), content);
            ASSERT_EQ(ring.size(), content.size());
        }
    }
}

TEST(TwoStackQueue, MovesOnlyWhenTheOutputIsEmpty) {
    TwoStackQueue<int> queue;
    for (const int value : {1, 2, 3}) queue.enqueue(value);
    EXPECT_EQ(queue.dequeue(), 1);
    EXPECT_EQ(queue.output(), (std::vector<int>{3, 2})); // 2 is on top
    queue.enqueue(4);
    EXPECT_EQ(queue.input(), (std::vector<int>{4}));
    EXPECT_EQ(queue.values(), (std::vector<int>{2, 3, 4}));
}

TEST(HeapStructure, FollowsTheExample) {
    Heap<int> heap;
    for (const int value : {14, 3, 9, 27, 1}) heap.insert(value);
    EXPECT_EQ(heap.elements(), (std::vector<int>{1, 3, 9, 27, 14}));
    EXPECT_EQ(heap.extract(), 1);
    EXPECT_EQ(heap.elements(), (std::vector<int>{3, 14, 9, 27}));
}

TEST(HeapStructure, GivesTheValuesInOrder) {
    Random random(2);
    for (int round = 0; round < 500; ++round) {
        Values values = random.list(random.size(0, 30), -9, 9);
        Heap<std::int64_t, std::greater<>> built(values, std::greater<>());
        Heap<std::int64_t, std::greater<>> grown;
        for (const std::int64_t value : values) grown.insert(value);
        std::sort(values.begin(), values.end(), std::greater<>());
        for (const std::int64_t value : values) {
            const auto& places = grown.elements();
            for (std::size_t i = 1; i < places.size(); ++i) ASSERT_GE(places[(i - 1) / 2], places[i]);
            ASSERT_EQ(built.extract(), value);
            ASSERT_EQ(grown.extract(), value);
        }
        ASSERT_EQ(built.extract(), std::nullopt);
        ASSERT_EQ(grown.size(), 0u);
    }
}

TEST(LinkedListStructure, BehavesLikeAStandardList) {
    Random random(3);
    for (int round = 0; round < 300; ++round) {
        LinkedList<int> list;
        std::list<int> expected;
        for (int step = 0; step < 50; ++step) {
            const int value = random.integer(0, 99);
            const int position = expected.empty() ? 0 : random.integer(0, static_cast<int>(expected.size()) - 1);
            int before = LinkedList<int>::kNone;
            int node = list.first();
            for (int i = 0; i < position; ++i) before = node, node = list.next(node);
            const auto place = std::next(expected.begin(), position);
            switch (random.integer(0, 5)) {
            case 0: list.addFront(value); expected.push_front(value); break;
            case 1: list.addBack(value); expected.push_back(value); break;
            case 2:
                if (expected.empty()) break;
                list.addAfter(node, value);
                expected.insert(std::next(place), value);
                break;
            case 3: list.reverse(); expected.reverse(); break;
            default:
                if (expected.empty()) break;
                list.removeAfter(before);
                expected.erase(place);
            }
            ASSERT_EQ(list.values(), std::vector<int>(expected.begin(), expected.end()));
            ASSERT_EQ(list.size(), static_cast<int>(expected.size()));
        }
    }
}

TEST(SearchTreeStructure, FollowsTheExample) {
    SearchTree t;
    int id = 0;
    for (const int value : {40, 25, 60, 10, 33, 50}) EXPECT_TRUE(t.insert(value, id++));
    EXPECT_FALSE(t.insert(33, id));
    const auto values = [&](const std::vector<int>& nodes) {
        Values result;
        for (const int node : nodes) result.push_back(t.node(node).value);
        return result;
    };
    EXPECT_EQ(values(t.preOrder()), (Values{40, 25, 10, 33, 60, 50}));
    EXPECT_EQ(values(t.inOrder()), (Values{10, 25, 33, 40, 50, 60}));
    EXPECT_EQ(values(t.postOrder()), (Values{10, 33, 25, 50, 60, 40}));
    EXPECT_EQ(values(t.levelOrder()), (Values{40, 25, 60, 10, 33, 50}));
    EXPECT_EQ(t.height(), 3);
    EXPECT_TRUE(t.remove(40)); // two children: 50 takes the place
    EXPECT_EQ(values(t.preOrder()), (Values{50, 25, 10, 33, 60}));
}

TEST(SearchTreeStructure, BehavesLikeASet) {
    Random random(4);
    for (int round = 0; round < 300; ++round) {
        SearchTree t;
        std::map<std::int64_t, int> expected; // value and id
        for (int step = 0; step < 80; ++step) {
            const std::int64_t value = random.integer(-12, 12);
            if (random.integer(0, 1) == 1) {
                ASSERT_EQ(t.insert(value, step), expected.emplace(value, step).second);
            } else {
                ASSERT_EQ(t.remove(value), expected.erase(value) == 1);
            }
            ASSERT_EQ(t.size(), static_cast<int>(expected.size()));
            ASSERT_EQ(t.contains(value), expected.count(value) == 1);
            std::map<std::int64_t, int> content;
            Values order;
            for (const int node : t.inOrder()) {
                content[t.node(node).value] = t.node(node).id;
                order.push_back(t.node(node).value);
            }
            ASSERT_EQ(content, expected); // the id stays with its value
            ASSERT_TRUE(std::is_sorted(order.begin(), order.end()));
            ASSERT_EQ(t.preOrder().size(), order.size());
            ASSERT_EQ(t.postOrder().size(), order.size());
        }
    }
}

TEST(TrieStructure, FollowsTheExample) {
    Trie trie;
    for (const auto* word : {U"car", U"care", U"cat", U"dog"}) EXPECT_TRUE(trie.insert(word));
    EXPECT_FALSE(trie.insert(U"car"));
    EXPECT_FALSE(trie.insert(U""));
    EXPECT_EQ(trie.wordCount(), 4);
    EXPECT_EQ(trie.nodeCount(), 8);
    EXPECT_EQ(trie.wordsWith(U"ca"), (std::vector<std::u32string>{U"car", U"care", U"cat"}));
    EXPECT_FALSE(trie.contains(U"ca"));
    EXPECT_TRUE(trie.wordsWith(U"cb").empty());
    EXPECT_TRUE(trie.remove(U"car"));
    EXPECT_EQ(trie.nodeCount(), 8); // care still needs them
    EXPECT_TRUE(trie.remove(U"care"));
    EXPECT_EQ(trie.nodeCount(), 6);
}

TEST(TrieStructure, BehavesLikeASet) {
    Random random(5);
    for (int round = 0; round < 200; ++round) {
        Trie trie;
        std::set<std::u32string> expected;
        for (int step = 0; step < 60; ++step) {
            std::u32string word;
            for (int i = random.integer(1, 4); i > 0; --i) word += U"ab\x00E4"[random.integer(0, 2)];
            if (random.integer(0, 2) > 0) {
                ASSERT_EQ(trie.insert(word), expected.insert(word).second);
            } else {
                ASSERT_EQ(trie.remove(word), expected.erase(word) == 1);
            }
            ASSERT_EQ(trie.wordsWith({}), std::vector<std::u32string>(expected.begin(), expected.end()));
            std::set<std::u32string> beginnings;
            std::vector<std::u32string> same;
            for (const std::u32string& known : expected) {
                for (std::size_t length = 1; length <= known.size(); ++length) beginnings.insert(known.substr(0, length));
                if (known.compare(0, 1, word, 0, 1) == 0) same.push_back(known);
            }
            ASSERT_EQ(trie.nodeCount(), static_cast<int>(beginnings.size()));
            ASSERT_EQ(trie.wordsWith(word.substr(0, 1)), same);
        }
    }
}

// -- Binary trees ------------------------------------------------------------------------

TEST(BinaryTreeText, IsReadInAllItsForms) {
    for (const char* text : {"9,4,12,null,6,10", " 9 , 4,12, NULL ,6,\t10 ", "[9,4,12,#,6,10]", "[ 9,4,12,Null,6,10,null,null ]\n",
                             "+9,4,12,null,\r\n6,10"})
        EXPECT_EQ(tree(text).toText(), "9,4,12,null,6,10") << text;
    for (const char* text : {"", "  ", "null", "#", "[]", "[ ]", "null,null"}) EXPECT_TRUE(tree(text).empty()) << text;
    EXPECT_EQ(tree("").toText(), "null");
    EXPECT_EQ(tree("9223372036854775807,-9223372036854775808").toText(), "9223372036854775807,-9223372036854775808");
}

TEST(BinaryTreeText, HasErrorsWithTheirPosition) {
    EXPECT_EQ(errorOf("null,7"), "6: value 7 has no parent");
    EXPECT_EQ(errorOf("1,null,null,7"), "13: value 7 has no parent");
    EXPECT_EQ(errorOf("1,,2"), "3: a value is missing");
    EXPECT_EQ(errorOf("1,"), "3: a value is missing");
    EXPECT_EQ(errorOf(","), "1: a value is missing");
    EXPECT_EQ(errorOf("1, abc"), "4: \"abc\" is not a whole number");
    EXPECT_EQ(errorOf("1,2.5"), "3: \"2.5\" is not a whole number");
    EXPECT_EQ(errorOf("9223372036854775808"), "1: \"9223372036854775808\" has more than 64 bits");
    EXPECT_EQ(errorOf("[1,2"), "5: the closing bracket ] is missing");
    EXPECT_EQ(errorOf("1,2]"), "3: \"2]\" is not a whole number");
    EXPECT_EQ(errorOf("["), "2: the closing bracket ] is missing");
    EXPECT_EQ(errorOf("1,\xC3\xA4\t\xC3\xA4"), "3: \"\xC3\xA4?\xC3\xA4\" is not a whole number");
    // A long text is not cut inside of a character.
    std::string letters = "a";
    for (int i = 0; i < 20; ++i) letters += "\xC3\xA4";
    EXPECT_EQ(errorOf(letters), "1: \"" + letters.substr(0, 29) + "...\" is not a whole number");
}

TEST(BinaryTreeOperations, FollowTheTable) {
    struct Case {
        const char* text;
        std::size_t diameter;
        const char* cut; // value below the cut
    };
    for (const Case& c : {Case{"9,4,12,null,6,10", 4, ""}, {"2,5,3,null,null,1,1", 3, ""}, {"10,3,5,null,null,1,4", 3, ""},
                          {"8,-3,5,7,null,null,2,4", 5, ""}, {"6,1,5", 2, ""}, {"3,1,4", 2, "4"}, {"7", 0, ""}}) {
        const BinaryTree t = tree(c.text);
        EXPECT_EQ(t.longestWay().size(), c.diameter + 1) << c.text;
        const int cut = t.equalCut();
        EXPECT_EQ(cut == BinaryTree::kNone ? "" : std::to_string(t.node(cut).value), c.cut) << c.text;
    }
    const BinaryTree t = tree("8,-3,5,7,null,null,2,4");
    EXPECT_EQ(t.values(t.preOrder()), (Values{8, -3, 7, 4, 5, 2}));
    EXPECT_EQ(t.values(t.inOrder()), (Values{4, 7, -3, 8, 5, 2}));
    EXPECT_EQ(t.values(t.postOrder()), (Values{4, 7, -3, 2, 5, 8}));
    EXPECT_EQ(t.mirrored().toText(), "8,5,-3,2,null,null,7,null,null,null,4");
    EXPECT_EQ(t.find(99), BinaryTree::kNone);
    EXPECT_EQ(tree("9,4,12,null,6,10").flattened().toText(), "9,null,4,null,6,null,12,null,10");
    EXPECT_EQ(tree("9,4,12,null,6,10").mirrored().toText(), "9,12,4,null,10,6");

    const BinaryTree range = tree("20,3,8,11,5,null,6");
    EXPECT_EQ(range.inRange(5, 8).size(), 3u);
    const BinaryTree part = range.subtree(range.find(8));
    Wide sum;
    for (const int node : range.sharedWith(part)) sum += Wide(range.node(node).value);
    EXPECT_EQ(sum.toString(), "14");
    EXPECT_EQ(BinaryTree::fromSorted({1, 3, 4, 8, 9, 12}).toText(), "4,1,9,null,3,8,12");
}

TEST(BinaryTreeOperations, AgreeWithSimpleMethods) {
    Random random(6);
    for (int round = 0; round < 1500; ++round) {
        const std::string text = randomTreeText(random, 14, 5);
        const BinaryTree t = tree(text);
        expectSound(t);
        ASSERT_EQ(t.toText(), text);
        const auto d = allDistances(t);
        int longest = 0;
        for (const auto& row : d) longest = std::max(longest, *std::max_element(row.begin(), row.end()));
        const std::vector<int> way = t.longestWay();
        ASSERT_EQ(static_cast<int>(way.size()) - 1, longest) << text;
        for (std::size_t i = 1; i < way.size(); ++i)
            ASSERT_EQ(d[static_cast<std::size_t>(way[i - 1])][static_cast<std::size_t>(way[i])], 1);

        const int a = random.integer(0, t.size() - 1);
        const int b = random.integer(0, t.size() - 1);
        int lowest = BinaryTree::kNone;
        int depth = -1;
        for (int i = 0; i < t.size(); ++i) {
            const int below = d[static_cast<std::size_t>(t.root())][static_cast<std::size_t>(i)];
            if (isAbove(t, i, a) && isAbove(t, i, b) && below > depth) lowest = i, depth = below;
        }
        ASSERT_EQ(t.ancestorByClimbing(a, b), lowest) << text;
        ASSERT_EQ(t.ancestorByCounting(a, b), lowest) << text;
        const std::vector<int> between = t.way(a, b);
        ASSERT_EQ(static_cast<int>(between.size()) - 1, d[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)]);
        ASSERT_EQ(between.front(), a);
        ASSERT_EQ(between.back(), b);
        for (std::size_t i = 1; i < between.size(); ++i)
            ASSERT_EQ(d[static_cast<std::size_t>(between[i - 1])][static_cast<std::size_t>(between[i])], 1);

        bool possible = false;
        for (int i = 0; i < t.size(); ++i)
            possible = possible || (i != t.root() && t.subtree(i).sum() + t.subtree(i).sum() == t.sum());
        const int cut = t.equalCut();
        ASSERT_EQ(cut != BinaryTree::kNone, possible) << text;
        if (possible) {
            ASSERT_NE(cut, t.root());
            ASSERT_EQ(t.subtree(cut).sum() + t.subtree(cut).sum(), t.sum());
        }

        const BinaryTree mirrored = t.mirrored();
        expectSound(mirrored);
        Values inOrder = t.values(t.inOrder());
        std::reverse(inOrder.begin(), inOrder.end());
        ASSERT_EQ(mirrored.values(mirrored.inOrder()), inOrder);
        ASSERT_EQ(mirrored.mirrored().toText(), text);
        const BinaryTree chain = t.flattened();
        expectSound(chain);
        ASSERT_EQ(chain.values(chain.inOrder()), t.values(t.preOrder()));
        ASSERT_EQ(chain.height(), t.size());
    }
}

TEST(BinaryTreeOperations, SortedListsBecomeBalancedTrees) {
    Values values;
    for (int size = 0; size < 200; ++size) {
        const BinaryTree t = BinaryTree::fromSorted(values);
        expectSound(t);
        ASSERT_EQ(t.values(t.inOrder()), values);
        ASSERT_TRUE(t.isSearchTree() && t.isBalanced());
        ASSERT_EQ(tree(t.toText()).toText(), t.toText());
        values.push_back(size * 3);
    }
    EXPECT_FALSE(BinaryTree::fromSorted({5, 5}).isSearchTree());
    EXPECT_FALSE(tree("5,3,8,null,6").isSearchTree()); // 6 is on the wrong side of 5
    EXPECT_FALSE(tree("1,null,2,null,3").isBalanced());
}

TEST(BinaryTreeOperations, SumsHaveNoLimit) {
    const BinaryTree t = tree("9223372036854775807,9223372036854775807,9223372036854775807");
    EXPECT_EQ(t.sum().toString(), "27670116110564327421");
    EXPECT_EQ(moduloLargePrime(t.sum()), 873516009); // 27670116110564327421 mod 1000000007
    EXPECT_EQ(moduloLargePrime(Wide(-1)), 1000000006);
    EXPECT_EQ(moduloLargePrime(Wide(-1000000007)), 0);
    EXPECT_EQ(moduloLargePrime(Wide(0)), 0);
}

TEST(BinaryTreeOperations, AChainOfManyNodesNeedsNoDeepStack) {
    std::string text = "0";
    for (int i = 1; i < 100000; ++i) text += ",null," + std::to_string(i);
    const BinaryTree t = tree(text);
    EXPECT_EQ(t.size(), 100000);
    EXPECT_EQ(t.height(), 100000);
    EXPECT_EQ(t.longestWay().size(), 100000u);
    EXPECT_EQ(t.mirrored().flattened().height(), 100000);
    EXPECT_EQ(t.ancestorByCounting(99999, 5), t.ancestorByClimbing(99999, 5));
    EXPECT_EQ(t.toText(), text);
}
