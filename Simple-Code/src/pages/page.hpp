// Page: one structure with its operations, its drawing, its file format and its history.
//
// A page knows nothing about windows. The window asks it which operations there are, runs them
// with texts from its fields, and shows the frames that come back. So everything that a page
// does can be tested without a window.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "pages/picture.hpp"

namespace algo {

// More would make every drawing useless.
constexpr std::size_t kMostElements = 20000;

struct Operation {
    std::string id;
    std::string title;
    std::string tip;
    bool usesField = false;             // takes the text of the value field
    std::vector<std::string> questions; // further inputs, asked in one dialog
    bool asksForNodes = false;          // the questions can be answered by clicking on nodes
};

// An answer to a question: a text, or a node that was clicked on.
struct Argument {
    std::string text;
    std::optional<int> node; // id in the picture
};

// One state of an animation.
struct Frame {
    std::shared_ptr<const Picture> picture;
    std::vector<NodeMark> marks;
    std::string caption;
};

// The states of an animation, made one by one when they are needed.
struct Animation {
    std::size_t size = 0;
    std::function<Frame(std::size_t)> frame;
};

// Something that the user can do about a problem: "Sort the list".
struct Offer {
    std::string title;
    std::string operation; // of the same page; empty if `page` is set
    std::vector<Argument> arguments;
    std::string page; // kind of the page to which a file belongs
};

struct Outcome {
    bool done = false;    // false: nothing was changed, and message says why
    std::string message;  // what was done, in words
    Animation animation;
    std::vector<NodeMark> marks; // that stay after the animation
    std::optional<Offer> offer;
    bool keepInput = false;      // the text in the value field should stay although it was used

    static Outcome refused(std::string message) {
        Outcome outcome;
        outcome.message = std::move(message);
        outcome.keepInput = true;
        return outcome;
    }
    static Outcome success(std::string message) {
        Outcome outcome;
        outcome.done = true;
        outcome.message = std::move(message);
        return outcome;
    }
};

// A setting with a few values, like the capacity of a ring.
struct Choice {
    std::string title;
    std::vector<std::string> values;
    std::size_t current = 0;
};

enum class Key { Left, Right, Up, Down };

class Page {
public:
    explicit Page(TextWidth width) : width_(std::move(width)) {}
    virtual ~Page() = default;
    Page(const Page&) = delete;
    Page& operator=(const Page&) = delete;

    // The name in files and on the command line: "ring-queue".
    virtual std::string kind() const = 0;
    virtual std::string title() const = 0;
    virtual std::string fieldTitle() const = 0;
    virtual std::string fieldHint() const = 0;
    // The first one is the main operation, which Enter runs.
    virtual const std::vector<Operation>& operations() const = 0;
    virtual std::optional<Choice> choice() const { return std::nullopt; }

    // Runs an operation. The first argument is the text of the value field if the operation uses it.
    Outcome run(const std::string& operation, const std::vector<Argument>& arguments);
    Outcome choose(std::size_t value);
    // Actions on the picture; nothing if the page has no use for them.
    virtual std::optional<Outcome> press(int node);
    virtual std::optional<Outcome> turn(int node, int direction);
    virtual std::optional<Outcome> key(Key key);
    virtual std::optional<Outcome> digit(int digit);
    // Are the arrow keys and digits for the page, not for moving the drawing?
    virtual bool takesKeys() const { return false; }
    // Can nodes be selected by clicking on them?
    virtual bool selectsNodes() const { return false; }

    // A longer text that belongs to the content, like a list of forbidden combinations.
    // A page without one has no title for it.
    virtual std::string notesTitle() const { return ""; }
    virtual std::string notes() const { return ""; }
    Outcome setNotes(const std::string& text);

    virtual Picture picture() const = 0;
    virtual std::size_t count() const = 0;
    virtual std::string countText() const = 0; // "5 elements"
    // The content in a form that the value field takes: "4,8,15".
    virtual std::string asText() const = 0;
    std::uint64_t operationCount() const { return operationCount_; }

    virtual Outcome example() = 0;
    virtual Outcome random(std::uint64_t seed) = 0;
    virtual Outcome clear() = 0;
    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual Outcome undo() = 0;
    virtual Outcome redo() = 0;

    virtual std::string save() const = 0;
    // The content stays as it is if the text cannot be used. In a Markdown file only binary
    // trees are looked for among other text.
    virtual Outcome load(const std::string& text, bool markdown = false) = 0;

protected:
    virtual Outcome execute(const std::string& operation, const std::vector<Argument>& arguments) = 0;
    virtual Outcome applyChoice(std::size_t value);
    virtual Outcome applyNotes(const std::string& text);

    Frame frameNow(std::string caption, std::vector<NodeMark> marks = {}) const {
        return {std::make_shared<Picture>(picture()), std::move(marks), std::move(caption)};
    }

    TextWidth width_;
    std::uint64_t operationCount_ = 0;
};

// A page whose content is one value of the type State, with undo and redo.
template <typename State>
class StatePage : public Page {
public:
    using Page::Page;

