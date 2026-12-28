#include "ui/app.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <utility>

#include "model/permissions.hpp"
#include "term/text.hpp"
#include "ui/view.hpp"

namespace ui {
namespace {

using files::Failure;
using std::chrono::milliseconds;
using std::chrono::steady_clock;
using term::Key;

constexpr std::size_t most_steps = 100;
constexpr std::size_t most_messages = 500;

std::string in_quotes(const std::string& name) { return "\"" + name + "\""; }

std::string counted(std::size_t number, const std::string& one, const std::string& many) {
    return std::to_string(number) + " " + (number == 1 ? one : many);
}

// "" if the name can be used for a new entry.
std::string problem_with_name(const std::string& name) {
    if (name.empty()) return "a name is missing";
    if (name.find('/') != std::string::npos) return "a name must not contain /";
    if (name.find('\0') != std::string::npos) return "a name must not contain a zero byte";
    if (name == "." || name == "..") return "is not a name for an entry";
    return {};
}

}  // namespace

App::App(std::shared_ptr<files::Os> os, model::Background background, Settings settings, files::Place start,
         const std::string& select)
    : os_(std::move(os)),
      background_(std::move(background)),
      trash_(std::make_shared<files::Trash>(*os_, settings.trash)),
      state_(model::Browser(*os_, settings.order, settings.show_hidden), settings) {
    state_.browser.go(std::move(start), select);
    if (!select.empty()) {
        const files::Entry* entry = state_.browser.selected();
        if (!entry || entry->name != select) show_message(in_quotes(select) + " is hidden; the key . shows it");
    }
}

App::~App() = default;

void App::resize(int rows, int columns) {
    rows_ = rows;
    columns_ = columns;
}

term::Canvas App::draw() {
    state_.browser.fit(list_height(rows_));
    if (state_.page) {
        const std::size_t height = static_cast<std::size_t>(std::max(rows_ - 2, 1));
        const std::size_t count = wrapped(state_.page->lines, columns_).size();
        state_.page->top = std::min(state_.page->top, count > height ? count - height : 0);
    }
    update_progress();
    return ui::draw(state_, rows_, columns_);
}

void App::show_message(const std::string& text, bool is_problem) {
    state_.message = Message{text, is_problem};
    messages_.push_back(*state_.message);
    if (messages_.size() > most_messages) messages_.pop_front();
}

void App::read_again(bool everything) {
    std::string notice;
    state_.browser.refresh(notice, everything);
    if (!notice.empty()) show_message(notice, true);
}

// ---------------------------------------------------------------------------------------------------------- keys

void App::press(const Key& key) {
    question_expected_ = false;
    if (state_.question) {
        press_in_question(key);
    } else {
        state_.message.reset();
        if (state_.page) {
            press_in_page(key);
        } else if (state_.typing != Typing::nothing) {
            press_while_typing(key);
        } else {
            press_in_browser(key);
        }
    }
    ask_what_is_open();
    question_expected_ = false;
}

void App::go(const std::function<void()>& step, const std::string& action) {
    try {
        step();
    } catch (const Failure& failure) {
        show_message(action + ": " + failure.reason(), true);
    }
}

void App::press_in_browser(const Key& key) {
    model::Browser& browser = state_.browser;
    const auto page = static_cast<long long>(list_height(rows_));
    switch (key.name) {
        case Key::Name::up: return browser.move(-1);
        case Key::Name::down: return browser.move(1);
        case Key::Name::page_up: return browser.move(-page);
        case Key::Name::page_down: return browser.move(page);
        case Key::Name::home: return browser.move_to(0);
        case Key::Name::end: return browser.move_to(browser.count());
        case Key::Name::right:
        case Key::Name::enter: return open_selected();
        case Key::Name::left:
        case Key::Name::backspace: return go([&] { browser.leave(); }, "parent directory");
        case Key::Name::function:
            if (key.number == 1) return show_help({});
            if (key.number == 5) return read_again(true);
            return;
        case Key::Name::escape:
            if (job_) {
                job_->progress->cancelled = true;
            } else if (!browser.filter().empty()) {
                browser.set_filter({});
            } else {
                browser.clear_marks();
            }
            return;
        case Key::Name::control:
            if (key.is_control('c')) ended_ = true;
            return;
        case Key::Name::character: break;
        default: return;  // pasted text is never taken for keys
    }
    if (key.text.size() != 1) return;
    switch (key.text[0]) {
        case 'k': return browser.move(-1);
        case 'j': return browser.move(1);
        case 'g': return browser.move_to(0);
        case 'G': return browser.move_to(browser.count());
        case 'l': return open_selected();
        case 'h': return go([&] { browser.leave(); }, "parent directory");
        case '~': return change_directory({});
        case '-':
            if (!browser.can_go_back()) return show_message("there is no directory before this one");
            return go([&] { browser.go_back(); }, "directory before");
        case '.':
            browser.show_hidden(!browser.shows_hidden());
            return show_message(browser.shows_hidden() ? "entries with a dot are shown" : "entries with a dot are hidden");
        case '/': return start_typing(Typing::search);
        case 'n':
        case 'N':
            if (last_search_.empty()) return show_message("nothing has been searched yet; the key is /");
            return search_from(browser.position(), key.is('n'), false);
        case 'f': return start_typing(Typing::filter, browser.filter());
        case ' ': return browser.toggle_mark();
        case 'r': return read_again(true);
        case 'u':
            if (state_.settings.read_only) return show_message("taking back is switched off by --read-only", true);
            return undo();
        case 's': return next_order();
        case ':':
            if (job_) return show_message("wait until " + job_->label + " has ended, or cancel it with Esc", true);
            pinned_ = {browser.here(), {}, {}};
            for (const files::Entry* entry : browser.target_entries()) {
                pinned_.names.push_back(entry->name);
                pinned_.numbers.emplace_back(entry->device, entry->number);
            }
            return start_typing(Typing::command);
        case '?': return show_help({});
        case 'q': {
            if (!job_) {
                ended_ = true;
                return;
            }
            State::Question question;
            question.text = job_->label + " is still running. Cancel it and quit?";
            question.choices = question.short_choices = "[y/N]";
            question.letters = "yYnN";
            question.any_other_means_no = true;
            question.answer = [this](char answer) {
                if (answer == 'y' || answer == 'Y') ended_ = true;
            };
            state_.question = std::move(question);
            return;
        }
        default: return;
    }
}

void App::open_selected() {
    const files::Entry* entry = state_.browser.selected();
    if (!entry) return;
    const std::string name = entry->name;
    const std::string action = "open " + in_quotes(name);
    if (entry->leads_to_directory()) return go([&] { state_.browser.enter_selected(); }, action);
    if (entry->is_broken_link()) {
        const std::string link = entry->target_error == ENOENT ? " is " : ": ";
        return show_message(action + ": the target " + in_quotes(entry->target) + link + files::target_problem(*entry), true);
    }
    if (entry->kind == files::Kind::unknown) return show_message(action + ": " + Failure{{}, entry->error, {}}.reason(), true);
    const files::Kind kind = entry->kind == files::Kind::link ? *entry->target_kind : entry->kind;
    if (kind != files::Kind::file) return show_message(action + ": only directories and files can be opened", true);
    run_editor(state_.browser.here(), name);
}

void App::next_order() {
    constexpr files::SortBy cycle[] = {files::SortBy::name, files::SortBy::size, files::SortBy::time, files::SortBy::type,
                                       files::SortBy::bytes};
    files::Order order = state_.browser.order();
    const auto now = std::find(std::begin(cycle), std::end(cycle), order.by);
    order.by = now + 1 == std::end(cycle) ? cycle[0] : now[1];
    state_.browser.set_order(order);
    show_message("sorted by " + std::string(files::name_of(order.by)));
}

void App::press_in_question(const Key& key) {
    if (steady_clock::now() < state_.question->since) return;
    char letter = 0;
    if (key.name == Key::Name::character && key.text.size() == 1) letter = key.text[0];
    const bool given_up = key.name == Key::Name::enter || key.name == Key::Name::escape;
    if (key.name == Key::Name::paste || key.name == Key::Name::control) {
        if (!key.is_control('c')) return;
        ended_ = true;
    }
    if (!given_up && !ended_) {
        const bool known = letter != 0 && state_.question->letters.find(letter) != std::string::npos;
        if (!known && !state_.question->any_other_means_no) return;
        if (!known) letter = 0;
    }
    const State::Question question = std::move(*state_.question);
    state_.question.reset();
    question.answer(given_up || ended_ ? '\0' : letter);
}

void App::press_in_page(const Key& key) {
    State::Page& page = *state_.page;
    const std::size_t height = static_cast<std::size_t>(std::max(rows_ - 2, 1));
    const auto up = [&](std::size_t lines) { page.top -= std::min(page.top, lines); };
    if (key.name == Key::Name::up || key.is('k')) return up(1);
    if (key.name == Key::Name::down || key.is('j') || key.name == Key::Name::enter) {
        ++page.top;  // draw() keeps it inside
        return;
    }
    if (key.name == Key::Name::page_up) return up(height);
    if (key.name == Key::Name::page_down || key.is(' ')) {
        page.top += height;
        return;
    }
    if (key.name == Key::Name::home || key.is('g')) {
        page.top = 0;
        return;
    }
    if (key.name == Key::Name::end || key.is('G')) {
        page.top = page.lines.size();
        return;
    }
    if (key.is_control('c')) ended_ = true;
    const bool closes = key.name == Key::Name::escape || key.is('q') || key.is('?') || key.name == Key::Name::left ||
                        key.name == Key::Name::function;
    if (closes) state_.page.reset();
}

void App::start_typing(Typing what, std::string text) {
    state_.typing = what;
    state_.editor.replace(std::move(text));
    state_.hint.clear();
    history_position_ = history_.size();
    unfinished_.clear();
    const files::Entry* selected = state_.browser.selected();
    selected_before_ = selected ? selected->name : std::string();
}

void App::press_while_typing(const Key& key) {
    const Typing what = state_.typing;
    state_.hint.clear();
    if (key.is_control('c')) {
        ended_ = true;
        return;
    }
    if (key.name == Key::Name::escape) {
        state_.typing = Typing::nothing;
        if (what == Typing::filter) state_.browser.set_filter({});
        if (what == Typing::search) state_.browser.select(selected_before_);
        return;
    }
    if (key.name == Key::Name::enter) {
        state_.typing = Typing::nothing;
        if (what == Typing::command) {
            const std::string line = state_.editor.text();
            if (line.find_first_not_of(' ') == std::string::npos) return;
            if (history_.empty() || history_.back() != line) history_.push_back(line);
            if (history_.size() > most_messages) history_.erase(history_.begin());
            execute(line);
        }
        return;
    }
    if (what == Typing::command) {
        if (key.name == Key::Name::tab) return complete();
        if (key.name == Key::Name::up || key.name == Key::Name::down) {
            const bool up = key.name == Key::Name::up;
            if (up ? history_position_ == 0 : history_position_ == history_.size()) return;
            if (history_position_ == history_.size()) unfinished_ = state_.editor.text();
            history_position_ += up ? -1 : 1;
            state_.editor.replace(history_position_ == history_.size() ? unfinished_ : history_[history_position_]);
            return;
        }
    }
    if (!state_.editor.handle(key)) return;
    if (what == Typing::filter) state_.browser.set_filter(state_.editor.text());
    if (what == Typing::search) {
        state_.browser.select(selected_before_);
        last_search_ = state_.editor.text();
        if (!last_search_.empty()) search_from(state_.browser.position(), true, true);
    }
}

void App::search_from(std::size_t begin, bool forward, bool including) {
    model::Browser& browser = state_.browser;
    const std::size_t count = browser.count();
    for (std::size_t step = including ? 0 : 1; step <= count && count > 0; ++step) {
        const std::size_t index = (begin + (forward ? step : count - step)) % count;
        if (term::contains_ignoring_case(browser.entry(index).name, last_search_)) return browser.move_to(index);
    }
    const std::string text = "no entry contains " + in_quotes(last_search_);
    if (state_.typing == Typing::nothing) return show_message(text, true);
    state_.hint = text;
}

void App::complete() {
    term::LineEditor& editor = state_.editor;
    const std::string before = editor.text().substr(0, editor.cursor());
    const std::string after = editor.text().substr(editor.cursor());
    const std::size_t word = std::min(before.find_first_not_of(' '), before.size());
    const std::size_t space = before.find(' ', word);

    std::string beginning;  // what the candidates have to begin with
    std::string kept;       // what stands before that
    std::vector<std::string> candidates;
    if (space == std::string::npos) {
        beginning = before.substr(word);
        kept = before.substr(0, word);
        for (const Command& command : commands()) candidates.emplace_back(command.name);
    } else {
        std::size_t start = space + 1;
        if (start < before.size() && (before[start] == '"' || before[start] == '\'')) ++start;
        const std::size_t slash = before.rfind('/');
        const std::size_t name = slash == std::string::npos || slash < start ? start : slash + 1;
        beginning = before.substr(name);
        kept = before.substr(0, name);
        std::string directory = before.substr(start, name - start);
        std::vector<std::string> names;
        try {
            const files::Handle handle =
                directory.empty() ? files::open_below(*os_, pinned_.place.handle->get(), ".")
                                  : files::open_directory(*os_, absolute(directory));
            os_->list(handle.get(), names);
            for (std::string& candidate : names) {
                if (candidate.compare(0, beginning.size(), beginning) != 0) continue;
                if (beginning.empty() && candidate[0] == '.') continue;
                struct stat info {};
                const bool is_directory = os_->stat_at(handle.get(), candidate, info, true) == 0 && S_ISDIR(info.st_mode);
                candidates.push_back(is_directory ? candidate + "/" : candidate);
            }
        } catch (const Failure&) {
        }
    }
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                    [&](const std::string& text) { return text.compare(0, beginning.size(), beginning) != 0; }),
                     candidates.end());
    if (candidates.empty()) {
        state_.hint = "nothing begins with this";
        return;
    }
    std::sort(candidates.begin(), candidates.end());
    std::string common = candidates.front();
    for (const std::string& candidate : candidates) {
        const std::size_t length = std::min(common.size(), candidate.size());
        const auto end = std::mismatch(common.begin(), common.begin() + static_cast<std::ptrdiff_t>(length), candidate.begin());
        common.erase(end.first, common.end());
    }
    // Not in the middle of a character, otherwise something would be shown that no name contains.
    while (common.size() > beginning.size() && !term::is_valid_utf8(common) && candidates.size() > 1) common.pop_back();
    if (candidates.size() > 1) {
        for (const std::string& candidate : candidates) {
            if (state_.hint.size() > 2000) break;
            state_.hint += (state_.hint.empty() ? "" : "  ") + candidate;
        }
    } else if (space == std::string::npos) {
        common += ' ';
    }
    if (common.size() <= beginning.size()) return;
    editor.replace(after);
    editor.handle(Key{Key::Name::home, {}, 0});
    editor.insert(kept + common);
}

