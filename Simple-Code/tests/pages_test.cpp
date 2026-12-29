// The pages of the window program, without a window: what is drawn is what is stored.
#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <queue>
#include <set>

#include "core/utf8.hpp"
#include "methods/wheels.hpp"
#include "pages/page.hpp"
#include "pages/sketch.hpp"
#include "pages/theme.hpp"
#include "random.hpp"

using namespace algo;

namespace {

double textWidth(const std::string& text) { return 8.0 * static_cast<double>(text.size()); }

std::u32string lowerAscii(const std::u32string& word) {
    std::u32string result = word;
    for (char32_t& c : result)
        if (c >= U'A' && c <= U'Z') c += 32;
    return result;
}

std::unique_ptr<Page> makePage(const std::string& kind) {
    for (auto& page : makeAllPages(textWidth, lowerAscii))
        if (page->kind() == kind) return std::move(page);
    ADD_FAILURE() << "no page " << kind;
    return nullptr;
}

Outcome run(Page& page, const std::string& operation, const std::vector<std::string>& texts = {}) {
    std::vector<Argument> arguments;
    for (const std::string& text : texts) arguments.push_back({text, std::nullopt});
    return page.run(operation, arguments);
}

// The texts of the nodes with an element, copies left out, in the order in which people read.
std::vector<std::string> readTexts(const Picture& picture, bool copies = false) {
    std::vector<PictureNode> nodes;
    for (const PictureNode& node : picture.nodes)
        if (!node.text.empty() && (node.id >= kCopyOffset) == copies) nodes.push_back(node);
    std::stable_sort(nodes.begin(), nodes.end(), [](const PictureNode& a, const PictureNode& b) {
        return a.y != b.y ? a.y < b.y : a.x < b.x;
    });
    std::vector<std::string> texts;
    for (const PictureNode& node : nodes) texts.push_back(node.text);
    return texts;
}

using Texts = std::vector<std::string>;

bool overlap(double x1, double y1, double w1, double h1, double x2, double y2, double w2, double h2) {
    constexpr double slack = 1e-6;
    return std::abs(x1 - x2) + slack < (w1 + w2) / 2 && std::abs(y1 - y2) + slack < (h1 + h2) / 2;
}

// What every picture has to fulfil.
void expectGood(const Picture& picture, const std::string& name) {
    std::set<int> ids;
    const Rect box = picture.bounds();
    for (const PictureNode& node : picture.nodes) {
        ASSERT_TRUE(ids.insert(node.id).second) << name << ": id " << node.id << " occurs twice";
        ASSERT_GE(node.width, textWidth(node.text)) << name << ": " << node.text << " does not fit into its node";
        ASSERT_TRUE(node.x - node.width / 2 >= box.left && node.x + node.width / 2 <= box.right &&
                    node.y - node.height / 2 >= box.top && node.y + node.height / 2 <= box.bottom);
    }
    for (const PictureLink& link : picture.links) ASSERT_TRUE(ids.count(link.from) == 1 && ids.count(link.to) == 1) << name;
    if (picture.nodes.size() > 400) return;
    for (std::size_t i = 0; i < picture.nodes.size(); ++i) {
        const PictureNode& a = picture.nodes[i];
        for (std::size_t j = 0; j < i; ++j) {
            const PictureNode& b = picture.nodes[j];
            ASSERT_FALSE(overlap(a.x, a.y, a.width, a.height, b.x, b.y, b.width, b.height))
                << name << ": " << a.text << " and " << b.text << " overlap";
        }
        for (const PictureLabel& label : picture.labels)
            ASSERT_FALSE(overlap(a.x, a.y, a.width, a.height, label.x, label.y, label.width, kLabelHeight))
                << name << ": label " << label.text << " lies on " << a.text;
    }
    for (std::size_t i = 0; i < picture.labels.size(); ++i)
        for (std::size_t j = 0; j < i; ++j) {
            const PictureLabel& a = picture.labels[i];
            const PictureLabel& b = picture.labels[j];
            ASSERT_FALSE(overlap(a.x, a.y, a.width, kLabelHeight, b.x, b.y, b.width, kLabelHeight))
                << name << ": labels " << a.text << " and " << b.text << " overlap";
        }
}

// All frames can be made, their pictures are good, and their marks belong to nodes.
void expectGoodOutcome(const Page& page, const Outcome& outcome, const std::string& name) {
    EXPECT_FALSE(outcome.message.empty()) << name;
    const auto check = [&](const Picture& picture, const std::vector<NodeMark>& marks) {
        expectGood(picture, name);
        std::set<int> ids;
        for (const PictureNode& node : picture.nodes) ids.insert(node.id);
        for (const NodeMark& mark : marks) EXPECT_EQ(ids.count(mark.id), 1u) << name << ": mark without a node";
    };
    for (std::size_t i = 0; i < std::min<std::size_t>(outcome.animation.size, 60); ++i) {
        const Frame frame = outcome.animation.frame(i);
        ASSERT_NE(frame.picture, nullptr);
        EXPECT_FALSE(frame.caption.empty());
        check(*frame.picture, frame.marks);
    }
    check(page.picture(), outcome.marks);
}

} // namespace

// -- All pages ---------------------------------------------------------------------------

TEST(AllPages, HaveNamesAndHelpForEverything) {
    const auto pages = makeAllPages(textWidth, lowerAscii);
    ASSERT_EQ(pages.size(), allKinds().size());
    for (std::size_t i = 0; i < pages.size(); ++i) {
        EXPECT_EQ(pages[i]->kind(), allKinds()[i]);
        EXPECT_EQ(pages[i]->title(), titleOfKind(pages[i]->kind()));
        EXPECT_FALSE(pages[i]->fieldTitle().empty() || pages[i]->fieldHint().empty());
        std::set<std::string> ids;
        for (const Operation& operation : pages[i]->operations()) {
            EXPECT_TRUE(ids.insert(operation.id).second);
            EXPECT_FALSE(operation.title.empty() || operation.tip.empty());
        }
    }
}

