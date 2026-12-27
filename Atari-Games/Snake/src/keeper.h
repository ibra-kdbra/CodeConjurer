#pragma once

#include "leaderboard.h"
#include "safe_file.h"
#include "settings.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace snake {

/// Keeps the settings and the leaderboard in files. Trouble never stops the game: a damaged file is set aside, a
/// message is collected, and the program goes on with what it has.
class Keeper {
public:
    /// Without a directory everything is kept in memory only.
    explicit Keeper(std::optional<std::filesystem::path> directory);

    const Settings& settings() const { return settings_; }
    const Leaderboard& leaderboard() const { return leaderboard_; }

    void store(const Settings& settings);
    /// Also takes over what other running games have stored in the meantime.
    std::optional<std::size_t> add(const Record& record);

    /// How often something could not be written.
    int failures() const { return failures_; }
    /// The messages since the last call.
    std::vector<std::string> take_messages();

private:
    std::filesystem::path file(const char* name) const { return *directory_ / name; }
    /// A damaged file is only set aside by the game that has `locked` it. Without the lock it is locked and read again,
    /// because another game may just have replaced it.
    void read_settings(bool locked);
    /// Returns false if there is a file that cannot be read. It must not be overwritten.
    bool read_leaderboard(bool locked);
    std::optional<FileLock> lock_damaged(const std::filesystem::path& path);
    /// The text of a file, or nothing if there is none. After an error `problem` says why.
    std::optional<std::string> read(const std::filesystem::path& path, std::string& problem);
    void damaged(const std::filesystem::path& path);
    void fail(const std::string& problem);

    std::optional<std::filesystem::path> directory_;
    Settings settings_;
    Leaderboard leaderboard_;
    int failures_ = 0;
    std::vector<std::string> messages_;
};

} // namespace snake