// ------------------------------------------------------------------------------------------------------ commands

void App::execute(const std::string& line) {
    const ParsedLine parsed = parse_line(line);
    const Command* command = find_command(parsed.name);
    if (!command) {
        const std::string_view similar = similar_command(parsed.name);
        return show_message("unknown command " + in_quotes(parsed.name) +
                                (similar.empty() ? "; :help lists all" : "; did you mean " + in_quotes(std::string(similar)) + "?"),
                            true);
    }
    if (state_.settings.read_only && command->forbidden_when_read_only) {
        return show_message(std::string(command->name) + " is switched off by --read-only", true);
    }
    run_command(*command, parsed.argument);
}

void App::run_command(const Command& command, const std::optional<std::string>& argument) {
    const std::string name(command.name);
    const std::string text = unquoted(argument.value_or(""));
    if (command.arguments.empty() && !text.empty()) return show_message(name + " takes no argument", true);
    const bool needs_argument = !command.arguments.empty() && command.arguments[0] != '[' &&
                                command.id != CommandId::rename && command.id != CommandId::sort &&
                                command.id != CommandId::set;
    if (needs_argument && text.empty()) {
        return show_message(name + " needs an argument: " + name + " " + std::string(command.arguments), true);
    }

    switch (command.id) {
        case CommandId::quit: ended_ = true; return;
        case CommandId::make_directory:
        case CommandId::make_file: return create(command, text);
        case CommandId::change_directory: return change_directory(text);
        case CommandId::sort: return sort(argument.value_or(""));
        case CommandId::set: return set(argument.value_or(""));
        case CommandId::undo: return undo();
        case CommandId::help: return show_help(text);
        case CommandId::messages: return show_messages();
        case CommandId::shell:
            return run_program({{state_.settings.shell}, state_.browser.here(), false}, "shell");
        default: break;
    }

    if (pinned_.names.empty()) return show_message(name + ": there is no entry", true);
    switch (command.id) {
        case CommandId::trash: return start_items(command.id, name, pinned_items(model::Action::trash));
        case CommandId::remove: return ask_before_deleting();
        case CommandId::rename: return rename(argument);
        case CommandId::copy:
        case CommandId::move: return transfer(command, text);
        case CommandId::permissions: return set_permissions(text);
        case CommandId::open:
        case CommandId::edit: {
            if (pinned_.names.size() > 1) return show_message(name + " works on one entry", true);
            if (command.id == CommandId::edit) return run_editor(pinned_.place, pinned_.names[0]);
            const std::string& entry = pinned_.names[0];
            // Without the dot xdg-open could take the name for an option or, as "mailto:x", for an address.
            return run_program({{"xdg-open", "./" + entry}, pinned_.place, false},
                               "open " + in_quotes(entry));
        }
        default: return;
    }
}