    bool canUndo() const override { return !past_.empty(); }
    bool canRedo() const override { return !future_.empty(); }
    Outcome undo() override { return travel(past_, future_, "undone", "there is nothing to undo"); }
    Outcome redo() override { return travel(future_, past_, "done again", "there is nothing to do again"); }

protected:
    // Every change of the content goes through here.
    void change(State next) {
        past_.push_back(std::move(state_));
        state_ = std::move(next);
        future_.clear();
        // Large contents get a shorter history.
        const std::size_t most = 200000 / (count() + 1) + 20;
        if (past_.size() > most) past_.erase(past_.begin(), past_.end() - static_cast<std::ptrdiff_t>(most));
    }

    State state_{};

private:
    Outcome travel(std::vector<State>& from, std::vector<State>& to, const char* done, const char* nothing) {
        if (from.empty()) return Outcome::refused(nothing);
        to.push_back(std::move(state_));
        state_ = std::move(from.back());
        from.pop_back();
        return Outcome::success(std::string("The last change was ") + done + ".");
    }

    std::vector<State> past_;
    std::vector<State> future_;
};

// -- Helpers for the pages ---------------------------------------------------------------

// A value of a structure with its id in the picture.
struct Entry {
    std::int64_t value = 0;
    int id = 0;
};

// For a second node that stands for the same element, its id is moved by this number.
constexpr int kCopyOffset = 1 << 28;

// From a list of frames.
Animation animate(std::vector<Frame> frames);
// Goes through the nodes one by one; those that were passed stay marked. `caption` makes the
// text for a position in `nodes`.
Animation walk(std::shared_ptr<const Picture> picture, std::vector<int> nodes,
               std::function<std::string(std::size_t)> caption);
// One picture for each step is only made for contents up to this size.
constexpr std::size_t kMostAnimated = 1500;

// Nodes in rows with arrows between them; the width of a row grows with their number.
void placeRow(Picture& picture, std::vector<PictureNode> nodes, double top, bool arrows, double leastWidth = 720);
PictureNode valueNode(const TextWidth& width, const Entry& entry, Shape shape = Shape::Box);

// `count` random numbers from 1 to 99 (from -99 with `negative`); the same seed gives the same ones.
std::vector<std::int64_t> randomValues(std::uint64_t seed, std::size_t count, bool negative = false);

// Whole numbers separated by commas or spaces. false: `error` says which one is wrong.
bool parseValues(const std::string& text, std::vector<std::int64_t>& values, std::string& error);
// Exactly one number.
bool parseValue(const std::string& text, std::int64_t& value, std::string& error);

std::string quote(const std::string& text);
std::string plural(std::size_t count, const std::string& noun); // "1 element", "5 elements"
// "4, 8, 15"; long lists are shortened to their beginning.
std::string valueText(const std::vector<std::int64_t>& values, std::size_t most = 12);

// -- Files -------------------------------------------------------------------------------
//
//     # algoview 1 ring-queue
//     capacity: 10
//     DATA:
//     4,8,15
//
// The first line names the version and the kind of structure. A text without this line is a
// plain list file: comments, "DATA:", and one line of numbers.

struct FileContent {
    std::string kind;
    std::vector<std::pair<std::string, std::string>> settings;
    std::vector<std::pair<std::size_t, std::string>> data; // number and text of each line behind DATA:

    const std::string* setting(const std::string& name) const;
};

std::string writeFile(const std::string& kind, const std::vector<std::pair<std::string, std::string>>& settings,
                      const std::string& data);
// Reads a file for the page `kind`. Nothing if that is impossible; then `problem` is the answer,
// with an offer to switch the page if the file belongs to another one.
std::optional<FileContent> readFile(const std::string& text, const std::string& kind, Outcome& problem);
// The numbers of all data lines, separated by commas; `problem` names the line of a wrong one.
bool readNumbers(const FileContent& content, std::vector<std::int64_t>& values, Outcome& problem);

// The kind that a file names in its first line; empty if it names none.
std::string kindOfFile(const std::string& text);
// What is wrong with a first line that begins like the one of this program; empty if nothing is.
std::string firstLineProblem(const std::string& text);
// The kind of any file: a text with a line DATA: is a plain list, everything else a binary tree.
std::string guessKind(const std::string& text);
std::string titleOfKind(const std::string& kind);

// -- All pages ---------------------------------------------------------------------------

// Turns a word into the form in which it is stored: letters of all scripts without the
// difference between capital and small ones.
using FoldCase = std::function<std::u32string(const std::u32string&)>;

std::unique_ptr<Page> makeLinkedListPage(TextWidth width);
std::unique_ptr<Page> makeStackPage(TextWidth width);
std::unique_ptr<Page> makeRingQueuePage(TextWidth width);
std::unique_ptr<Page> makeHeapPage(TextWidth width);
std::unique_ptr<Page> makeSearchTreePage(TextWidth width);
std::unique_ptr<Page> makeTriePage(TextWidth width, FoldCase fold);
std::unique_ptr<Page> makeTwoStacksPage(TextWidth width);
std::unique_ptr<Page> makeBinaryTreePage(TextWidth width);
std::unique_ptr<Page> makeWheelsPage(TextWidth width);

std::vector<std::unique_ptr<Page>> makeAllPages(const TextWidth& width, const FoldCase& fold);
// The kinds of all pages, in their order.
const std::vector<std::string>& allKinds();

} // namespace algo
