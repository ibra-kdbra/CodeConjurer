// Results over all games, and the file that keeps them.
#pragma once

#include "round.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hangman {

struct Statistics {
    std::uint64_t won = 0;
    std::uint64_t lost = 0;
    std::uint64_t series = 0; // wins without a loss in between, up to now
    std::uint64_t bestSeries = 0;
    std::uint64_t points = 0;
    std::vector<std::string> openWords; // lost and not won since, the oldest first

    void add(const std::string& word, bool isWon, int roundPoints);

    std::string toText() const;
    static std::optional<Statistics> fromText(std::string_view text);
};

bool operator==(const Statistics& a, const Statistics& b);

// $XDG_DATA_HOME/hangman or ~/.local/share/hangman; empty if neither variable is usable.
std::string statisticsDirectory();

// $XDG_CONFIG_HOME/hangman/words.csv or ~/.config/hangman/words.csv; empty if neither variable is usable.
std::string personalWordList();

// Keeps the statistics in a directory. Every change is written to a new file that then replaces the old one, so
// that a crash or a full disk never leaves half a file.
class StatisticsFile {
public:
    // An empty directory name means: do not read or write anything. `longestWait` is the time to wait for another
    // game that is saving at the same moment. A game that hangs must not stop this one.
    explicit StatisticsFile(std::string directory,
                            std::chrono::milliseconds longestWait = std::chrono::milliseconds(1000));

    const Statistics& statistics() const { return statistics_; }

    // Adds one round and saves. What another running game has saved in the meantime is kept.
    void record(const std::string& word, bool isWon, int roundPoints);

    // Problems since the last call, ready to be shown. Each kind is reported once.
    std::vector<std::string> takeMessages();
    bool failed() const { return failed_; }

private:
    void load(const char* afterDamage);
    bool save(bool isLocked);
    void giveUpSaving(const std::string& what);
    std::string path() const { return directory_ + "/statistics.txt"; }

    std::string directory_;
    std::chrono::milliseconds longestWait_;
    Statistics statistics_;
    std::vector<std::string> messages_;
    bool failed_ = false;
};

} // namespace hangman