void App::rename(const std::optional<std::string>& argument) {
    if (pinned_.names.size() > 1) return show_message("rename works on one entry", true);
    const std::string& name = pinned_.names[0];
    if (!argument || argument->empty()) return start_typing(Typing::command, "rename " + quoted(name));
    const std::string new_name = unquoted(*argument);
    const std::string label = "rename " + in_quotes(name) + " to " + in_quotes(new_name);
    if (const std::string problem = problem_with_name(new_name); !problem.empty()) {
        return show_message(label + ": " + problem, true);
    }
    if (new_name == name) return show_message(in_quotes(name) + " is called so already");
    start_items(CommandId::rename, label,
                {{model::Action::rename, pinned_.place, name, pinned_.place, new_name, model::IfTaken::ask, 0, 0}}, new_name);
}

void App::create(const Command& command, const std::string& name) {
    const std::string label = std::string(command.name) + " " + in_quotes(name);
    if (const std::string problem = problem_with_name(name); !problem.empty()) {
        return show_message(label + ": " + problem, true);
    }
    files::Progress progress;
    model::Operations operations(*os_, *trash_, progress);
    const bool directory = command.id == CommandId::make_directory;
    const files::Place place = pinned_.place;
    const model::Outcome outcome = directory ? operations.make_directory(place, name) : operations.make_file(place, name);
    refresh();
    if (state_.browser.here().path == place.path) state_.browser.select(name);
    if (outcome.state != model::Outcome::State::done) return show_message(label + ": " + outcome.failure.reason(), true);
    remember({label, outcome.changes});
    show_message(in_quotes(name) + " was created");
}

