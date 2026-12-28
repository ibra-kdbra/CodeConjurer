#include "iterator.hpp"

#include "common/trace.hpp"

#include <algorithm>
#include <ostream>

namespace patterns::iterator {

Playlist::Iterator::reference Playlist::Iterator::operator*() const {
    if (playlist_ == nullptr || index_ >= playlist_->songs_.size()) {
        throw std::out_of_range("there is no song at the end of the playlist");
    }
    return playlist_->songs_[index_];
}

Playlist::Iterator& Playlist::Iterator::operator++() {
    if (playlist_ == nullptr || index_ >= playlist_->songs_.size()) {
        throw std::out_of_range("there is nothing after the end of the playlist");
    }
    ++index_;
    return *this;
}

Playlist::Iterator& Playlist::Iterator::operator--() {
    if (index_ == 0) throw std::out_of_range("there is nothing before the first song");
    --index_;
    return *this;
}

Walk::Iterator Walk::begin() const {
    Iterator first;
    first.order_ = order_;
    first.waiting_.push_back(root_);
    return first;
}

Walk::Iterator::reference Walk::Iterator::operator*() const {
    if (waiting_.empty()) throw std::out_of_range("the walk through the folders is over");
    return *waiting_.front();
}

Walk::Iterator& Walk::Iterator::operator++() {
    const Folder& left = **this;
    waiting_.pop_front();
    trace::say("leaves ", left.name, ", finds ", left.content.size(), " in it, ", waiting_.size(), " still waiting");
    if (order_ == Order::breadth_first) {
        for (const Folder& folder : left.content) waiting_.push_back(&folder);
    } else {
        for (auto folder = left.content.rbegin(); folder != left.content.rend(); ++folder) {
            waiting_.push_front(&*folder);
        }
    }
    return *this;
}

namespace {

template <class Iterator>
void print(const char* heading, Iterator first, Iterator last, std::ostream& out) {
    out << heading << ':';
    for (; first != last; ++first) out << ' ' << first->title << " (" << first->minutes << ')';
    out << '\n';
}

void print(const char* heading, const Walk& walk, std::ostream& out) {
    std::string line;
    for (const Folder& folder : walk) line += ' ' + folder.name;
    out << heading << ':' << line << '\n';
}

}  // namespace

std::vector<Option> options() {
    return {Option::number("longer-than", "the filter lets longer songs pass", {0, 1000}).with_default("4"),
            Option::number("first", "number of songs for the limited walk", {0, 1000}).with_default("2")};
}

void run(const Options& options, Console& console) {
    std::ostream& out = console.out;
    const Playlist songs{{"Rain", 3}, {"Harbour", 6}, {"Lanterns", 4}, {"Night train", 8}, {"Coffee", 2}};

    print("forward", songs.begin(), songs.end(), out);
    print("backward", songs.rbegin(), songs.rend(), out);

    const auto limit = options.number("longer-than");
    const Filtered long_songs(songs, [limit](const Song& song) { return song.minutes > limit; });
    print("filtered", long_songs.begin(), long_songs.end(), out);
    // The iterator follows the rules of the standard library, so its algorithms work as well.
    out << "counted by std::count_if: "
        << std::count_if(songs.begin(), songs.end(), [limit](const Song& song) { return song.minutes > limit; })
        << '\n';

    const Folder music{"music", {{"jazz", {{"trio", {}}, {"big-band", {}}}}, {"folk", {{"dances", {}}}}}};
    print("depth first", Walk(music, Order::depth_first), out);
    print("breadth first", Walk(music, Order::breadth_first), out);

    out << "internal:";
    const bool stopped = visit(songs, [&out](const Song& song) {
        out << ' ' << song.title;
        return song.title == "Lanterns" ? Next::stop : Next::go_on;
    });
    out << (stopped ? " - stopped by the action\n" : " - reached the end\n");

    out << "the first ones:";
    const auto count = visit_first(songs, static_cast<std::size_t>(options.number("first")),
                                   [&out](const Song& song) { out << ' ' << song.title; });
    out << " - " << count << " visited\n";
}

}  // namespace patterns::iterator
