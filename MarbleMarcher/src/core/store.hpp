// Records, settings and best runs on the disk.
//
// Every file is text with `key = value` lines. A file is replaced by writing a new one next to it, flushing it to the
// disk and renaming it, so that there is always a complete file. Before that it is read again under a lock, because
// another running game may have changed it.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/controls.hpp"
#include "core/level.hpp"
#include "core/replay.hpp"

namespace marble {

// $XDG_DATA_HOME/marblemarcher, else $HOME/.local/share/marblemarcher; empty if neither variable is usable.
std::string usualDataFolder();

// Replaces a file as a whole. Returns an empty text or the reason why it failed; the old file is untouched then.
std::string replaceFile(const std::string& path, const std::string& text);

struct Settings {
    int music = 60;       // percent
    int sounds = 80;
    int mouse = 100;      // sensitivity, 10 to 400 percent
    bool inverted = false;
    bool fullScreen = false;
    int picture = 0;      // percent of the window, 0: automatic
    bool frameRate = false;
    bool calm = false;    // no camera flight, no moving menu picture
    Bindings keys;

    bool operator==(const Settings&) const = default;
};

class Store {
public:
    enum class Access { full, readOnly };

    // An empty folder name: nothing is read or saved. `readOnly`: what is there is used, but nothing is changed.
    explicit Store(std::string folder, Access access = Access::full);

    // Things the player should know: files that could not be read or written. Emptied by reading.
    std::vector<std::string> takeMessages();
    bool saving() const { return !folder_.empty() && access_ == Access::full; }
    const std::string& folder() const { return folder_; }

    const Settings& settings() const { return settings_; }
    void setSettings(const Settings& settings);  // saved if something has changed

    // Best time in steps of a level as it is now, or nothing.
    std::optional<std::int64_t> best(int number, const Level& level) const;
    // Returns true if this is a new record. It is saved at once, together with the run.
    bool finished(int number, const Level& level, std::int64_t steps, const Replay& run);
    std::optional<Replay> bestRun(int number, const Level& level) const;

    // Level 1 and every level whose predecessor or itself has been finished.
    bool unlocked(int number, const std::vector<Level>& levels) const;
    bool allFinished(const std::vector<Level>& levels) const;

private:
    using Lines = std::vector<std::pair<std::string, std::string>>;  // in the order of the file

    struct File {
        Lines lines;
        bool readable = true;
    };

    std::string path(const std::string& name) const { return folder_ + "/" + name; }
    File load(const std::string& name);
    void takeRecords(const Lines& lines);
    void takeSettings(const Lines& lines);
    template <typename Change, typename Saved>
    void update(const std::string& name, Change change, Saved saved);

    struct Record {
        std::string sum;
        std::int64_t steps;
    };

    std::string folder_;
    Access access_;
    std::vector<std::string> messages_;
    Settings settings_;
    std::map<int, Record> records_;
};

}  // namespace marble