TEST(AllPages, RunEveryOperationWithEveryContent) {
    const Texts inputs{"5", "7,-3 12", "9223372036854775807", "abc", "", "0986", "1,,2", "car", "99999999999999999999", "\xFF"};
    for (const std::string& kind : allKinds())
        for (const std::string content : {"empty", "one", "example", "random"}) {
            const auto fill = [&] {
                auto page = makePage(kind);
                if (content == "one") page->run(page->operations()[0].id, {{kind == "four-wheels" ? "0001" : "5", {}}});
                if (content == "example") page->example();
                if (content == "random") page->random(7);
                return page;
            };
            for (const Operation& operation : fill()->operations())
                for (const std::string& input : inputs) {
                    auto page = fill();
                    const std::string name = kind + ", " + content + ", " + operation.id + ", \"" + input + "\"";
                    const std::string before = page->save();
                    const std::uint64_t operations = page->operationCount();
                    Texts texts(operation.questions.size(), input);
                    if (operation.usesField) texts.insert(texts.begin(), input);
                    const Outcome outcome = run(*page, operation.id, texts);
                    expectGoodOutcome(*page, outcome, name);
                    EXPECT_EQ(page->operationCount(), operations + (outcome.done ? 1 : 0)) << name;
                    if (!outcome.done) {
                        EXPECT_EQ(page->save(), before) << name;
                    }
                    // Undo leads back to the same content, redo forward again.
                    const std::string after = page->save();
                    if (after != before) {
                        EXPECT_TRUE(page->undo().done) << name;
                        EXPECT_EQ(page->save(), before) << name;
                        EXPECT_TRUE(page->redo().done) << name;
                        EXPECT_EQ(page->save(), after) << name;
                    }
                    // A second page reads what this one writes.
                    auto other = makePage(kind);
                    const Outcome loaded = other->load(after);
                    EXPECT_TRUE(loaded.done) << name << ": " << loaded.message;
                    EXPECT_EQ(other->save(), after) << name;
                    EXPECT_EQ(other->count(), page->count()) << name;
                }
        }
}

// Whatever happened before: the drawing is the one of a new page with the same content.
TEST(AllPages, DrawOnlyTheirContent) {
    const auto drawn = [](const Page& page) {
        const Picture picture = page.picture();
        std::map<int, std::size_t> places;
        for (std::size_t i = 0; i < picture.nodes.size(); ++i) places[picture.nodes[i].id] = i;
        std::multiset<std::string> all;
        const auto add = [&all](const std::vector<double>& numbers, const std::string& text) {
            std::string line = text;
            for (const double number : numbers) line += " " + std::to_string(number);
            all.insert(line);
        };
        for (const PictureNode& node : picture.nodes)
            add({static_cast<double>(node.shape), node.x, node.y, node.width, node.strong ? 1.0 : 0.0}, node.text);
        for (const PictureLabel& label : picture.labels) add({label.x, label.y}, label.text);
        for (const PictureLink& link : picture.links) {
            const PictureNode& from = picture.nodes[places.at(link.from)];
            const PictureNode& to = picture.nodes[places.at(link.to)];
            add({static_cast<double>(link.shape), from.x, from.y, to.x, to.y}, "link");
        }
        return all;
    };
    Random random(10);
    for (const std::string& kind : allKinds()) {
        auto page = makePage(kind);
        for (int step = 0; step < 300; ++step) {
            const int chance = random.integer(0, 19);
            if (chance == 0) page->clear();
            else if (chance == 1) page->random(static_cast<std::uint64_t>(step));
            else if (chance < 6) page->undo();
            else if (chance < 8) page->redo();
            else if (chance == 8 && page->choice()) page->choose(random.size(0, page->choice()->values.size() - 1));
            else {
                const Operation& operation = page->operations()[random.size(0, page->operations().size() - 1)];
                Texts texts;
                for (std::size_t i = operation.usesField ? 0 : 1; i <= operation.questions.size(); ++i)
                    texts.push_back(kind == "four-wheels" ? combinationText(random.integer(0, 9999))
                                    : kind == "trie"      ? std::string(random.size(1, 3), static_cast<char>('a' + random.integer(0, 2)))
                                                          : std::to_string(random.integer(0, 9)));
                run(*page, operation.id, texts);
            }
            auto fresh = makePage(kind);
            const std::string saved = page->save();
            ASSERT_TRUE(fresh->load(saved).done) << kind << ": " << saved;
            ASSERT_EQ(drawn(*page), drawn(*fresh)) << kind << ": " << saved;
        }
    }
}

TEST(AllPages, ClearCanBeUndone) {
    for (const std::string& kind : allKinds()) {
        auto page = makePage(kind);
        const std::string empty = page->save();
        page->example();
        const std::string full = page->save();
        EXPECT_NE(full, empty) << kind;
        EXPECT_TRUE(page->clear().done);
        EXPECT_EQ(page->count(), 0u) << kind;
        EXPECT_EQ(page->save(), empty) << kind;
        EXPECT_TRUE(page->undo().done);
        EXPECT_EQ(page->save(), full) << kind;
        while (page->canUndo()) EXPECT_TRUE(page->undo().done);
        EXPECT_FALSE(page->undo().done);
        EXPECT_EQ(page->save(), empty) << kind;
    }
}