std::string App::absolute(const std::string& path) const {
    const std::string text = files::without_tilde(path, state_.settings.home);
    return files::normalized(text[0] == '/' ? text : files::join(pinned_.place.path, text));
}

void App::transfer(const Command& command, const std::string& target) {
    const bool several = pinned_.names.size() > 1;
    const std::string what = several ? counted(pinned_.names.size(), "entry", "entries") : in_quotes(pinned_.names[0]);
    const std::string label = std::string(command.name) + " " + what + " to " + in_quotes(target);
    const std::string path = absolute(target);

    // The directory that is open already is used as it is, so a very long path does not matter.
    const auto open_place = [&](const std::string& directory) {
        if (directory == pinned_.place.path) return pinned_.place;
        return files::Place{directory, std::make_shared<files::Handle>(files::open_directory(*os_, directory))};
    };
    files::Place into;
    std::string new_name;  // empty: into the directory, with the old names
    try {
        into = open_place(path);
    } catch (const Failure& failure) {
        // Nothing has this name, or something that is no directory: then it is the new name of a single entry.
        const bool can_be_new = (failure.error == ENOENT || failure.error == ENOTDIR || failure.error == ELOOP) &&
                                !several && target.back() != '/';
        if (!can_be_new) return show_message(label + ": " + failure.reason(), true);
        new_name = files::name_of(path);
        try {
            into = open_place(files::parent_of(path));
        } catch (const Failure& above) {
            return show_message(label + ": " + in_quotes(files::parent_of(path)) + ": " + above.reason(), true);
        }
    }

    const model::Action action = command.id == CommandId::copy ? model::Action::copy : model::Action::move;
    std::vector<model::Item> items;
    for (const std::string& name : pinned_.names) {
        items.push_back({action, pinned_.place, name, into, new_name.empty() ? name : new_name, model::IfTaken::ask, 0, 0});
    }
    start_items(command.id, label, std::move(items), target);
}

void App::change_directory(const std::string& path) {
    const std::string& home = state_.settings.home;
    if (path == "-") return press_in_browser(Key{Key::Name::character, "-", 0});
    if (path.empty() && home.empty()) return show_message("there is no home directory", true);
    pinned_.place = state_.browser.here();
    const std::string target = path.empty() ? home : absolute(path);
    go([&] { state_.browser.go(target); }, "cd " + in_quotes(path.empty() ? "~" : path));
}

