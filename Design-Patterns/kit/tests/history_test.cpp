#include <patternkit/history.hpp>

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

namespace {

using patternkit::HistoryLost;
using History = patternkit::History<std::string>;
using Macro = History::Macro;

/// Appends a text; neighbours of the same letter become one step. Fails on demand.
class Append : public patternkit::Command<std::string> {
public:
    explicit Append(std::string text, bool merges = false) : text_(std::move(text)), merges_(merges) {}
    void apply(std::string& target) override { target += text_; }
    void revert(std::string& target) override { target.resize(target.size() - text_.size()); }
    bool merge(const Command& next) override {
        const auto* const other = dynamic_cast<const Append*>(&next);
        if (!merges_ || other == nullptr || other->text_[0] != text_[0]) return false;
        text_ += other->text_;
        return true;
    }

private:
    std::string text_;
    bool merges_;
};

void append(History& history, const std::string& text) { history.run(std::make_unique<Append>(text)); }
void type(History& history, const std::string& text) { history.run(std::make_unique<Append>(text, true)); }

void fail_to_apply(History& history) {
    history.run([](std::string&) { throw std::runtime_error("apply"); }, [](std::string&) {});
}
void append_without_return(History& history) {
    history.run([](std::string& s) { s += '!'; }, [](std::string&) { throw std::runtime_error("revert"); });
}

TEST(HistoryTest, UndoAndRedo) {
    std::string text;
    History history(text);
    EXPECT_FALSE(history.undo());
    EXPECT_FALSE(history.redo());
    append(history, "a");
    append(history, "b");
    EXPECT_TRUE(history.undo());
    EXPECT_EQ(text, "a");
    EXPECT_EQ(history.undo_count(), 1U);
    EXPECT_EQ(history.redo_count(), 1U);
    EXPECT_TRUE(history.redo());
    EXPECT_EQ(text, "ab");
    history.undo();
    append(history, "c");  // "b" cannot be redone any more
    EXPECT_FALSE(history.redo());
    EXPECT_EQ(text, "ac");
    EXPECT_THROW(history.run(nullptr), std::invalid_argument);
}

TEST(HistoryTest, AFailedChangeIsNotRemembered) {
    std::string text;
    History history(text);
    append(history, "a");
    append(history, "b");
    history.undo();
    EXPECT_THROW(fail_to_apply(history), std::runtime_error);
    EXPECT_EQ(history.undo_count(), 1U);
    EXPECT_TRUE(history.redo());  // not even this is lost
    append_without_return(history);
    EXPECT_THROW(history.undo(), std::runtime_error);
    EXPECT_EQ(history.undo_count(), 3U);
    EXPECT_EQ(history.redo_count(), 0U);
    EXPECT_EQ(text, "ab!");
}

TEST(HistoryTest, MacrosAreOneStep) {
    std::string text;
    History history(text);
    append(history, "a");
    {
        Macro macro(history);
        append(history, "b");
        append(history, "c");
        EXPECT_THROW(history.undo(), std::logic_error);
        EXPECT_THROW(history.redo(), std::logic_error);
        EXPECT_THROW(history.clear(), std::logic_error);
        EXPECT_THROW(history.mark_saved(), std::logic_error);
        macro.commit();
        EXPECT_THROW(macro.commit(), std::logic_error);
    }
    EXPECT_EQ(history.undo_count(), 2U);
    history.undo();
    EXPECT_EQ(text, "a");
    history.redo();
    EXPECT_EQ(text, "abc");
    Macro(history).commit();  // an empty one leaves no step
    EXPECT_EQ(history.undo_count(), 2U);
}

TEST(HistoryTest, AMacroWithoutCommitIsTakenBack) {
    std::string text = "x";
    History history(text);
    try {
        Macro macro(history);
        append(history, "b");
        append(history, "c");
        fail_to_apply(history);
        macro.commit();
    } catch (const std::runtime_error&) {
        EXPECT_EQ(text, "x");  // the end of the macro came before this line
    }
    EXPECT_EQ(history.undo_count(), 0U);
    EXPECT_TRUE(history.is_saved());
}

TEST(HistoryTest, MacrosInsideEachOther) {
    std::string text;
    History history(text);
    {
        Macro outer(history);
        append(history, "a");
        {
            Macro inner(history);
            append(history, "b");
            EXPECT_THROW(outer.commit(), std::logic_error);
            inner.commit();
        }
        {
            const Macro dropped(history);
            append(history, "c");
        }
        append(history, "d");
        outer.commit();
    }
    EXPECT_EQ(text, "abd");
    EXPECT_EQ(history.undo_count(), 1U);
    history.undo();
    EXPECT_EQ(text, "");
    history.redo();
    EXPECT_EQ(text, "abd");

    Macro outer(history);
    append(history, "e");
    Macro inner(history);
    append(history, "f");
    outer.roll_back();  // takes the inner one with it
    EXPECT_EQ(text, "abd");
    inner.roll_back();
    EXPECT_THROW(inner.commit(), std::logic_error);
    EXPECT_EQ(history.undo_count(), 1U);
}

TEST(HistoryTest, AFailureInsideAMacroIsRepaired) {
    std::string text;
    History history(text);
    bool fail = false;
    const auto fragile = [&](const char* letter) {
        const auto check = [&fail] {
            if (fail) throw std::runtime_error("fragile");
        };
        history.run([=](std::string& s) { check(); s += letter; }, [=](std::string& s) { check(); s.pop_back(); });
    };
    {
        Macro macro(history);
        append(history, "a");
        fragile("b");
        append(history, "c");
        macro.commit();
    }
    fail = true;
    EXPECT_THROW(history.undo(), std::runtime_error);  // "c" was taken back already and comes again
    EXPECT_EQ(text, "abc");
    EXPECT_EQ(history.undo_count(), 1U);
    fail = false;
    EXPECT_TRUE(history.undo());
    fail = true;
    EXPECT_THROW(history.redo(), std::runtime_error);
    EXPECT_EQ(text, "");
    EXPECT_EQ(history.redo_count(), 1U);
}

TEST(HistoryTest, IfNothingHelpsTheHistoryIsEmpty) {
    std::string text;
    History history(text);
    append(history, "a");
    {
        Macro macro(history);
        append_without_return(history);
        try {
            macro.roll_back();
            FAIL();
        } catch (const HistoryLost& lost) {
            EXPECT_THROW(std::rethrow_if_nested(lost), std::runtime_error);
        }
    }
    EXPECT_EQ(history.undo_count(), 0U);
    EXPECT_FALSE(history.is_saved());
    append(history, "b");  // it goes on
    EXPECT_TRUE(history.undo());
    EXPECT_EQ(text, "a!");

    // The same for a finished macro whose repair fails as well.
    int calls = 0;
    {
        Macro macro(history);
        history.run([](std::string& s) { s += 'x'; }, [](std::string&) { throw std::runtime_error("first"); });
        history.run([&calls](std::string&) { if (++calls > 1) throw std::runtime_error("second"); }, [](std::string&) {});
        macro.commit();
    }
    EXPECT_THROW(history.undo(), HistoryLost);
    EXPECT_EQ(history.undo_count(), 0U);
    EXPECT_EQ(history.redo_count(), 0U);
}

TEST(HistoryTest, AFailureLeavesNoMacroOpen) {
    std::string text;
    History history(text);
    auto outer = std::make_unique<Macro>(history);
    Macro inner(history);
    append_without_return(history);
    outer.reset();  // ends the inner one as well, whose change cannot be taken back
    EXPECT_THROW(inner.commit(), std::logic_error);
    append(history, "b");
    EXPECT_TRUE(history.undo());  // which would be refused while a macro is open
    EXPECT_EQ(text, "!");

    Macro first(history);
    append(history, "c");
    Macro second(history);
    append_without_return(history);
    EXPECT_THROW(first.roll_back(), HistoryLost);
    EXPECT_FALSE(history.undo());
}

TEST(HistoryTest, TheLimitForgetsTheOldest) {
    std::string text;
    History history(text, 2);
    for (const char* letter : {"a", "b", "c"}) append(history, letter);
    EXPECT_EQ(history.undo_count(), 2U);
    EXPECT_TRUE(history.undo());
    EXPECT_TRUE(history.undo());
    EXPECT_FALSE(history.undo());
    EXPECT_EQ(text, "a");
    EXPECT_FALSE(history.is_saved());  // the first state cannot be reached any more

    std::string other;
    History none(other, 0);
    append(none, "a");
    EXPECT_EQ(other, "a");
    EXPECT_FALSE(none.undo());
    EXPECT_FALSE(none.is_saved());
}

TEST(HistoryTest, TheSavedState) {
    std::string text;
    History history(text);
    EXPECT_TRUE(history.is_saved());
    append(history, "a");
    EXPECT_FALSE(history.is_saved());
    history.mark_saved();
    append(history, "b");
    EXPECT_FALSE(history.is_saved());
    history.undo();
    EXPECT_TRUE(history.is_saved());
    history.undo();
    EXPECT_FALSE(history.is_saved());
    append(history, "c");  // as many steps as at the mark, but another text
    EXPECT_FALSE(history.is_saved());
    history.mark_saved();
    history.clear();
    EXPECT_TRUE(history.is_saved());
    append(history, "d");
    history.clear();
    EXPECT_FALSE(history.is_saved());
    EXPECT_FALSE(history.undo());
    EXPECT_EQ(text, "cd");

    append(history, "x");
    history.mark_saved();
    history.undo();
    history.clear();  // now the saved state cannot be reached any more
    EXPECT_FALSE(history.is_saved());

    history.mark_saved();
    Macro macro(history);
    EXPECT_TRUE(history.is_saved());
    append(history, "e");
    EXPECT_FALSE(history.is_saved());
}

TEST(HistoryTest, SimilarCommandsAreMerged) {
    std::string text;
    History history(text);
    for (const char* letter : {"a", "a", "a", "b", "b"}) type(history, letter);
    EXPECT_EQ(history.undo_count(), 2U);
    history.undo();
    EXPECT_EQ(text, "aaa");
    history.redo();
    EXPECT_EQ(text, "aaabb");
    history.mark_saved();
    type(history, "b");  // merged, the saved state would lie inside of a step
    EXPECT_EQ(history.undo_count(), 3U);
    history.undo();
    EXPECT_TRUE(history.is_saved());

    Macro macro(history);
    type(history, "b");  // not with the step before the macro
    type(history, "b");  // but with this one
    macro.commit();
    EXPECT_EQ(history.undo_count(), 3U);
    history.undo();
    EXPECT_EQ(text, "aaabb");
}

TEST(HistoryTest, ACommandMustNotUseItsHistory) {
    std::string text;
    History history(text);
    EXPECT_THROW(history.run([&](std::string&) { history.undo(); }, [](std::string&) {}), std::logic_error);
    EXPECT_THROW(history.run([&](std::string&) { append(history, "a"); }, [](std::string&) {}), std::logic_error);
    EXPECT_THROW(history.run([&](std::string&) { history.clear(); }, [](std::string&) {}), std::logic_error);
    EXPECT_THROW(history.run([&](std::string&) { Macro macro(history); }, [](std::string&) {}), std::logic_error);
    // The questions as well: in the middle of a change there is no right answer.
    EXPECT_THROW(history.run([&](std::string&) { history.mark_saved(); }, [](std::string&) {}), std::logic_error);
    EXPECT_THROW(history.run([&](std::string&) { history.is_saved(); }, [](std::string&) {}), std::logic_error);
    EXPECT_THROW(history.run([&](std::string&) { history.undo_count(); }, [](std::string&) {}), std::logic_error);
    EXPECT_THROW(history.run([&](std::string&) { history.redo_count(); }, [](std::string&) {}), std::logic_error);
    EXPECT_EQ(history.undo_count(), 0U);
    EXPECT_TRUE(history.is_saved());
    append(history, "a");  // and it is not blocked afterwards
    EXPECT_EQ(text, "a");
}

/// The simplest correct history: a copy of the text for each step.
struct Model {
    std::vector<std::string> before;
    std::vector<std::string> after;
    std::string text;
    std::size_t limit;