TEST(AllPages, RandomContentDependsOnlyOnTheSeed) {
    for (const std::string& kind : allKinds()) {
        auto a = makePage(kind);
        auto b = makePage(kind);
        std::set<std::string> contents;
        for (std::uint64_t seed = 0; seed < 50; ++seed) {
            EXPECT_TRUE(a->random(seed).done);
            EXPECT_TRUE(b->random(seed).done);
            EXPECT_EQ(a->save(), b->save());
            EXPECT_GT(a->count(), 0u);
            expectGood(a->picture(), kind + " with seed " + std::to_string(seed));
            contents.insert(a->save());
        }
        EXPECT_GT(contents.size(), 45u) << kind;
    }
}

TEST(AllPages, NumbersWithAllDigitsFitIntoTheirNodes) {
    const std::string largest = "9223372036854775807";
    const std::string smallest = "-9223372036854775808";
    for (const std::string& kind : allKinds()) {
        if (kind == "four-wheels" || kind == "trie") continue;
        auto page = makePage(kind);
        const Outcome outcome = run(*page, page->operations()[0].id, {largest + "," + smallest + ",1"});
        ASSERT_TRUE(outcome.done) << outcome.message;
        expectGood(page->picture(), kind);
        const Texts texts = readTexts(page->picture());
        EXPECT_EQ(std::count(texts.begin(), texts.end(), smallest), 1) << kind;
    }
}

TEST(AllPages, AreDrawnWithManyElements) {
    std::string many = "0";
    std::string chain = "0";
    for (int i = 1; i < 10000; ++i) {
        many += "," + std::to_string(i);
        chain += ",null," + std::to_string(i);
    }
    for (const std::string kind : {"linked-list", "stack", "heap", "search-tree", "two-stacks", "binary-tree"}) {
        auto page = makePage(kind);
        const Outcome outcome = run(*page, page->operations()[0].id, {kind == "binary-tree" ? chain : many});
        ASSERT_TRUE(outcome.done) << kind << ": " << outcome.message;
        EXPECT_EQ(page->count(), 10000u);
        expectGood(page->picture(), kind);
        EXPECT_EQ(readTexts(page->picture()).size(), 10000u) << kind;
    }
    auto trie = makePage("trie");
    EXPECT_TRUE(run(*trie, "insert", {std::string(1000, 'x')}).done);
    EXPECT_EQ(trie->count(), 1000u);
    expectGood(trie->picture(), "trie");
    EXPECT_FALSE(run(*trie, "insert", {std::string(1001, 'x')}).done);
}

TEST(AllPages, HaveALimitInsteadOfEndlessContents) {
    std::string many = "0";
    for (std::size_t i = 1; i <= kMostElements; ++i) many += "," + std::to_string(i);
    for (const std::string kind : {"linked-list", "stack", "heap", "search-tree", "two-stacks", "binary-tree"}) {
        auto page = makePage(kind);
        EXPECT_FALSE(run(*page, page->operations()[0].id, {many}).done) << kind;
        EXPECT_FALSE(page->load("# algoview 1 " + kind + "\nDATA:\n" + many).done) << kind;
        EXPECT_EQ(page->count(), 0u);
    }
    // Both stacks together count.
    const std::string half = many.substr(0, many.find(",10001"));
    auto page = makePage("two-stacks");
    EXPECT_FALSE(page->load("# algoview 1 two-stacks\noutput: " + half + "\nDATA:\n" + half).done);
    EXPECT_EQ(page->count(), 0u);
}

// -- Single pages ------------------------------------------------------------------------

TEST(LinkedListPage, KeepsTheOrder) {
    auto page = makePage("linked-list");
    EXPECT_TRUE(run(*page, "add-back", {"4, 8 15"}).done);
    EXPECT_EQ(readTexts(page->picture()), (Texts{"4", "8", "15"}));
    EXPECT_TRUE(run(*page, "add-front", {"1 2"}).done);
    EXPECT_TRUE(run(*page, "add-after", {"9,10", "8"}).done);
    EXPECT_EQ(page->asText(), "2,1,4,8,9,10,15");
    EXPECT_TRUE(run(*page, "reverse").done);
    EXPECT_EQ(readTexts(page->picture()), (Texts{"15", "10", "9", "8", "4", "1", "2"}));
    EXPECT_EQ(run(*page, "find", {"8"}).message, "8 was found at position 3.");
    EXPECT_EQ(run(*page, "remove", {"77"}).message, "77 is not in the list");
    EXPECT_EQ(run(*page, "add-after", {"3", "77"}).message, "77 is not in the list");
    EXPECT_EQ(run(*page, "add-after", {" ", "8"}).message, "nothing to add: the field Value is empty");
    EXPECT_EQ(run(*page, "add-back", {"3 4 abc"}).message, "\"abc\" is not a whole number");
    EXPECT_EQ(page->count(), 7u);
}

TEST(LinkedListPage, RemovesTheFirstOfEqualValues) {
    auto page = makePage("linked-list");
    run(*page, "add-back", {"7 1 7 2 7"});
    EXPECT_TRUE(run(*page, "remove", {"7"}).done);
    EXPECT_EQ(page->asText(), "1,7,2,7");
    EXPECT_TRUE(run(*page, "remove", {"2"}).done);
    EXPECT_TRUE(run(*page, "remove", {"7"}).done);
    EXPECT_TRUE(run(*page, "remove", {"7"}).done);
    EXPECT_TRUE(run(*page, "add-back", {"5"}).done);
    EXPECT_EQ(page->asText(), "1,5");
}