void App::set_permissions(const std::string& mode) {
    files::Progress progress;
    model::Operations operations(*os_, *trash_, progress);
    Step step{"chmod " + mode, {}};
    std::vector<std::string> failures;
    for (const std::string& name : pinned_.names) {
        const files::Entry entry = files::examine(*os_, pinned_.place.handle->get(), name);
        const auto wanted = model::parse_permissions(mode, entry.mode, entry.kind == files::Kind::directory, state_.settings.mask);
        if (!wanted) return show_message("chmod: " + in_quotes(mode) + " is neither like 644 nor like u+x", true);
        const model::Outcome outcome = operations.set_permissions(pinned_.place, name, *wanted);
        if (outcome.state == model::Outcome::State::done) {
            step.changes.insert(step.changes.end(), outcome.changes.begin(), outcome.changes.end());
            state_.browser.unmark(name);
        } else {
            failures.push_back(in_quotes(name) + ": " + outcome.failure.reason());
        }
    }
    const std::size_t total = pinned_.names.size();
    remember(std::move(step));
    refresh();
    if (failures.empty()) return show_message("chmod " + mode + ": " + counted(total, "entry", "entries") + " changed");
    if (total == 1) return show_message("chmod " + failures.front(), true);
    show_message("chmod " + mode + ": " + std::to_string(failures.size()) + " of " + std::to_string(total) + " failed, " +
                     failures.front(), true);
}

void App::sort(const std::string& argument) {
    files::Order order = state_.browser.order();
    const auto words = split_words(argument);
    if (!words) return show_message("sort: a quotation mark is missing", true);
    bool key_given = false;
    bool reverse = false;
    for (const std::string& word : *words) {
        if (word == "reverse") {
            reverse = true;
        } else if (const auto by = files::parse_sort(word); by && !key_given) {
            order.by = *by;
            key_given = true;
        } else {
            return show_message("sort: " + in_quotes(word) + " is none of name, bytes, size, time, type and reverse", true);
        }
    }
    if (!words->empty()) order.reversed = reverse;
    state_.browser.set_order(order);
    show_message("sorted by " + std::string(files::name_of(order.by)) + (order.reversed ? ", reversed" : ""));
}

void App::set(const std::string& argument) {
    const auto words = split_words(argument);
    if (!words) return show_message("set: a quotation mark is missing", true);
    files::Order order = state_.browser.order();
    bool hidden = state_.browser.shows_hidden();
    bool bytes = state_.exact_sizes;
    for (const std::string& word : *words) {
        const bool on = word.compare(0, 2, "no") != 0;
        const std::string name = on ? word : word.substr(2);
        if (name == "hidden") {
            hidden = on;
        } else if (name == "dirsfirst") {
            order.directories_first = on;
        } else if (name == "bytes") {
            bytes = on;
        } else {
            return show_message("set: " + in_quotes(word) + " is none of hidden, dirsfirst and bytes", true);
        }
    }
    state_.exact_sizes = bytes;
    state_.browser.show_hidden(hidden);
    state_.browser.set_order(order);
    show_message(std::string(hidden ? "hidden" : "nohidden") + (order.directories_first ? " dirsfirst" : " nodirsfirst") +
                 (bytes ? " bytes" : " nobytes"));
}

void App::run_editor(const files::Place& place, const std::string& name) {
    const Settings& settings = state_.settings;
    const std::string action = (settings.read_only ? "show " : "edit ") + in_quotes(name);
    std::vector<std::string> arguments;
    if (!settings.read_only) {
        for (const std::string& choice : {settings.visual, settings.editor}) {
            const auto words = split_words(choice);
            if (!words) return show_message(action + ": a quotation mark is missing in " + choice, true);
            if (!words->empty()) {
                arguments = *words;
                break;
            }
        }
    }
    if (arguments.empty()) arguments = {"less"};
    // Otherwise the name could be taken for an option; + starts a command in vi and less.
    arguments.push_back(name[0] == '-' || name[0] == '+' ? "./" + name : name);
    run_program({arguments, place, settings.read_only}, action);
}

void App::run_program(ProgramCall call, const std::string& action) {
    const std::string program = call.arguments[0];
    const std::string problem = state_.settings.run_program ? state_.settings.run_program(call) : "not possible here";
    refresh();
    if (!problem.empty()) show_message(action + ": " + program + ": " + problem, true);
}

void App::show_help(const std::string& name) {
    if (name.empty()) {
        state_.page = State::Page{"Help", help_lines(state_.settings.read_only), 0};
        return;
    }
    const Command* command = find_command(name);
    if (!command) return show_message("there is no command " + in_quotes(name), true);
    const std::string arguments = command->arguments.empty() ? std::string() : " " + std::string(command->arguments);
    show_message(std::string(command->name) + arguments + ": " + std::string(command->help));
}

void App::show_messages() {
    State::Page page{"Messages", {}, 0};
    for (const Message& message : messages_) page.lines.push_back(message.text);
    if (page.lines.empty()) page.lines.push_back("(no messages)");
    page.top = page.lines.size();  // the newest one is at the end
    state_.page = std::move(page);
}

// ------------------------------------------------------------------------------------------------------- actions

