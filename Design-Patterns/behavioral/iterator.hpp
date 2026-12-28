#pragma once

#include "common/lesson.hpp"

#include <cstddef>
#include <deque>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

/// Iterator: several ways to walk through a playlist and a tree of folders, without showing how they are stored.
namespace patterns::iterator {

struct Song {
    std::string title;
    int minutes;
};

/// Role: aggregate.
class Playlist {
public:
    /// Role: iterator. The caller asks for the next song (external iteration), in both directions.
    /// It holds a number instead of an address, so that it stays valid when the list grows.
    class Iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = Song;
        using difference_type = std::ptrdiff_t;
        using pointer = const Song*;
        using reference = const Song&;

        Iterator() = default;

        /// Throws std::out_of_range at the end instead of reading something else.
        reference operator*() const;
        pointer operator->() const { return &**this; }

        /// Both throw std::out_of_range instead of leaving the list.
        Iterator& operator++();
        Iterator& operator--();
        Iterator operator++(int) { return std::exchange(*this, std::next(*this)); }
        Iterator operator--(int) { return std::exchange(*this, std::prev(*this)); }

        friend bool operator==(const Iterator& a, const Iterator& b) {
            return a.playlist_ == b.playlist_ && a.index_ == b.index_;
        }
        friend bool operator!=(const Iterator& a, const Iterator& b) { return !(a == b); }

    private:
        friend class Playlist;
        Iterator(const Playlist* playlist, std::size_t index) : playlist_(playlist), index_(index) {}

        const Playlist* playlist_ = nullptr;
        std::size_t index_ = 0;
    };
    using value_type = Song;
    using const_iterator = Iterator;

    Playlist() = default;
    Playlist(std::initializer_list<Song> songs) : songs_(songs) {}
    void add(Song song) { songs_.push_back(std::move(song)); }

    Iterator begin() const { return {this, 0}; }
    Iterator end() const { return {this, songs_.size()}; }
    std::reverse_iterator<Iterator> rbegin() const { return std::reverse_iterator<Iterator>(end()); }
    std::reverse_iterator<Iterator> rend() const { return std::reverse_iterator<Iterator>(begin()); }

private:
    std::vector<Song> songs_;
};

/// The songs of a playlist that pass a filter. The playlist has to live longer.
template <class Predicate>
class Filtered {
public:
    class Iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = Song;
        using difference_type = std::ptrdiff_t;
        using pointer = const Song*;
        using reference = const Song&;

        Iterator() = default;
        reference operator*() const { return *place_; }
        pointer operator->() const { return &*place_; }
        Iterator& operator++() {
            ++place_;
            skip();
            return *this;
        }
        Iterator operator++(int) {
            Iterator old = *this;
            ++*this;
            return old;
        }
        friend bool operator==(const Iterator& a, const Iterator& b) { return a.place_ == b.place_; }
        friend bool operator!=(const Iterator& a, const Iterator& b) { return !(a == b); }

    private:
        friend class Filtered;
        Iterator(const Filtered* filter, Playlist::Iterator place) : filter_(filter), place_(place) { skip(); }
        void skip() {
            while (place_ != filter_->playlist_->end() && !filter_->predicate_(*place_)) ++place_;
        }

        const Filtered* filter_ = nullptr;
        Playlist::Iterator place_;
    };

    Filtered(const Playlist& playlist, Predicate predicate) : playlist_(&playlist), predicate_(std::move(predicate)) {}
    Iterator begin() const { return {this, playlist_->begin()}; }
    Iterator end() const { return {this, playlist_->end()}; }

private:
    const Playlist* playlist_;
    Predicate predicate_;
};

struct Folder {
    std::string name;
    std::vector<Folder> content;
};

enum class Order { depth_first, breadth_first };

/// A folder and everything in it as one sequence. The folder has to live longer and must not change meanwhile.
class Walk {
public:
    class Iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = Folder;
        using difference_type = std::ptrdiff_t;
        using pointer = const Folder*;
        using reference = const Folder&;

        reference operator*() const;  ///< throws std::out_of_range at the end, as ++ does
        pointer operator->() const { return &**this; }
        Iterator& operator++();
        Iterator operator++(int) { return std::exchange(*this, std::next(*this)); }
        friend bool operator==(const Iterator& a, const Iterator& b) { return a.waiting_ == b.waiting_; }
        friend bool operator!=(const Iterator& a, const Iterator& b) { return !(a == b); }

    private:
        friend class Walk;
        std::deque<const Folder*> waiting_;  // seen but not visited; the front one is the present place
        Order order_ = Order::depth_first;
    };

    Walk(const Folder& root, Order order) : root_(&root), order_(order) {}
    Iterator begin() const;
    Iterator end() const { return {}; }

private:
    const Folder* root_;
    Order order_;
};

enum class Next { go_on, stop };

/// Internal iteration: the caller hands over the action and the walk is done here.
/// Returns true if the action has stopped it before the end.
template <class Range, class Action>
bool visit(const Range& range, Action action) {
    for (const auto& element : range) {
        if (action(element) == Next::stop) return true;
    }
    return false;
}

/// Visits at most `count` elements and returns how many there were. For 0 the range is not even looked at.
template <class Range, class Action>
std::size_t visit_first(const Range& range, std::size_t count, Action action) {
    std::size_t visited = 0;
    if (count == 0) return visited;
    visit(range, [&](const auto& element) {
        action(element);
        return ++visited == count ? Next::stop : Next::go_on;
    });
    return visited;
}

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::iterator