TEST(LinkedListPage, ReadsPlainLists) {
    auto page = makePage("linked-list");
    for (const std::string text : {"# list\nDATA:\n4,8,15\n", "# list\r\nDATA:\r\n4 , 8,\t15\r\n", "#\n\nDATA:\n4,8,15",
                                   "\xEF\xBB\xBF# list\rDATA:\r4,8,15\r", "DATA:\n# more\n4,8\n15\n"}) {
        page->clear();
        const Outcome outcome = page->load(text);
        EXPECT_TRUE(outcome.done) << outcome.message;
        EXPECT_EQ(page->asText(), "4,8,15");
        EXPECT_EQ(readTexts(page->picture()), (Texts{"4", "8", "15"}));
    }
}

TEST(LinkedListPage, KeepsItsContentIfAFileIsWrong) {
    auto page = makePage("linked-list");
    run(*page, "add-back", {"1 2 3"});
    const std::map<std::string, std::string> wrong{
        {"", "this is no file of this program: the line DATA: is missing"},
        {"# list\nDATA:\n", "there are no numbers behind the line DATA:"},
        {"# list\nDATA:\n4,8\n15,x\n", "line 4: \"x\" is not a whole number"},
        {"# list\nDATA:\n4,,8\n", "line 3: a value is missing"},
        {"# list\nDATA:\n9223372036854775808\n", "line 3: \"9223372036854775808\" has more than 64 bits"},
        {"4,8,15\n", "line 1: \"4,8,15\" stands before the line DATA:"},
        {"# algoview 2 linked-list\nDATA:\n1\n", "this file has a version that is not known here: \"# algoview 2 linked-list\""},
        {"# algoview 1 poem\nDATA:\n1\n", "this file holds a structure that is not known here: \"poem\""},
    };
    for (const auto& [text, message] : wrong) {
        EXPECT_EQ(page->load(text).message, message);
        EXPECT_EQ(page->asText(), "1,2,3");
    }
}

TEST(Files, OfAnotherPageAreRefusedWithAnOffer) {
    for (const std::string& from : allKinds())
        for (const std::string& to : allKinds()) {
            auto source = makePage(from);
            auto page = makePage(to);
            source->example();
            EXPECT_EQ(guessKind(source->save()), from);
            const Outcome outcome = page->load(source->save());
            EXPECT_EQ(outcome.done, from == to) << from << " on " << to;
            if (from == to) continue;
            ASSERT_TRUE(outcome.offer) << from << " on " << to << ": " << outcome.message;
            EXPECT_EQ(outcome.offer->page, from);
            EXPECT_EQ(page->count(), 0u);
        }
    EXPECT_EQ(guessKind("# list\nDATA:\n1,2\n"), "linked-list");
    EXPECT_EQ(guessKind("1,2,null,3\n"), "binary-tree");
}

TEST(Files, WithRandomBytesDoNoHarm) {
    Random random(8);
    for (const std::string& kind : allKinds()) {
        auto page = makePage(kind);
        page->example();
        const std::string good = page->save();
        for (int round = 0; round < 400; ++round) {
            std::string text = good;
            for (int i = random.integer(1, 5); i > 0; --i) {
                const std::size_t place = random.size(0, text.size() - 1);
                if (random.integer(0, 2) == 0) text.erase(place, random.size(1, 9));
                else text[place] = static_cast<char>(random.integer(0, 255));
                if (text.empty()) text = "x";
            }
            const std::string before = page->save();
            const Outcome outcome = page->load(text, random.integer(0, 1) == 1);
            if (!outcome.done) {
                ASSERT_EQ(page->save(), before);
            }
            expectGood(page->picture(), kind);
        }
    }
}

TEST(StackPage, HasTheNewestOnTop) {
    auto page = makePage("stack");
    EXPECT_EQ(run(*page, "pop").message, "the stack is empty");
    EXPECT_EQ(run(*page, "peek").message, "the stack is empty");
    run(*page, "push", {"-1 5 9"});
    EXPECT_EQ(readTexts(page->picture()), (Texts{"9", "5", "-1"}));
    const Outcome top = run(*page, "peek");
    EXPECT_EQ(top.message, "On top is 9. It stays there.");
    EXPECT_EQ(top.marks.size(), 1u);
    EXPECT_EQ(run(*page, "pop").message, "Popped: 9.");
    EXPECT_EQ(run(*page, "pop").message, "Popped: 5.");
    EXPECT_EQ(run(*page, "pop").message, "Popped: -1.");
    EXPECT_EQ(page->count(), 0u);
}

TEST(RingQueuePage, FollowsTheExample) {
    auto page = makePage("ring-queue");
    ASSERT_TRUE(page->choice());
    EXPECT_EQ(page->choice()->values[page->choice()->current], "10");
    EXPECT_TRUE(page->choose(2).done);
    EXPECT_TRUE(run(*page, "enqueue", {"1 2 3"}).done);
    EXPECT_EQ(run(*page, "enqueue", {"4"}).message, "the queue is full");
    EXPECT_EQ(run(*page, "dequeue").message, "Dequeued: 1. Place 0 is empty now.");
    const Picture picture = page->picture();
    EXPECT_EQ(std::count_if(picture.nodes.begin(), picture.nodes.end(),
                            [](const PictureNode& node) { return node.shape == Shape::Empty; }), 1);
    EXPECT_EQ(run(*page, "enqueue", {"4 5"}).message, "2 values are too many, only 1 place is free");
    EXPECT_EQ(run(*page, "enqueue", {"4"}).message, "Enqueued: 4. The rear is at place 0.");
    EXPECT_FALSE(page->choose(1).done);
    EXPECT_EQ(run(*page, "front").message, "In front is 2 at place 1. It stays there.");
    for (const std::string value : {"2", "3", "4"}) EXPECT_EQ(run(*page, "dequeue").message.substr(0, 11), "Dequeued: " + value);
    EXPECT_EQ(run(*page, "dequeue").message, "the queue is empty");
    EXPECT_FALSE(page->choose(64).done);
}

