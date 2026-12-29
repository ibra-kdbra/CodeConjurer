#include "chess3d/play/storage.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>

#include "chess3d/base/numbers.hpp"
#include "chess3d/rules/pgn.hpp"

namespace play {

namespace {

namespace fs = base::fs;

constexpr int slots = 50;
constexpr std::string_view settingsHeader = "chess-3d settings 1";

}  // namespace

Storage::Storage(fs::path settings, fs::path state, fs::path games)
    : settings_(std::move(settings)), state_(std::move(state)), games_(std::move(games)) {}

Storage Storage::forUser() {
    std::error_code ignored;
    return Storage(base::configDirectory("chess-3d"), base::stateDirectory("chess-3d"), fs::current_path(ignored));
}

bool Storage::makeDirectory(const fs::path& path, std::string& notice) {
    std::error_code failed;
    if (!path.empty()) {
        fs::create_directories(path, failed);
        if (fs::is_directory(path, failed)) return true;
    }
    if (!complained_) notice = path.empty() ? "There is no home directory: nothing will be kept." : path.string() + " cannot be made: nothing will be kept.";
    complained_ = true;
    return false;
}

Settings Storage::loadSettings(std::string& notice) const {
    Settings settings;
    if (settings_.empty()) return settings;
    const fs::path path = settings_ / "settings";
    std::error_code ignored;
    if (!fs::exists(path, ignored)) return settings;
    std::string reason;
    const auto text = base::readFile(path, 4096, reason);
    const auto damaged = [&](const std::string& why) {
        const fs::path other = base::setAside(path);
        notice = "The settings are damaged (" + why + ") and not used." + (other.empty() ? "" : " They are now in " + other.string());
        return Settings{};
    };
    if (!text) return damaged(reason);

    std::istringstream lines(*text);
    std::string line;
    if (!std::getline(lines, line) || line != settingsHeader) return damaged("first line");
    std::map<std::string, long long> values;
    while (std::getline(lines, line)) {
        const std::size_t equals = line.find('=');
        const auto value = equals == std::string::npos ? std::nullopt : base::parseInteger(std::string_view(line).substr(equals + 1));
        if (!value) return damaged("line '" + line.substr(0, 40) + "'");
        values[line.substr(0, equals)] = *value;
    }
    const auto read = [&](const char* name, long long low, long long high, int& target) {
        const auto found = values.find(name);
        if (found == values.end()) return true;
        if (found->second < low || found->second > high) return false;
        target = static_cast<int>(found->second);
        return true;
    };
    int moves = settings.showMoves ? 1 : 0;
    if (!read("level", 1, 10, settings.level)) return damaged("level");
    if (!read("moves", 0, 1, moves)) return damaged("moves");
    if (!read("width", 320, 16384, settings.width)) return damaged("width");
    if (!read("height", 240, 16384, settings.height)) return damaged("height");
    settings.showMoves = moves == 1;
    return settings;
}

void Storage::saveSettings(const Settings& settings, std::string& notice) {
    if (!makeDirectory(settings_, notice)) return;
    std::string text(settingsHeader);
    text += "\nlevel=" + std::to_string(settings.level) + "\nmoves=" + std::to_string(settings.showMoves ? 1 : 0) +
            "\nwidth=" + std::to_string(settings.width) + "\nheight=" + std::to_string(settings.height) + "\n";
    std::string error;
    if (!base::writeFile(settings_ / "settings", text, error) && !complained_) {
        notice = "The settings cannot be kept: " + error;
        complained_ = true;
    }
}

fs::path Storage::slotFile(int slot) const { return state_ / ("game-" + std::to_string(slot) + ".pgn"); }

bool Storage::takeSlot(int slot) {
    slot_ = 0;  // the lock of the file before is given up in any case
    if (!slotLock_.take(state_ / ("game-" + std::to_string(slot) + ".lock"))) return false;
    slot_ = slot;
    return true;
}

std::optional<chess::Game> Storage::takeRunningGame(std::string& notice) {
    std::error_code ignored;
    if (state_.empty() || !fs::is_directory(state_, ignored)) return std::nullopt;
    std::vector<std::pair<fs::file_time_type, int>> found;
    for (int slot = 1; slot <= slots; ++slot) {
        std::error_code failed;
        const auto time = fs::last_write_time(slotFile(slot), failed);
        if (!failed) found.emplace_back(time, slot);
    }
    std::sort(found.rbegin(), found.rend());
    for (const auto& [time, slot] : found) {
        if (!takeSlot(slot)) continue;  // another copy is playing it
        std::string error;
        auto game = openGame(slotFile(slot), error);
        if (game && !game->over() && game->plyCount() > 0) return game;
        if (game) {
            dropRunningGame();
            continue;
        }
        const fs::path other = base::setAside(slotFile(slot));
        notice = "The game of the last time is damaged (" + error + ")." + (other.empty() ? "" : " It is now in " + other.string());
    }
    return std::nullopt;
}

void Storage::keepRunningGame(const chess::Game& game, std::string& notice) {
    if (!makeDirectory(state_, notice)) return;
    for (int slot = 1; slot <= slots && slot_ == 0; ++slot) {
        std::error_code ignored;
        if (!fs::exists(slotFile(slot), ignored)) takeSlot(slot);
    }
    std::string error = "too many copies are running";
    if ((slot_ == 0 || !base::writeFile(slotFile(slot_), chess::writePgn(game), error)) && !complained_) {
        notice = "The running game cannot be kept: " + error;
        complained_ = true;
    }
}

void Storage::dropRunningGame() {
    std::error_code ignored;
    if (slot_ != 0) fs::remove(slotFile(slot_), ignored);
}

void Storage::releaseRunningGame() {
    slotLock_ = base::FileLock{};
    slot_ = 0;
}

std::string Storage::saveCopy(const chess::Game& game, std::string& notice) const {
    const std::string text = chess::writePgn(game);
    const std::string day = base::today();
    std::string error = "there is no directory";
    for (const fs::path& directory : {games_, state_}) {
        if (directory.empty()) continue;
        std::error_code failed;
        if (directory == state_) fs::create_directories(directory, failed);
        for (int n = 1; n < 10000; ++n) {
            const fs::path path = directory / ("chess-3d-" + day + "-" + std::to_string(n) + ".pgn");
            std::error_code ignored;
            if (fs::exists(fs::symlink_status(path, ignored))) continue;
            // The name is taken first with an empty file, so that two copies of the program cannot choose the same one.
            std::FILE* reserved = std::fopen(path.string().c_str(), "wbx");
            if (!reserved) {
                std::error_code now;
                if (fs::exists(fs::symlink_status(path, now))) continue;
                error = "it cannot be written to " + directory.string();
                break;
            }
            std::fclose(reserved);
            if (base::writeFile(path, text, error)) return path.string();
            fs::remove(path, ignored);
            break;
        }
    }
    notice = "The game was not saved: " + error;
    return {};
}

std::vector<fs::path> Storage::gameFiles(std::size_t limit) const {
    std::vector<std::pair<fs::file_time_type, fs::path>> found;
    for (const fs::path& directory : {games_, state_}) {
        if (directory.empty()) continue;
        std::error_code failed;
        fs::directory_iterator entry(directory, fs::directory_options::skip_permission_denied, failed);
        for (int looked = 0; !failed && entry != fs::directory_iterator() && looked < 20000; entry.increment(failed), ++looked) {
            std::string extension = entry->path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
            std::error_code ignored;
            if (extension != ".pgn" || !entry->is_regular_file(ignored)) continue;
            // The files for running games belong to the program itself.
            if (directory == state_ && entry->path().filename().string().rfind("game-", 0) == 0) continue;
            const auto time = entry->last_write_time(ignored);
            found.emplace_back(ignored ? fs::file_time_type::min() : time, entry->path());
        }
        if (state_ == games_) break;
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::vector<fs::path> paths;
    for (const auto& [time, path] : found)
        if (paths.size() < limit) paths.push_back(path);
    return paths;
}

std::optional<chess::Game> Storage::openGame(const fs::path& path, std::string& error) {
    std::error_code failed;
    const fs::file_status status = fs::status(path, failed);
    if (fs::is_directory(status)) {
        error = "it is a directory";
        return std::nullopt;
    }
    if (failed) {
        error = failed.message();
        return std::nullopt;
    }
    const auto size = fs::is_regular_file(status) ? fs::file_size(path, failed) : 0;
    if (!failed && size > maximumGameFile) {
        error = "it is larger than 16 MB";
        return std::nullopt;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "it cannot be opened";
        return std::nullopt;
    }
    chess::PgnReader reader(stream);
    std::optional<chess::Game> last;
    for (;;) {
        chess::Game game;
        const auto result = reader.next(game);
        if (result == chess::PgnReader::Status::Game) {
            last = std::move(game);
        } else if (result == chess::PgnReader::Status::End) {
            if (!last) error = "it contains no game";
            return last;
        } else {
            error = reader.error().text();
            return std::nullopt;
        }
    }
}

}  // namespace play
