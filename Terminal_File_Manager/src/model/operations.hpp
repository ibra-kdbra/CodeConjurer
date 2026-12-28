// The actions of the file manager that change something. Each one either happens completely, or everything is as before.
// What has happened is returned in a form that allows to take it back.
#pragma once

#include <string>
#include <vector>

#include "files/os.hpp"
#include "files/paths.hpp"
#include "files/transfer.hpp"
#include "files/trash.hpp"

namespace model {

enum class Action { rename, move, copy, trash, remove };

// What to do if the new name is taken.
enum class IfTaken { ask, replace, keep_both };

struct Item {
    Action action = Action::rename;
    files::Place from;
    std::string name;
    files::Place to;       // for rename, move and copy
    std::string new_name;
    IfTaken if_taken = IfTaken::ask;
    // The number of the entry that was visible when the action was wanted, 0 if it is not known. What is removed for good
    // has to be this one and not another one that has the name now.
    dev_t device = 0;
    ino_t number = 0;
};

// One change on the disk. Directories are kept as paths: when a change is taken back, all later ones have been taken
// back before, so the paths are the right ones again.
struct Change {
    enum class Kind { moved, trashed, created, permissions };
    Kind kind = Kind::moved;
    std::string old_directory;
    std::string old_name;
    std::string new_directory;
    std::string new_name;
    std::string trash_note;
    dev_t device = 0;  // identify the entry at its new place
    ino_t number = 0;
    mode_t old_mode = 0;
};

struct Outcome {
    enum class State {
        done,
        taken,      // the new name exists, and IfTaken is ask
        no_trash,   // there is no trash that can be used
        failed,
        cancelled,
    };
    State state = State::done;
    files::Failure failure;
    std::vector<Change> changes;
    std::string final_name;               // with IfTaken::keep_both not known before
    std::vector<std::string> left_out;    // sockets and devices that were not copied
    std::vector<std::string> not_kept;    // copies without all permissions, times or attributes
    std::vector<files::Copied> copied;    // entries that have a new number after a move by copying
};

struct TakenBack {
    std::vector<Change> remaining;  // could not be taken back now, but perhaps later
    std::size_t done = 0;
    std::vector<files::Failure> failures;
    std::string directory;  // where the first entry is again
    std::string name;
    std::vector<files::Copied> copied;  // as in Outcome
};

// Adapts older changes to a move by copying, after which the same entries have other numbers.
void follow(const std::vector<Change*>& changes, const std::vector<files::Copied>& copied);

class Operations {
public:
    Operations(files::Os& os, files::Trash& trash, files::Progress& progress)
        : os_(os), trash_(trash), progress_(progress) {}

    Outcome perform(const Item& item);
    TakenBack take_back(const std::vector<Change>& changes);

    // These do not take long and have no questions.
    Outcome make_directory(const files::Place& place, const std::string& name);
    Outcome make_file(const files::Place& place, const std::string& name);
    Outcome set_permissions(const files::Place& place, const std::string& name, mode_t mode);

private:
    void put_somewhere(const Item& item, Outcome& outcome);
    void transfer(const Item& item, const std::string& new_name, Outcome& outcome);
    bool is_other_spelling(int directory, const std::string& name, const struct stat& entry, const std::string& new_name);
    void take_back(const Change& change, std::vector<files::Copied>& copied);
    Change created(const files::Place& place, const std::string& name);

    files::Os& os_;
    files::Trash& trash_;
    files::Progress& progress_;
};

// "photo.tar.gz" and 2 to "photo (2).tar.gz"
std::string numbered_name(const std::string& name, int number);

}  // namespace model
