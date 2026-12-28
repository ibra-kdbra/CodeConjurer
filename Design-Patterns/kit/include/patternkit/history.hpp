#pragma once

/// Command and Memento as a building block: changes of an object with undo, redo, macros and a mark for "saved".

#include <cstddef>
#include <deque>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

namespace patternkit {

/// A change of a Target that can be taken back. Both functions either succeed or throw and leave the
/// target as it was; the history relies on that.
template <class Target>
class Command {
public:
    virtual ~Command() = default;
    virtual void apply(Target& target) = 0;
    virtual void revert(Target& target) = 0;

    /// Called with the command that has just been applied after this one. If this command can stand for both,
    /// it changes itself and returns true; `next` is then thrown away. If it throws, the two remain separate steps,
    /// and it must not have changed itself.
    virtual bool merge(const Command& next) {
        static_cast<void>(next);
        return false;
    }
};

/// A macro failed in the middle, and one of the steps before it could not be taken back either. The history is
/// empty then, because nothing in it fits the target any more. The first failure is nested in this one.
struct HistoryLost : std::runtime_error {
    HistoryLost() : std::runtime_error("a change could neither be completed nor be taken back") {}
};

/// Remembers the changes of one target, which has to live longer. Not to be used by two threads at once.
/// A change that throws is not remembered and the exception goes to the caller; history and target are then
/// as before (except for HistoryLost). A command must not use the history that executes it, not even ask it for the
/// number of steps, because it is between two states then (std::logic_error).
template <class Target>
class History {
public:
    static constexpr std::size_t unlimited = std::numeric_limits<std::size_t>::max();

    /// At most `limit` steps can be undone; the oldest ones are forgotten.
    explicit History(Target& target, std::size_t limit = unlimited) : target_(target), limit_(limit) {}
    History(const History&) = delete;
    History& operator=(const History&) = delete;

    /// Applies the command and remembers it. What could be redone is forgotten.
    /// Throws std::invalid_argument for null.
    void run(std::unique_ptr<Command<Target>> command) {
        if (command == nullptr) throw std::invalid_argument("there is no command to run");
        check_idle();
        List& list = open_.empty() ? done_ : open_.back().list;
        change(list, [&] { command->apply(target_); });

        const bool state_was_saved = open_.empty() && saved_ == position() - 1;  // the place for this one is counted
        if (saved_ && *saved_ > position() - (open_.empty() ? 1 : 0)) saved_.reset();
        undone_.clear();
        // A merged step could not be undone up to the saved state, which lies in its middle.
        if (list.size() > 1 && !state_was_saved && merged(*list[list.size() - 2], *command)) {
            list.pop_back();
            return;
        }
        list.back() = std::move(command);
        forget_oldest();
    }

    /// The same with two functions that take a Target&.
    template <class Apply, class Revert>
    void run(Apply apply, Revert revert) {
        run(std::make_unique<Functions<Apply, Revert>>(std::move(apply), std::move(revert)));
    }

    /// Both return false if there is nothing to do, and throw std::logic_error while a macro is open.
    bool undo() {
        check_idle();
        check_no_macro();
        if (done_.empty()) return false;
        change(undone_, [this] { done_.back()->revert(target_); });
        undone_.back() = std::move(done_.back());
        done_.pop_back();
        return true;
    }
    bool redo() {
        check_idle();
        check_no_macro();
        if (undone_.empty()) return false;
        change(done_, [this] { undone_.back()->apply(target_); });
        done_.back() = std::move(undone_.back());
        undone_.pop_back();
        return true;
    }

    std::size_t undo_count() const {
        check_idle();
        return done_.size();
    }
    std::size_t redo_count() const {
        check_idle();
        return undone_.size();
    }

    /// Remembers the present state as the saved one; at the start it is the first state. Throws std::logic_error
    /// while a macro is open.
    void mark_saved() {
        check_idle();
        check_no_macro();
        saved_ = position();
    }
    /// True if undo, redo and new changes have led to exactly the saved state.
    bool is_saved() const {
        check_idle();
        for (const Open& macro : open_) {
            if (!macro.list.empty()) return false;
        }
        return saved_ == position();
    }

    /// Forgets all steps, but not the target. Throws std::logic_error while a macro is open.
    void clear() {
        check_idle();
        check_no_macro();
        const bool saved = is_saved();
        forget_everything();
        if (saved) saved_ = position();
    }

    /// Everything that is run during the life of this object becomes one step. Without commit() it is all taken
    /// back at the end. Macros may stand inside each other; an empty one leaves no step.
    /// A command must not destroy a macro of its history: a destructor cannot refuse, and the macro would stay open.
    class Macro {
    public:
        explicit Macro(History& history) : history_(history) {
            history_.check_idle();
            history_.open_.push_back(Open{++history_.last_macro_, {}});
            number_ = history_.last_macro_;
        }
        Macro(const Macro&) = delete;
        Macro& operator=(const Macro&) = delete;
        ~Macro() {
            try {
                roll_back();
            } catch (...) {
                // A destructor cannot report it. The history is empty now; see roll_back().
            }
        }