// The entries that were visible when the command line was opened, to be thrown away or deleted.
std::vector<model::Item> App::pinned_items(model::Action action) const {
    std::vector<model::Item> items;
    for (std::size_t index = 0; index < pinned_.names.size(); ++index) {
        const auto [device, number] = pinned_.numbers[index];
        items.push_back({action, pinned_.place, pinned_.names[index], {}, {}, model::IfTaken::ask, device, number});
    }
    return items;
}

void App::start_job(std::unique_ptr<Job> job, std::function<Result(model::Operations&)> work) {
    job_ = std::move(job);
    job_->pending = model::Pending<Result>::start(
        background_, [os = os_, trash = trash_, progress = job_->progress, work = std::move(work)] {
            model::Operations operations(*os, *trash, *progress);
            return work(operations);
        });
    // Most actions take no noticeable time. Waiting a little lets the next key, which may have been typed already, see
    // their result.
    collect_job(steady_clock::now() + milliseconds(100));
}

void App::start_items(CommandId command, std::string label, std::vector<model::Item> items, std::string target) {
    auto job = std::make_unique<Job>();
    job->label = std::move(label);
    if (command == CommandId::trash || command == CommandId::remove) {
        job->label += " " + (items.size() == 1 ? in_quotes(items[0].name) : counted(items.size(), "entry", "entries"));
    }
    job->command = command;
    job->total = items.size();
    job->items = std::move(items);
    job->target = std::move(target);
    job_ = std::move(job);
    start_round();
}

void App::start_round() {
    question_expected_ = true;
    auto job = std::move(job_);
    job->finished = [this](const Result& result) { round_finished(result); };
    const auto items = job->items;
    const auto progress = job->progress;
    start_job(std::move(job), [items, progress](model::Operations& operations) {
        Result result;
        for (const model::Item& item : items) {
            if (progress->cancelled) {
                result.outcomes.emplace_back();
                result.outcomes.back().state = model::Outcome::State::cancelled;
            } else {
                result.outcomes.push_back(operations.perform(item));
            }
        }
        return result;
    });
}

void App::round_finished(const Result& result) {
    using State = model::Outcome::State;
    Job& job = *job_;
    const std::vector<model::Item> items = std::exchange(job.items, {});
    for (std::size_t index = 0; index < items.size(); ++index) {
        const model::Item& item = items[index];
        const model::Outcome& outcome = result.outcomes[index];
        job.changes.insert(job.changes.end(), outcome.changes.begin(), outcome.changes.end());
        switch (outcome.state) {
            case State::done:
                ++job.done;
                if (item.action == model::Action::remove) ++job.deleted;
                if (!outcome.final_name.empty() && outcome.final_name != item.new_name) job.renamed = outcome.final_name;
                job.left_out.insert(job.left_out.end(), outcome.left_out.begin(), outcome.left_out.end());
                job.not_kept.insert(job.not_kept.end(), outcome.not_kept.begin(), outcome.not_kept.end());
                follow(outcome.copied);
                // The user may be somewhere else by now.
                if (item.from.path == state_.browser.here().path) state_.browser.unmark(item.name);
                if (job.select.empty() && item.to.path == state_.browser.here().path) job.select = outcome.final_name;
                break;
            case State::taken: job.taken.push_back(item); break;
            case State::no_trash:
                job.without_trash.push_back(item);
                if (job.trash_problem.empty()) job.trash_problem = outcome.failure.reason();
                break;
            case State::failed: {
                const std::string& entry = outcome.failure.entry;
                const bool inside = !entry.empty() && entry != item.name && entry != item.new_name;
                const std::string reason = (inside ? in_quotes(entry) + ": " : "") + outcome.failure.reason();
                job.failures.push_back(job.total == 1 ? reason : in_quotes(item.name) + ": " + reason);
                break;
            }
            case State::cancelled: job.cancelled = true; break;
        }
    }
    if (job.cancelled) {
        job.taken.clear();
        job.without_trash.clear();
    }
    if (job.taken.empty() && job.without_trash.empty()) finish_job();
}

