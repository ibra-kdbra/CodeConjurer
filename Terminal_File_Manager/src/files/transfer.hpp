// Copies, moves and removes entries, also whole trees.
//
// Nothing half finished ever has the final name: a copy is made under a temporary name next to it and renamed at the end,
// without replacing anything. An original is removed only after its complete copy was compared with it, and only if it is
// still the one that was copied.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "files/os.hpp"

namespace files {

// Shared between the thread that works and the one that shows what happens.
struct Progress {
    std::atomic<std::uint64_t> entries{0};
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<std::uint64_t> total_entries{0};  // 0: not known yet
    std::atomic<std::uint64_t> total_bytes{0};
    std::atomic<bool> cancelled{false};
};

// Thrown when Progress::cancelled was set.
struct Cancelled {};

struct Amount {
    std::uint64_t entries = 0;  // including the entry itself
    std::uint64_t bytes = 0;
};

// How an entry looked at some moment. If this is still the same, it is the same entry with the same content.
struct Seen {
    dev_t device = 0;
    ino_t number = 0;
    off_t size = 0;
    timespec changed{};
};

struct Copied {
    Seen original;
    Seen made;
};

class Transfer {
public:
    Transfer(Os& os, Progress& progress) : os_(os), progress_(progress) {}

    // Counts what is there. Directories that cannot be read count as one entry.
    Amount measure(int directory, const std::string& name);

    // Copies with permissions and times; links stay links. Sockets and devices are left out and listed in `left_out`.
    // Throws Failure or Cancelled, and then nothing is left behind.
    //
    // If the new name is taken, `make_room` is called once, at the last moment before the finished copy gets its name.
    // Without it, or if the name is taken again afterwards, the error is EEXIST.
    using MakeRoom = std::function<void()>;
    void copy(int from, const std::string& name, int to, const std::string& new_name, MakeRoom make_room = {});

    // Moves; to another file system by copying, comparing and removing. If this fails, the original is complete, or, if
    // only the removal failed in the middle, the copy. What can be foreseen prevents it, as for remove().
    void move(int from, const std::string& name, int to, const std::string& new_name, MakeRoom make_room = {});

    // Removes for good. Looks through everything first, so that what can be foreseen (a directory that cannot be read or
    // changed, a file system mounted inside) prevents the removal instead of ending it in the middle.
    void remove(int directory, const std::string& name);

    const std::vector<std::string>& left_out() const { return left_out_; }
    // Copies without all of the permissions, times or attributes of their originals, because the file system there does not
    // know them.
    const std::vector<std::string>& not_kept() const { return not_kept_; }
    // After a move by copying: every entry with its old and its new number.
    const std::vector<Copied>& copied() const { return copied_; }

private:
    enum class Removal {
        original,  // removes what the user wants to be removed
        copy,      // removes what was made here, whose permissions may be changed for that
    };

    int rename_into_place(int from, const std::string& name, int to, const std::string& new_name, MakeRoom& make_room);
    void finish(int directory, const std::string& temporary, const std::string& new_name, MakeRoom& make_room);
    // `for_move`: compares, waits for the disk, refuses sockets and devices instead of leaving them out, fills `copied_`.
    std::string copy_to_temporary(int from, const std::string& name, int to, bool for_move);
    void copy_tree(int from, const std::string& name, int to, const std::string& new_name, bool for_move);
    void copy_leaf(int from, const std::string& name, const struct stat& info, int to, const std::string& new_name,
                   const std::string& shown, bool for_move);
    void copy_content(int from, int to, const std::string& shown);
    void compare_content(int from, int with, const std::string& shown);
    void adopt(int file, int from, const struct stat& info, const std::string& shown);
    bool copy_attributes(int from, int to, bool same_owner);
    // `pretend`: only finds out whether something would prevent the removal. `only`: whatever does not look as in this list
    // is not removed but an error.
    void remove_tree(int directory, const std::string& name, Removal removal, bool pretend, const std::vector<Seen>* only);
    void clean_up(int directory, const std::string& temporary) noexcept;
    bool withdraw(int directory, const std::string& name) noexcept;
    void check_cancelled() const {
        if (progress_.cancelled) throw Cancelled{};
    }

    Os& os_;
    Progress& progress_;
    std::vector<std::string> left_out_;
    std::vector<std::string> not_kept_;
    std::vector<Copied> copied_;
    std::uint64_t removed_ = 0;
    // Kept from file to file: to prepare them takes longer than to copy a small file.
    std::vector<char> buffer_;
    std::vector<char> other_buffer_;
};

// A name for something that is not finished: ".tfm-" and random letters.
std::string temporary_name();

}  // namespace files
