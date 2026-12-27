#include "keeper.h"

#include <utility>

namespace snake {

namespace {

constexpr const char* settings_name = "settings";
constexpr const char* leaderboard_name = "leaderboard";

} // namespace

Keeper::Keeper(std::optional<std::filesystem::path> directory) : directory_(std::move(directory))
{
    if (!directory_)
        return;
    read_settings(false);
    read_leaderboard(false);
}

std::optional<std::string> Keeper::read(const std::filesystem::path& path, std::string& problem)
{
    std::optional<std::string> text = read_file(path, problem);
    if (!problem.empty())
        messages_.push_back(problem);
    return text;
}

void Keeper::read_settings(bool locked)
{
    std::string problem;
    const std::optional<std::string> text = read(file(settings_name), problem);
    if (!text)
        return;
    if (const std::optional<Settings> settings = settings_from_text(*text))
        settings_ = *settings;
    else if (locked)
        damaged(file(settings_name));
    else if (const std::optional<FileLock> lock = lock_damaged(file(settings_name)))
        read_settings(true);
}

bool Keeper::read_leaderboard(bool locked)
{
    std::string problem;
    const std::optional<std::string> text = read(file(leaderboard_name), problem);
    if (!text)
        return problem.empty();
    if (std::optional<Leaderboard> board = Leaderboard::from_text(*text))
        leaderboard_ = std::move(*board);
    else if (locked)
        damaged(file(leaderboard_name));
    else if (const std::optional<FileLock> lock = lock_damaged(file(leaderboard_name)))
        return read_leaderboard(true);
    return true;
}

std::optional<FileLock> Keeper::lock_damaged(const std::filesystem::path& path)
{
    std::string problem;
    std::optional<FileLock> lock = FileLock::take(path, problem);
    if (!lock)
        messages_.push_back(path.string() + " is damaged; " + problem);
    return lock;
}

void Keeper::damaged(const std::filesystem::path& path)
{
    std::string problem;
    if (const auto name = set_aside(path, problem))
        messages_.push_back(path.string() + " is damaged; it was renamed to " + name->filename().string());
    else
        messages_.push_back(path.string() + " is damaged; " + problem);
}

void Keeper::fail(const std::string& problem)
{
    ++failures_;
    messages_.push_back(problem);
}

void Keeper::store(const Settings& settings)
{
    settings_ = settings;
    if (!directory_)
        return;
    std::string problem;
    const std::optional<FileLock> lock = FileLock::take(file(settings_name), problem);
    if (!lock || !replace_file(file(settings_name), to_text(settings), problem))
        fail(problem);
}

std::optional<std::size_t> Keeper::add(const Record& record)
{
    if (!directory_)
        return leaderboard_.insert(record);
    std::string problem;
    const std::optional<FileLock> lock = FileLock::take(file(leaderboard_name), problem);
    if (lock && !read_leaderboard(true)) {
        fail("the leaderboard cannot be read, so it is not written either");
        return leaderboard_.insert(record);
    }
    const std::optional<std::size_t> place = leaderboard_.insert(record);
    if (!lock || !replace_file(file(leaderboard_name), leaderboard_.to_text(), problem))
        fail(problem);
    return place;
}

std::vector<std::string> Keeper::take_messages()
{
    return std::exchange(messages_, {});
}

} // namespace snake