// Asks what the last round has left open, one after the other, as soon as nothing else has the keys.
void App::ask_what_is_open() {
    if (!job_ || job_->pending.active() || state_.question || state_.page || state_.typing != Typing::nothing || ended_) return;
    Job& job = *job_;
    State::Question question;
    // If the question appears while the user is moving around, the keys of that moment are not an answer.
    if (!question_expected_) question.since = steady_clock::now() + milliseconds(500);

    if (job.needs_consent) {
        const std::size_t count = job.items.size();
        question.text = "Delete " + (count == 1 ? in_quotes(job.items[0].name) : counted(count, "entry", "entries"));
        if (job.inside > 0) question.text += " with " + counted(job.inside, "entry", "entries") + " inside";
        question.text += " for good? This cannot be taken back.";
        question.choices = question.short_choices = "[y/N]";
        question.letters = "yYnN";
        question.any_other_means_no = true;
        question.answer = [this](char letter) {
            std::vector<model::Item> items = std::move(job_->items);
            job_.reset();
            if (letter != 'y' && letter != 'Y') return show_message("delete: nothing was changed");
            start_items(CommandId::remove, "delete", std::move(items));
        };
    } else if (!job.taken.empty()) {
        question.text = in_quotes(job.taken.front().new_name) + " exists.";
        question.choices = "[r]eplace, [k]eep both, [c]ancel";
        question.short_choices = "[r/k/C]";
        if (job.taken.size() > 1) question.choices += "; R, K, C for all";
        question.letters = "rRkKcC";
        question.answer = [this](char letter) {
            Job& job = *job_;
            const bool all = letter == 'R' || letter == 'K' || letter == 'C';
            const std::size_t count = all ? job.taken.size() : 1;
            for (std::size_t index = 0; index < count; ++index) {
                model::Item item = job.taken[index];
                if (letter == 'r' || letter == 'R' || letter == 'k' || letter == 'K') {
                    item.if_taken = letter == 'r' || letter == 'R' ? model::IfTaken::replace : model::IfTaken::keep_both;
                    job.answered.push_back(std::move(item));
                } else {
                    ++job.left_as_they_were;
                }
            }
            job.taken.erase(job.taken.begin(), job.taken.begin() + static_cast<std::ptrdiff_t>(count));
            question_expected_ = true;  // the next one of the same kind
            if (!job.taken.empty()) return;
            job.items = std::exchange(job.answered, {});
            if (!job.items.empty()) return start_round();
            if (job.without_trash.empty()) finish_job();
        };
    } else {
        const std::size_t count = job.without_trash.size();
        const std::string what = count == 1 ? in_quotes(job.without_trash.front().name) : counted(count, "entry", "entries");
        question.text = what + " cannot go to the trash: " + job.trash_problem + ". Delete for good, with no way back?";
        question.choices = question.short_choices = "[y/N]";
        question.letters = "yYnN";
        question.any_other_means_no = true;
        question.answer = [this](char letter) {
            Job& job = *job_;
            job.items = std::exchange(job.without_trash, {});
            if (letter != 'y' && letter != 'Y') {
                job.left_as_they_were += job.items.size();
                job.items.clear();
                return finish_job();
            }
            for (model::Item& item : job.items) item.action = model::Action::remove;
            start_round();
        };
    }
    state_.question = std::move(question);
}

std::string App::success_text(const Job& job) const {
    switch (job.command) {
        case CommandId::trash:
        case CommandId::remove: {
            const std::size_t in_trash = job.done - job.deleted;
            std::string text = job.label + ": ";
            if (job.done == 1) return text + (in_trash > 0 ? "in the trash, u takes this back" : "deleted for good");
            if (in_trash > 0) text += counted(in_trash, "entry is", "entries are") + " in the trash, u takes this back";
            if (in_trash > 0 && job.deleted > 0) text += "; ";
            if (job.deleted > 0) text += counted(job.deleted, "entry was", "entries were") + " deleted for good";
            return text;
        }
        default:
            if (job.renamed.empty()) return job.label + ": done";
            return job.label + ": done, " + (job.total == 1 ? "with the name " : "one of them with the name ") + in_quotes(job.renamed);
    }
}

void App::remember(Step step) {
    if (step.changes.empty()) return;
    steps_.push_back(std::move(step));
    if (steps_.size() > most_steps) steps_.erase(steps_.begin());
}

// Entries that were moved by copying have new numbers. The steps before must recognise them.
void App::follow(const std::vector<files::Copied>& copied) {
    if (copied.empty()) return;
    std::vector<model::Change*> changes;
    for (Step& step : steps_) {
        for (model::Change& change : step.changes) changes.push_back(&change);
    }
    model::follow(changes, copied);
}

void App::finish_job() {
    const std::unique_ptr<Job> job = std::move(job_);
    state_.progress.clear();
    remember({job->label, job->changes});
    refresh();
    if (!job->select.empty()) state_.browser.select(job->select);

    const std::string of_all = std::to_string(job->total);
    std::string text;
    bool problem = true;
    if (job->cancelled) {
        text = job->label + ": cancelled";
        if (job->total > 1) text += ", " + std::to_string(job->done) + " of " + of_all + " done";
    } else if (!job->failures.empty()) {
        text = job->label + ": ";
        if (job->total > 1) text += std::to_string(job->failures.size()) + " of " + of_all + " failed, ";
        text += job->failures.front();
    } else if (job->done == 0) {
        text = job->label + ": nothing was changed";
        problem = false;
    } else {
        text = success_text(*job);
        if (job->left_as_they_were > 0) text += ", " + std::to_string(job->left_as_they_were) + " left as they were";
        problem = false;
    }
    if (!job->left_out.empty()) {
        text += "; left out " + in_quotes(job->left_out.front());
        if (job->left_out.size() > 1) text += " and " + std::to_string(job->left_out.size() - 1) + " more";
        text += " (sockets and devices are not copied)";
        problem = true;
    }
    if (!job->not_kept.empty()) {
        text += "; not all permissions, times or attributes could be kept there: " + in_quotes(job->not_kept.front());
        if (job->not_kept.size() > 1) text += " and " + std::to_string(job->not_kept.size() - 1) + " more";
    }
    show_message(text, problem);
}

// Counts first; ask_what_is_open() asks as soon as nothing else has the keys.
void App::ask_before_deleting() {
    question_expected_ = true;
    auto job = std::make_unique<Job>();
    job->label = "counting";
    job->command = CommandId::remove;
    job->items = pinned_items(model::Action::remove);
    job->finished = [this](const Result& result) {
        state_.progress.clear();
        if (job_->progress->cancelled) {
            job_.reset();
            return show_message("delete: cancelled");
        }
        job_->inside = result.amount.entries - std::min<std::size_t>(result.amount.entries, job_->items.size());
        job_->needs_consent = true;
    };
    const auto os = os_;
    const auto progress = job->progress;
    const auto items = job->items;
    start_job(std::move(job), [os, progress, items](model::Operations&) {
        Result result;
        files::Transfer transfer(*os, *progress);
        for (const model::Item& item : items) {
            try {
                result.amount.entries += transfer.measure(item.from.handle->get(), item.name).entries;
            } catch (const Failure&) {
                ++result.amount.entries;  // the reason is reported when it is to be deleted
            } catch (const files::Cancelled&) {
                break;
            }
        }
        return result;
    });
}

