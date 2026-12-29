// What stays when the program ends: settings, the running game, and games the player saves.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "chess3d/base/files.hpp"
#include "chess3d/rules/game.hpp"

namespace play {

struct Settings {
    int level = 5;
    bool showMoves = true;
    int width = 1280;
    int height = 720;
};

/// All files of the program. Nothing here throws; what goes wrong is told in words, and the program goes on without the file.
class Storage {
public:
    static constexpr std::size_t maximumGameFile = 16 * 1024 * 1024;

    /// An empty path means that there is no such place.
    Storage(base::fs::path settings, base::fs::path state, base::fs::path games);
    /// The usual places for this user; saved games go to the current directory.
    static Storage forUser();

    /// The settings of the last time, or the usual ones. `notice` tells about a damaged file.
    Settings loadSettings(std::string& notice) const;
    void saveSettings(const Settings& settings, std::string& notice);

    /// The game that was running when a copy of the program ended. This copy takes it over: no other copy will offer it.
    std::optional<chess::Game> takeRunningGame(std::string& notice);
    void keepRunningGame(const chess::Game& game, std::string& notice);
    void dropRunningGame();
    /// Leaves the file of the running game alone, so that it is offered again another time.
    void releaseRunningGame();

    /// Writes the game to a new file with date and number in its name. The result is the complete path, or empty with a notice.
    std::string saveCopy(const chess::Game& game, std::string& notice) const;

    /// Game files in the current directory, the newest first.
    std::vector<base::fs::path> gameFiles(std::size_t limit = 40) const;

    /// The last game of a file. Empty with a message if the file is damaged or has no game.
    static std::optional<chess::Game> openGame(const base::fs::path& path, std::string& error);

private:
    bool makeDirectory(const base::fs::path& path, std::string& notice);
    base::fs::path slotFile(int slot) const;
    bool takeSlot(int slot);

    base::fs::path settings_;
    base::fs::path state_;
    base::fs::path games_;
    base::FileLock slotLock_;
    int slot_ = 0;                // which of the files for running games belongs to this copy, 0 for none yet
    bool complained_ = false;     // that a directory cannot be written is said once only
};

}  // namespace play