    void change(const std::string& addition) {
        before.push_back(text);
        if (before.size() > limit) before.erase(before.begin());
        after.clear();
        text += addition;
    }
    bool step(std::vector<std::string>& from, std::vector<std::string>& to) {
        if (from.empty()) return false;
        to.push_back(text);
        text = from.back();
        from.pop_back();
        return true;
    }
};

TEST(HistoryTest, RandomStepsAgreeWithAModel) {
    std::mt19937 random(9);
    for (int round = 0; round < 200; ++round) {
        const std::size_t limit = round % 2 == 0 ? History::unlimited : random() % 8;
        Model model{{}, {}, "", limit};
        std::string text;
        History history(text, limit);
        std::string saved;
        int serial = 0;
        for (int step = 0; step < 100; ++step) {
            // Every addition is different, so that equal texts are equal states.
            const std::string addition = '<' + std::to_string(++serial) + '>';
            switch (random() % 7) {
                case 0:
                case 1:
                    append(history, addition);
                    model.change(addition);
                    break;
                case 2:
                    ASSERT_EQ(history.undo(), model.step(model.before, model.after));
                    break;
                case 3:
                    ASSERT_EQ(history.redo(), model.step(model.after, model.before));
                    break;
                case 4: {
                    Macro macro(history);
                    append(history, addition);
                    append(history, "+");
                    if (random() % 2 == 0) {
                        macro.commit();
                        model.change(addition + "+");
                    } else {
                        model.after.clear();  // what could be redone is lost with the first change
                    }
                    break;
                }
                case 5:
                    EXPECT_THROW(fail_to_apply(history), std::runtime_error);
                    break;
                default:
                    history.mark_saved();
                    saved = model.text;
            }
            ASSERT_EQ(text, model.text);
            ASSERT_EQ(history.undo_count(), model.before.size());
            ASSERT_EQ(history.redo_count(), model.after.size());
            ASSERT_EQ(history.is_saved(), text == saved);
        }
    }
}

}  // namespace