TEST(RingQueuePage, IsReadableWithEveryCapacity) {
    for (std::size_t capacity = 1; capacity <= 64; ++capacity) {
        auto page = makePage("ring-queue");
        page->choose(capacity - 1);
        expectGood(page->picture(), "empty ring of " + std::to_string(capacity));
        run(*page, "enqueue", {"9223372036854775807"});
        expectGood(page->picture(), "ring of " + std::to_string(capacity));
        while (run(*page, "enqueue", {"-9223372036854775808"}).done) {}
        EXPECT_EQ(page->count(), capacity);
        expectGood(page->picture(), "full ring of " + std::to_string(capacity));
    }
}

TEST(HeapPage, ShowsTreeAndArray) {
    auto page = makePage("heap");
    run(*page, "insert", {"14 3 9 27 1"});
    EXPECT_EQ(page->asText(), "1,3,9,27,14");
    EXPECT_EQ(readTexts(page->picture(), true), (Texts{"1", "3", "9", "27", "14"}));  // the array
    EXPECT_EQ(readTexts(page->picture(), false), (Texts{"1", "3", "9", "27", "14"})); // the tree by level
    EXPECT_EQ(run(*page, "extract").message, "Extracted: 1.");
    EXPECT_EQ(page->asText(), "3,14,9,27");
    EXPECT_TRUE(page->choose(1).done);
    EXPECT_EQ(page->count(), 4u);
    for (const std::string value : {"27", "14", "9", "3"}) EXPECT_EQ(run(*page, "extract").message, "Extracted: " + value + ".");
    EXPECT_EQ(page->count(), 0u);
    EXPECT_EQ(run(*page, "extract").message, "the heap is empty");
}

TEST(SearchTreePage, FollowsTheExample) {
    auto page = makePage("search-tree");
    EXPECT_TRUE(run(*page, "insert", {"40 25 60 10 33 50"}).done);
    EXPECT_EQ(run(*page, "insert", {"33"}).message, "already in the tree: 33");
    EXPECT_EQ(run(*page, "insert", {"33 70"}).message, "Inserted: 70. Already in the tree: 33.");
    page->undo();
    EXPECT_EQ(run(*page, "pre-order").message, "Pre-order: 40, 25, 10, 33, 60, 50");
    EXPECT_EQ(run(*page, "in-order").message, "In-order: 10, 25, 33, 40, 50, 60");
    EXPECT_EQ(run(*page, "post-order").message, "Post-order: 10, 33, 25, 50, 60, 40");
    EXPECT_EQ(run(*page, "level-order").message, "By level: 40, 25, 60, 10, 33, 50");
    EXPECT_EQ(page->countText(), "6 elements, height 3 (nodes on the longest way down)");
    EXPECT_EQ(run(*page, "remove", {"40"}).message,
              "Removed 40; it had two children, so the next larger value 50 took its place.");
    EXPECT_EQ(page->asText(), "50,25,60,10,33");
    EXPECT_FALSE(page->load("# algoview 1 search-tree\nDATA:\n5,3,5\n").done);
}

TEST(SearchTreePage, HasLeftChildrenOnTheLeft) {
    auto page = makePage("search-tree");
    page->random(3);
    const Picture picture = page->picture();
    std::vector<PictureNode> nodes = picture.nodes;
    std::sort(nodes.begin(), nodes.end(), [](const PictureNode& a, const PictureNode& b) { return a.x < b.x; });
    for (std::size_t i = 1; i < nodes.size(); ++i) EXPECT_LT(std::stoi(nodes[i - 1].text), std::stoi(nodes[i].text));
}

TEST(TriePage, FollowsTheExample) {
    auto page = makePage("trie");
    EXPECT_TRUE(run(*page, "insert", {"Car, CARE cat dog"}).done);
    EXPECT_EQ(page->countText(), "4 words in 8 nodes");
    EXPECT_EQ(run(*page, "prefix", {"ca"}).message, "3 words with the beginning \"ca\": car, care, cat.");
    EXPECT_EQ(run(*page, "prefix", {" "}).message, "All 4 words: car, care, cat, dog.");
    EXPECT_EQ(run(*page, "find", {"ca"}).message, "\"ca\" is no word in the trie, only the beginning of 3 words");
    EXPECT_TRUE(run(*page, "find", {"cAt"}).done);
    EXPECT_FALSE(run(*page, "insert", {"car"}).done);
    EXPECT_FALSE(run(*page, "find", {"car cat"}).done);
    EXPECT_FALSE(run(*page, "insert", {"a\xE2\x80\x8B"}).done); // a character without width
    const Picture picture = page->picture();
    EXPECT_EQ(std::count_if(picture.nodes.begin(), picture.nodes.end(), [](const PictureNode& n) { return n.strong; }), 4);
    EXPECT_EQ(run(*page, "remove", {"dog"}).message, "Removed: \"dog\", with 3 nodes.");
}

