// The file manager without a terminal: keys go in, pictures come out.
#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "files/preview.hpp"
#include "model/background.hpp"
#include "model/browser.hpp"
#include "model/operations.hpp"
#include "term/canvas.hpp"
#include "term/keys.hpp"
#include "term/line_editor.hpp"
#include "ui/commands.hpp"

namespace ui {

// Another program that gets the terminal for a while.
struct ProgramCall {
    std::vector<std::string> arguments;
    files::Place directory;
    bool look_only = false;  // the program must not offer ways to change something
};

struct Settings {
    files::Order order;
    bool show_hidden = true;
    bool read_only = false;
    bool is_root = false;
    std::string home;   // empty: there is none
    std::string trash;  // likewise
    std::string visual;
    std::string editor;
    std::string shell = "/bin/sh";
    mode_t mask = 022;
    // Returns why the program could not be started, or an empty text.
    std::function<std::string(const ProgramCall&)> run_program;
};

struct Message {
    std::string text;
    bool is_problem = false;
};

// Everything that is needed to draw a picture.
struct State {
    State(model::Browser start, Settings chosen) : browser(std::move(start)), settings(std::move(chosen)) {}

    model::Browser browser;
    Settings settings;
    bool exact_sizes = false;

    files::Preview preview;
    std::optional<Message> message;  // stays until the next key

    enum class Typing { nothing, command, search, filter };
    Typing typing = Typing::nothing;
    term::LineEditor editor;
    std::string hint;  // above the command line

    struct Question {
        std::string text;
        std::string choices;
        std::string short_choices;
        std::function<void(char)> answer;  // 0 for Enter and Esc
        std::string letters;               // the accepted ones; all others are ignored
        bool any_other_means_no = false;
        std::chrono::steady_clock::time_point since{};  // keys that were pressed before this time are not meant for it
    };
    std::optional<Question> question;

    struct Page {
        std::string title;
        std::vector<std::string> lines;
        std::size_t top = 0;
    };
    std::optional<Page> page;

    std::string progress;  // of a running action
};

class App {
public:
    App(std::shared_ptr<files::Os> os, model::Background background, Settings settings, files::Place start,
        const std::string& select);
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    void press(const term::Key& key);
    void resize(int rows, int columns);
    // Looks for changes by other programs; to be called about once a second.
    void refresh() { read_again(false); }
    // Takes over what the background has finished and waits for it, but not longer than until this time.
    void settle(std::chrono::steady_clock::time_point until);
    term::Canvas draw();

    bool ended() const { return ended_; }
    bool is_working() const { return job_ != nullptr; }
    // Cancels a running action and waits for its end. False if it has not ended by then.
    bool stop_working(std::chrono::steady_clock::time_point until);

    void show_message(const std::string& text, bool is_problem = false);
    const State& state() const { return state_; }

private:
    using Typing = State::Typing;

    // Keys
    void press_in_browser(const term::Key& key);
    void press_while_typing(const term::Key& key);
    void press_in_question(const term::Key& key);
    void press_in_page(const term::Key& key);
    void read_again(bool everything);
    void open_selected();
    void go(const std::function<void()>& step, const std::string& action);
    void next_order();
    void start_typing(Typing what, std::string text = {});
    void search_from(std::size_t begin, bool forward, bool including);
    void complete();

    // Commands
    void execute(const std::string& line);
    void run_command(const Command& command, const std::optional<std::string>& argument);
    void rename(const std::optional<std::string>& argument);
    void create(const Command& command, const std::string& name);
    void transfer(const Command& command, const std::string& target);
    void change_directory(const std::string& path);
    void set_permissions(const std::string& mode);
    void sort(const std::string& argument);
    void set(const std::string& argument);
    void run_editor(const files::Place& place, const std::string& name);
    void run_program(ProgramCall call, const std::string& action);
    void ask_before_deleting();
    void undo();
    void show_help(const std::string& command);
    void show_messages();
    std::string absolute(const std::string& path) const;

    // What the key u takes back at once.
    struct Step {
        std::string label;
        std::vector<model::Change> changes;
    };

    // Actions in the background
    struct Result {
        std::vector<model::Outcome> outcomes;
        files::Amount amount;
        model::TakenBack taken_back;
    };
    struct Job {
        std::string label;
        CommandId command;
        std::vector<model::Item> items;  // of the current round
        std::shared_ptr<files::Progress> progress = std::make_shared<files::Progress>();
        model::Pending<Result> pending;
        std::function<void(Result)> finished;
        // Collected over all rounds
        std::size_t total = 0;
        std::size_t done = 0;
        std::size_t deleted = 0;  // of these
        std::size_t left_as_they_were = 0;
        std::string renamed;  // the last name that was chosen to keep both
        bool cancelled = false;
        std::vector<model::Change> changes;
        std::vector<std::string> failures;       // with the name of the entry
        std::vector<std::string> left_out;
        std::vector<std::string> not_kept;
        std::vector<model::Item> taken;          // wait for an answer
        std::vector<model::Item> without_trash;  // likewise
        std::string trash_problem;
        bool needs_consent = false;              // likewise: `items` are to be deleted, with `inside` entries in them
        std::size_t inside = 0;
        std::vector<model::Item> answered;       // for the next round
        std::string select;                      // the new entry, if it is in the current directory
        std::string target;                      // as typed
    };
    void start_job(std::unique_ptr<Job> job, std::function<Result(model::Operations&)> work);
    void start_items(CommandId command, std::string label, std::vector<model::Item> items, std::string target = {});
    void start_round();
    void round_finished(const Result& result);
    void ask_what_is_open();
    void finish_job();
    void remember(Step step);
    std::string success_text(const Job& job) const;
    void collect_job(std::chrono::steady_clock::time_point until);
    void update_progress();

    void request_preview();
    void collect_preview(std::chrono::steady_clock::time_point until);

    std::shared_ptr<files::Os> os_;
    model::Background background_;
    std::shared_ptr<files::Trash> trash_;
    State state_;
    int rows_ = 24;
    int columns_ = 80;
    bool ended_ = false;

    // What a command works on: fixed when the command line is opened, so that later changes do not matter.
    struct Pinned {
        files::Place place;
        std::vector<std::string> names;
        std::vector<std::pair<dev_t, ino_t>> numbers;  // of these entries
    };
    std::vector<model::Item> pinned_items(model::Action action) const;
    void follow(const std::vector<files::Copied>& copied);
    Pinned pinned_;

    std::vector<std::string> history_;
    std::size_t history_position_ = 0;
    std::string unfinished_;
    std::string last_search_;
    std::string selected_before_;
    std::deque<Message> messages_;
    std::vector<Step> steps_;
    std::unique_ptr<Job> job_;
    // The key that is handled now has started what the next question is about, so whoever pressed it expects the question.
    bool question_expected_ = false;

    struct PreviewKey {
        std::shared_ptr<const files::Handle> directory;
        files::Entry entry;
        files::Order order;
        bool show_hidden = true;
        bool operator==(const PreviewKey& other) const;
    };
    std::optional<PreviewKey> shown_key_;    // of State::preview, or of what is being loaded
    std::optional<PreviewKey> loading_key_;  // of pending_preview_
    model::Pending<files::Preview> pending_preview_;
    std::chrono::steady_clock::time_point loading_since_{};
    std::shared_ptr<std::atomic<int>> loading_threads_ = std::make_shared<std::atomic<int>>(0);
};

}  // namespace ui