        /// Throws std::logic_error if the macro is finished already or another one inside it is open.
        void commit() {
            history_.check_idle();
            std::deque<Open>& open = history_.open_;
            if (open.empty() || open.back().number != number_) {
                throw std::logic_error("this macro is not the innermost open one");
            }
            if (!open.back().list.empty()) {
                auto steps = std::make_unique<Steps>();
                List& outer = open.size() == 1 ? history_.done_ : open[open.size() - 2].list;
                outer.emplace_back();
                // Nothing below can fail.
                steps->list.swap(open.back().list);
                outer.back() = std::move(steps);
            }
            open.pop_back();
            history_.forget_oldest();
        }

        /// Takes everything back now, also what is in open macros inside this one, and finishes them. Does nothing if
        /// the macro is finished. If a step cannot be taken back, the history is emptied and HistoryLost is thrown.
        void roll_back() {
            history_.check_idle();
            const auto is_open = [this] {
                for (const Open& macro : history_.open_) {
                    if (macro.number == number_) return true;
                }
                return false;
            };
            std::exception_ptr failure;
            while (is_open()) {
                try {
                    history_.take_back_innermost();
                } catch (...) {
                    failure = std::current_exception();  // the only one, because nothing is left to be taken back
                }
            }
            if (failure) std::rethrow_exception(failure);
        }

    private:
        History& history_;
        std::size_t number_ = 0;
    };

private:
    using List = std::deque<std::unique_ptr<Command<Target>>>;

    /// A macro that is not finished.
    struct Open {
        std::size_t number;
        List list;
    };

    template <class Apply, class Revert>
    class Functions final : public Command<Target> {
    public:
        Functions(Apply apply, Revert revert) : apply_(std::move(apply)), revert_(std::move(revert)) {}
        void apply(Target& target) override { apply_(target); }
        void revert(Target& target) override { revert_(target); }

    private:
        Apply apply_;
        Revert revert_;
    };

    /// A finished macro.
    struct Steps final : Command<Target> {
        List list;

        void apply(Target& target) override {
            std::size_t next = 0;
            try {
                for (; next < list.size(); ++next) list[next]->apply(target);
            } catch (...) {
                repair([&] {
                    while (next > 0) list[--next]->revert(target);
                });
                throw;
            }
        }
        void revert(Target& target) override {
            std::size_t next = list.size();
            try {
                for (; next > 0; --next) list[next - 1]->revert(target);
            } catch (...) {
                repair([&] {
                    for (; next < list.size(); ++next) list[next]->apply(target);
                });
                throw;
            }
        }
    };

    template <class Repair>
    static void repair(Repair action) {
        // The failure of the repair is less interesting than the first one, which goes along as the nested exception.
        const std::exception_ptr first = std::current_exception();
        bool repaired = true;
        try {
            action();
        } catch (...) {
            repaired = false;
        }
        if (repaired) return;
        try {
            std::rethrow_exception(first);
        } catch (...) {
            std::throw_with_nested(HistoryLost());
        }
    }

    /// Makes room in `list` before the target is changed, so that nothing can fail afterwards.
    template <class Action>
    void change(List& list, Action action) {
        list.emplace_back();
        busy_ = true;
        try {
            action();
        } catch (const HistoryLost&) {
            busy_ = false;
            forget_everything();
            throw;
        } catch (...) {
            busy_ = false;
            list.pop_back();
            throw;
        }
        busy_ = false;
    }

    bool merged(Command<Target>& last, const Command<Target>& next) {
        bool result = false;
        busy_ = true;
        try {
            result = last.merge(next);
        } catch (...) {
            result = false;
        }
        busy_ = false;
        return result;
    }

    void take_back_innermost() {
        List& list = open_.back().list;
        busy_ = true;
        try {
            for (; !list.empty(); list.pop_back()) list.back()->revert(target_);
        } catch (...) {
            busy_ = false;
            forget_everything();
            open_.pop_back();
            std::throw_with_nested(HistoryLost());
        }
        busy_ = false;
        open_.pop_back();
    }

    void forget_oldest() {
        while (done_.size() > limit_) {
            done_.pop_front();
            ++forgotten_;
        }
    }

    void forget_everything() {
        forgotten_ += done_.size() + 1;  // a number that no saved state has
        done_.clear();
        undone_.clear();
        for (Open& macro : open_) macro.list.clear();
        saved_.reset();
    }

    void check_idle() const {
        if (busy_) throw std::logic_error("a command must not use the history that executes it");
    }
    void check_no_macro() const {
        if (!open_.empty()) throw std::logic_error("this is not possible while a macro is open");
    }

    /// Number of steps from the very first state to the present one.
    std::size_t position() const { return forgotten_ + done_.size(); }

    Target& target_;
    std::size_t limit_;
    List done_;
    List undone_;             // the next one to redo is at the end
    std::deque<Open> open_;  // the innermost one at the end
    std::size_t last_macro_ = 0;
    std::size_t forgotten_ = 0;
    std::optional<std::size_t> saved_ = 0;  // as a position; none if it cannot be reached any more
    bool busy_ = false;
};

}  // namespace patternkit