TEST(TriePage, CountsTheCharactersAfterFolding) {
    // Some letters become two when capitals and small letters are made equal.
    const auto twice = [](const std::u32string& word) {
        std::u32string result;
        for (const char32_t c : word) result += c == U'x' ? U"yz" : std::u32string(1, c);
        return result;
    };
    for (auto& page : makeAllPages(textWidth, twice)) {
        if (page->kind() != "trie") continue;
        EXPECT_FALSE(run(*page, "insert", {std::string(501, 'x')}).done);
        EXPECT_TRUE(run(*page, "insert", {std::string(500, 'x')}).done);
        const std::string saved = page->save();
        EXPECT_TRUE(page->load(saved).done);
        EXPECT_EQ(page->save(), saved);
    }
}

TEST(TriePage, WordsMayBeginWithTheSignOfAComment) {
    auto page = makePage("trie");
    EXPECT_TRUE(run(*page, "insert", {"#tag # DATA:"}).done);
    auto other = makePage("trie");
    EXPECT_TRUE(other->load(page->save()).done);
    EXPECT_EQ(other->asText(), "#,#tag,data:");
}

TEST(TwoStacksPage, FollowsTheExample) {
    auto page = makePage("two-stacks");
    run(*page, "enqueue", {"1 2 3"});
    const Outcome first = run(*page, "dequeue");
    EXPECT_EQ(first.message, "The input stack was moved over. Dequeued: 1.");
    EXPECT_EQ(first.animation.size, 2u);
    EXPECT_NE(page->save().find("output: 3,2\n"), std::string::npos);
    run(*page, "enqueue", {"4"});
    EXPECT_EQ(readTexts(page->picture(), true), (Texts{"2", "3", "4"}));
    for (const std::string value : {"2", "3"}) EXPECT_EQ(run(*page, "dequeue").message, "Dequeued: " + value + ".");
    EXPECT_EQ(run(*page, "front").message, "The input stack was moved over. In front is 4. It stays there.");
    EXPECT_EQ(run(*page, "dequeue").message, "Dequeued: 4.");
    EXPECT_EQ(run(*page, "dequeue").message, "the queue is empty");
}

TEST(BinaryTreePage, AnswersQuestions) {
    auto page = makePage("binary-tree");
    EXPECT_EQ(run(*page, "diameter").message, "the tree is empty");
    EXPECT_TRUE(run(*page, "facts").done);
    EXPECT_TRUE(run(*page, "show", {"8,-3,5,7,null,null,2,4"}).done);
    EXPECT_EQ(run(*page, "diameter").message, "The diameter is 5 edges: 4 - 7 - -3 - 8 - 5 - 2.");
    for (const std::string method : {"ancestor-climb", "ancestor-count"}) {
        EXPECT_EQ(run(*page, method, {"4", "2"}).message, "The lowest common ancestor of 4 and 2 is 8.");
        EXPECT_EQ(run(*page, method, {"7", "4"}).message, "The lowest common ancestor of 7 and 4 is 7.");
        EXPECT_EQ(run(*page, method, {"7", "99"}).message, "99 is not in the tree");
    }
    EXPECT_EQ(run(*page, "distance", {"4", "2"}).message, "The distance of 4 and 2 is 5 edges: 4 - 7 - -3 - 8 - 5 - 2.");
    EXPECT_EQ(run(*page, "distance", {"4", "4"}).message, "The distance of 4 and 4 is 0 edges: 4.");
    EXPECT_FALSE(run(*page, "show", {"null,1"}).done);
    EXPECT_EQ(page->asText(), "8,-3,5,7,null,null,2,4");

    run(*page, "show", {"20,3,8,11,5,null,6"});
    EXPECT_EQ(run(*page, "range", {"8", "5"}).message, "3 nodes with a value from 5 to 8: 8, 5, 6.");
    int eight = 0;
    for (const PictureNode& node : page->picture().nodes)
        if (node.text == "8") eight = node.id;
    EXPECT_EQ(page->run("shared", {{"", eight}}).message,
              "2 nodes have a value that also occurs in the part below 8. Their sum is 14, modulo 1000000007: 14.");
    EXPECT_EQ(run(*page, "shared", {"8,6"}).message.substr(0, 7), "2 nodes");
    EXPECT_FALSE(run(*page, "shared", {"8,x"}).done);

    run(*page, "show", {"3,1,4"});
    const Outcome split = run(*page, "split");
    EXPECT_EQ(split.message, "Cut above 4: both parts have the sum 4.");
    EXPECT_EQ(split.marks.size(), 3u);
}

TEST(BinaryTreePage, TellsWhichOfEqualValuesItTook) {
    auto page = makePage("binary-tree");
    run(*page, "show", {"1,5,2,null,null,5"});
    EXPECT_EQ(run(*page, "distance", {"5", "2"}).message,
              "The distance of 5 and 2 is 2 edges: 5 - 1 - 2. 5 occurs 2 times; the first one by level was taken.");
    // A click means exactly one node.
    int lower = 0;
    double y = 0;
    for (const PictureNode& node : page->picture().nodes)
        if (node.text == "5" && node.y > y) lower = node.id, y = node.y;
    EXPECT_EQ(page->run("distance", {{"", lower}, {"2", {}}}).message, "The distance of 5 and 2 is 1 edge: 5 - 2.");
}

TEST(BinaryTreePage, OffersToSort) {
    auto page = makePage("binary-tree");
    const Outcome outcome = run(*page, "sorted", {"9,1,4"});
    EXPECT_FALSE(outcome.done);
    EXPECT_EQ(outcome.message, "the list is not sorted: 1 comes after 9");
    ASSERT_TRUE(outcome.offer);
    EXPECT_TRUE(page->run(outcome.offer->operation, outcome.offer->arguments).done);
    EXPECT_EQ(page->asText(), "4,1,9");
}