void App::undo() {
    if (job_) return show_message("wait until " + job_->label + " has ended, or cancel it with Esc", true);
    if (steps_.empty()) return show_message("there is nothing to take back");
    const Step step = std::move(steps_.back());
    steps_.pop_back();
    auto job = std::make_unique<Job>();
    job->label = "taking back " + step.label;
    job->command = CommandId::undo;
    job->finished = [this, step](const Result& result) {
        const model::TakenBack& back = result.taken_back;
        const std::string label = job_->label;
        job_.reset();
        state_.progress.clear();
        follow(back.copied);
        remember({step.label, back.remaining});
        refresh();
        if (back.directory == state_.browser.here().path && !back.name.empty()) state_.browser.select(back.name);
        if (!back.failures.empty()) {
            const Failure& failure = back.failures.front();
            return show_message(label + ": " + in_quotes(failure.entry) + ": " + failure.reason(), true);
        }
        if (!back.remaining.empty()) return show_message(label + ": cancelled", true);
        show_message("taken back: " + step.label);
    };
    start_job(std::move(job), [step](model::Operations& operations) {
        Result result;
        result.taken_back = operations.take_back(step.changes);
        return result;
    });
}

void App::collect_job(steady_clock::time_point until) {
    if (!job_ || !job_->pending.active()) return;
    if (auto result = job_->pending.take(until)) {
        // Copied, because it may start the next job and so end this one.
        const auto finished = job_->finished;
        finished(std::move(*result));
    }
}

void App::update_progress() {
    if (!job_ || !job_->pending.active()) return;
    const files::Progress& progress = *job_->progress;
    if (progress.cancelled) {
        state_.progress = job_->label + ": cancelling";
        return;
    }
    const auto of = [](const std::string& now, std::uint64_t total, const std::string& text) {
        return total > 0 ? now + " of " + text : now;
    };
    std::string text = job_->label + ": " +
                       of(std::to_string(progress.entries), progress.total_entries, std::to_string(progress.total_entries)) +
                       " entries";
    if (progress.bytes > 0) {
        text += ", " + of(files::size_text(progress.bytes), progress.total_bytes, files::size_text(progress.total_bytes));
    }
    state_.progress = text + "; Esc cancels";
}

bool App::stop_working(steady_clock::time_point until) {
    ended_ = true;
    if (!job_) return true;
    job_->progress->cancelled = true;
    if (!job_->pending.active()) return true;
    return job_->pending.take(until).has_value();
}

// ------------------------------------------------------------------------------------------------------- preview

bool App::PreviewKey::operator==(const PreviewKey& other) const {
    return directory == other.directory && entry.name == other.entry.name && entry.number == other.entry.number &&
           entry.device == other.entry.device && entry.size == other.entry.size && entry.mode == other.entry.mode &&
           entry.changed.tv_sec == other.entry.changed.tv_sec && entry.changed.tv_nsec == other.entry.changed.tv_nsec &&
           entry.target == other.entry.target && entry.target_kind == other.entry.target_kind &&
           entry.target_error == other.entry.target_error && order.by == other.order.by &&
           order.reversed == other.order.reversed && order.directories_first == other.order.directories_first &&
           show_hidden == other.show_hidden;
}

void App::request_preview() {
    const files::Entry* selected = state_.browser.selected();
    if (!selected) {
        state_.preview = {};
        shown_key_.reset();
        return;
    }
    PreviewKey wanted{state_.browser.here().handle, *selected, state_.browser.order(), state_.browser.shows_hidden()};
    if (shown_key_ && *shown_key_ == wanted) return;

    if (pending_preview_.active()) {
        if (*loading_key_ == wanted) return;
        // The one before is usually finished in a moment. If it hangs, it is left to itself.
        if (steady_clock::now() - loading_since_ < milliseconds(300)) return;
    }
    // Every abandoned one costs a thread until the system lets it go.
    constexpr int most_threads = 8;
    if (*loading_threads_ >= most_threads) return;
    ++*loading_threads_;
    loading_key_ = wanted;
    loading_since_ = steady_clock::now();
    files::PreviewRequest request{wanted.directory, wanted.entry, wanted.order, wanted.show_hidden};
    pending_preview_ = model::Pending<files::Preview>::start(
        background_, [os = os_, threads = loading_threads_, request = std::move(request)] {
            files::Preview preview = files::load_preview(*os, request);
            --*threads;
            return preview;
        });
}

void App::collect_preview(steady_clock::time_point until) {
    request_preview();
    while (pending_preview_.active()) {
        auto preview = pending_preview_.take(until);
        if (!preview) break;
        state_.preview = std::move(*preview);
        shown_key_ = std::move(loading_key_);
        request_preview();  // the selection may have moved on
    }
    const files::Entry* selected = state_.browser.selected();
    const bool stale = selected && (!shown_key_ || shown_key_->entry.name != selected->name ||
                                    shown_key_->directory != state_.browser.here().handle);
    if (stale) {
        state_.preview = {};
        state_.preview.kind = files::Preview::Kind::loading;
        shown_key_.reset();
    }
}

void App::settle(steady_clock::time_point until) {
    collect_job(until);
    ask_what_is_open();
    collect_preview(until);
}

}  // namespace ui