TEST(BinaryTreePage, ReadsTextAndMarkdownFiles) {
    auto page = makePage("binary-tree");
    EXPECT_TRUE(page->load("# a comment\n9,4,12,\n null,6,10\n").done);
    EXPECT_EQ(page->asText(), "9,4,12,null,6,10");
    EXPECT_EQ(page->load("# a comment\n9,4,12\n,x,10\n").message, "line 3, character 2: \"x\" is not a whole number");
    EXPECT_EQ(page->load("9,x").message, "line 1, character 3: \"x\" is not a whole number");
    EXPECT_EQ(page->load("# algoview 2 binary-tree\n9,4\n").message,
              "this file has a version that is not known here: \"# algoview 2 binary-tree\"");
    EXPECT_FALSE(page->load("# only a comment\n").done);
    EXPECT_FALSE(page->load("").done);
    EXPECT_EQ(page->asText(), "9,4,12,null,6,10");
    EXPECT_TRUE(page->load("# Trees\n\nSome text, 5, 6.\n\n[1,2,3]\n\n4,5\n", true).done);
    EXPECT_EQ(page->asText(), "1,2,3");
    EXPECT_FALSE(page->load("# Trees\n\nSome text.\n", true).done);
}

// -- Four wheels -------------------------------------------------------------------------

namespace {

int breadthFirst(const WheelsPuzzle& puzzle) {
    const auto forbidden = [&](int c) { return puzzle.forbidden.test(static_cast<std::size_t>(c)); };
    if (forbidden(puzzle.start) || forbidden(puzzle.target)) return -1;
    std::vector<int> presses(kCombinations, -1);
    std::queue<int> queue;
    presses[static_cast<std::size_t>(puzzle.start)] = 0;
    queue.push(puzzle.start);
    while (!queue.empty()) {
        const int at = queue.front();
        queue.pop();
        for (int weight = 1; weight < kCombinations; weight *= 10)
            for (const int step : {1, 9}) {
                const int digit = at / weight % 10;
                const int next = at + ((digit + step) % 10 - digit) * weight;
                if (forbidden(next) || presses[static_cast<std::size_t>(next)] >= 0) continue;
                presses[static_cast<std::size_t>(next)] = presses[static_cast<std::size_t>(at)] + 1;
                queue.push(next);
            }
    }
    return presses[static_cast<std::size_t>(puzzle.target)];
}

} // namespace

TEST(WheelsPage, AgreesWithABreadthFirstSearch) {
    Random random(9);
    int unreachable = 0;
    for (int round = 0; round < 500; ++round) {
        WheelsPuzzle puzzle;
        puzzle.start = random.integer(0, 9999);
        puzzle.target = random.integer(0, 9999);
        for (int i = random.integer(0, 6000); i > 0; --i) puzzle.forbidden.set(random.size(0, 9999));
        std::string text = "# algoview 1 four-wheels\nstart: " + combinationText(puzzle.start) +
                           "\ntarget: " + combinationText(puzzle.target) + "\nDATA:\n";
        for (int i = 0; i < kCombinations; ++i)
            if (puzzle.forbidden.test(static_cast<std::size_t>(i))) text += combinationText(i) + "\n";
        auto page = makePage("four-wheels");
        ASSERT_TRUE(page->load(text).done);
        const int expected = breadthFirst(puzzle);
        const Outcome outcome = run(*page, "solve");
        if (expected < 0) {
            ++unreachable;
            ASSERT_NE(outcome.message.find("cannot be reached"), std::string::npos) << outcome.message;
            continue;
        }
        ASSERT_EQ(outcome.animation.size, static_cast<std::size_t>(expected) + 1) << outcome.message;
    }
    EXPECT_GT(unreachable, 20);
    EXPECT_LT(unreachable, 480);
}

TEST(WheelsPage, CanBeSolvedByHand) {
    auto page = makePage("four-wheels");
    ASSERT_TRUE(run(*page, "target", {"0 0 0 3"}).done);
    ASSERT_TRUE(run(*page, "forbid", {"0001"}).done);
    const auto button = [&](const std::string& tip) {
        for (const PictureNode& node : page->picture().nodes)
            if (node.tip == tip) return node.id;
        ADD_FAILURE() << tip;
        return 0;
    };
    const int lastUp = button("NOW, wheel 4: one digit up");
    const Outcome refused = *page->press(lastUp);
    EXPECT_FALSE(refused.done);
    EXPECT_EQ(refused.message, "0001 is forbidden");
    EXPECT_EQ(refused.marks.size(), 1u);
    const int thirdUp = button("NOW, wheel 3: one digit up");
    EXPECT_EQ(page->press(thirdUp)->message, "Press 1: 0010.");
    for (int i = 0; i < 3; ++i) EXPECT_TRUE(page->press(lastUp)->done);
    EXPECT_EQ(page->press(button("NOW, wheel 3: one digit down"))->message,
              "Press 5: 0003. This is the target! Nobody can do it with fewer presses.");
    EXPECT_TRUE(page->undo().done);
    EXPECT_TRUE(run(*page, "reset").done);
    EXPECT_EQ(page->countText(), "1 forbidden combination, 0 presses");
    EXPECT_FALSE(page->press(1));    // no wheel
    EXPECT_FALSE(page->press(100000));
}

TEST(WheelsPage, CanBeUsedWithTheKeys) {
    auto page = makePage("four-wheels");
    for (int i = 0; i < 4; ++i) page->key(Key::Left); // from NOW to START
    for (const int digit : {0, 9, 8, 6}) EXPECT_TRUE(page->digit(digit)->done);
    EXPECT_NE(page->save().find("start: 0986\n"), std::string::npos);
    page->key(Key::Down);
    EXPECT_NE(page->save().find("start: 0985\ntarget: 0000\nnow: 0985\n"), std::string::npos);
    page->key(Key::Right);
    EXPECT_FALSE(page->digit(5)->done); // NOW is only turned
    page->key(Key::Down);
    EXPECT_NE(page->save().find("now: 9985\npresses: 1\n"), std::string::npos);
    for (int i = 0; i < 4; ++i) page->key(Key::Right);
    page->key(Key::Up);
    EXPECT_NE(page->save().find("target: 1000\n"), std::string::npos);
}

TEST(WheelsPage, TakesAListOfForbiddenCombinations) {
    auto page = makePage("four-wheels");
    EXPECT_TRUE(page->setNotes("0001\n0 0 0 2, 0003 0004\n").done);
    EXPECT_EQ(page->notes(), "0001\n0002\n0003\n0004");
    for (const std::string wrong : {"12345", "123", "0 0 1", "00a1", "0 0 0 1 2", "-001", "0 0986"}) {
        EXPECT_FALSE(page->setNotes(wrong).done) << wrong;
        EXPECT_EQ(page->count(), 4u);
    }
    EXPECT_TRUE(page->setNotes("").done);
    EXPECT_EQ(page->count(), 0u);
}

TEST(WheelsPage, TellsWhenTheSearchHasEnded) {
    auto page = makePage("four-wheels");
    page->load("# algoview 1 four-wheels\nstart: 4711\ntarget: 4713\nDATA:\n4712\n");
    const Outcome found = run(*page, "search");
    EXPECT_NE(found.message.find("The search has ended."), std::string::npos);
    EXPECT_NE(found.message.find("The target needs 4 presses."), std::string::npos);
    const Frame first = found.animation.frame(0);
    EXPECT_EQ(first.caption.substr(0, 15), "Looking at 4711");
    run(*page, "forbid", {"4711"});
    EXPECT_NE(run(*page, "search").message.find("because the start is forbidden"), std::string::npos);
}

// -- Themes and drawings -----------------------------------------------------------------

TEST(Themes, AreReadable) {
    EXPECT_NEAR(contrast(0x000000, 0xFFFFFF), 21, 0.01);
    EXPECT_NEAR(contrast(0x777777, 0xFFFFFF), 4.48, 0.01);
    ASSERT_EQ(allThemes().size(), 4u);
    for (const Theme& theme : allThemes()) {
        EXPECT_EQ(findTheme(theme.name), &theme);
        const auto text = [&](Colour a, Colour b, const char* what) {
            EXPECT_GE(contrast(a, b), 4.5) << theme.name << ": " << what;
        };
        text(theme.windowText, theme.window, "window");
        text(theme.fieldText, theme.field, "field");
        text(theme.hint, theme.field, "hint");
        text(theme.buttonText, theme.button, "button");
        text(theme.selectionText, theme.selection, "selection");
        text(theme.warning, theme.window, "warning");
        text(theme.label, theme.canvas, "label");
        text(theme.nodeText, theme.node, "node");
        for (const Colour mark : theme.mark) {
            text(theme.markText, mark, "mark");
            EXPECT_GE(contrast(theme.markBorder, theme.canvas), 3) << theme.name;
        }
        EXPECT_GE(contrast(theme.nodeBorder, theme.canvas), 3) << theme.name;
        EXPECT_GE(contrast(theme.emptyNode, theme.canvas), 3) << theme.name;
        EXPECT_GE(contrast(theme.disabledText, theme.window), 3) << theme.name;
    }
    EXPECT_EQ(findTheme("pink"), nullptr);
}

TEST(Sketches, HoldEveryTextOfThePicture) {
    for (const std::string& kind : allKinds())
        for (const Theme& theme : allThemes()) {
            auto page = makePage(kind);
            page->example();
            const Picture picture = page->picture();
            std::multiset<std::string> expected;
            for (const PictureNode& node : picture.nodes)
                if (!node.text.empty()) expected.insert(node.text);
            for (const PictureLabel& label : picture.labels) expected.insert(label.text);
            std::multiset<std::string> found;
            for (const SketchItem& item : makeSketch(picture, {}, theme).items)
                if (item.kind == SketchItem::Kind::Text) found.insert(item.text);
            EXPECT_EQ(found, expected) << kind;
        }
}

TEST(Sketches, AreEscapedInSvg) {
    auto page = makePage("trie");
    run(*page, "insert", {"<&\">"});
    const std::string svg = toSvg(makeSketch(page->picture(), {}, allThemes()[0]));
    EXPECT_NE(svg.find(">&lt;</text>"), std::string::npos);
    EXPECT_NE(svg.find(">&amp;</text>"), std::string::npos);
    EXPECT_NE(svg.find(">&quot;</text>"), std::string::npos);
    EXPECT_NE(svg.find(">&gt;</text>"), std::string::npos);
    EXPECT_EQ(svg.substr(svg.size() - 7), "</svg>\n");
}

TEST(Pictures, MoveFromOldToNewPlaces) {
    Picture from;
    from.nodes.push_back({1, Shape::Box, 0, 0, 40, 30, "a", "", false});
    Picture to;
    to.nodes.push_back({2, Shape::Box, 7, 7, 40, 30, "b", "", false});
    to.nodes.push_back({1, Shape::Box, 100, 50, 40, 30, "a", "", false});
    const Picture half = between(from, to, 0.5);
    EXPECT_EQ(half.nodes[0].x, 7);
    EXPECT_EQ(half.nodes[1].x, 50);
    EXPECT_EQ(half.nodes[1].y, 25);
    EXPECT_EQ(between(from, to, 1).nodes[1].x, 100);
}
