#include "behavioral/iterator.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>

namespace {

using namespace patterns::iterator;

template <class Range>
std::string titles(const Range& range) {
    std::string result;
    for (const Song& song : range) result += song.title;
    return result;
}

std::string names(const Walk& walk) {
    std::string result;
    for (const Folder& folder : walk) result += folder.name;
    return result;
}

const Playlist songs{{"a", 1}, {"b", 5}, {"c", 3}, {"d", 5}};
const auto five_minutes = [](const Song& song) { return song.minutes == 5; };

TEST(IteratorTest, ForwardAndBackward) {
    EXPECT_EQ(titles(songs), "abcd");
    std::string backward;
    for (auto song = songs.rbegin(); song != songs.rend(); ++song) backward += song->title;
    EXPECT_EQ(backward, "dcba");
    EXPECT_EQ(songs.begin()->title, "a");
    EXPECT_EQ(songs.rbegin()->title, "d");
    auto place = songs.begin();
    EXPECT_EQ((place++)->title, "a");
    EXPECT_EQ((place--)->title, "b");
    EXPECT_EQ(place, songs.begin());
}

TEST(IteratorTest, EmptyCollections) {
    const Playlist nothing;
    EXPECT_EQ(titles(nothing), "");
    EXPECT_EQ(nothing.rbegin(), nothing.rend());
    EXPECT_EQ(titles(Filtered(nothing, five_minutes)), "");
    EXPECT_FALSE(visit(nothing, [](const Song&) { return Next::stop; }));
}

TEST(IteratorTest, NothingIsReadOutsideOfTheList) {
    EXPECT_THROW(*songs.end(), std::out_of_range);
    EXPECT_THROW(static_cast<void>(songs.end()->title), std::out_of_range);
    EXPECT_THROW(++songs.end(), std::out_of_range);
    EXPECT_THROW(--songs.begin(), std::out_of_range);
    EXPECT_THROW(static_cast<void>(*songs.rend()), std::out_of_range);
    EXPECT_THROW(*Playlist::Iterator(), std::out_of_range);
    EXPECT_THROW(++Playlist::Iterator(), std::out_of_range);
    EXPECT_THROW(*Walk::Iterator(), std::out_of_range);
    EXPECT_THROW(++Walk::Iterator(), std::out_of_range);
    const Filtered filtered(songs, five_minutes);
    EXPECT_THROW(*filtered.end(), std::out_of_range);
    EXPECT_THROW(++filtered.end(), std::out_of_range);
}

TEST(IteratorTest, StaysValidWhenTheListGrows) {
    Playlist list{{"a", 1}};
    const auto first = list.begin();
    for (int i = 0; i < 100; ++i) list.add({"b", 1});
    EXPECT_EQ(first->title, "a");
}

TEST(IteratorTest, Filter) {
    const Filtered filtered(songs, five_minutes);
    EXPECT_EQ(titles(filtered), "bd");
    EXPECT_EQ(titles(filtered), "bd");  // a second walk starts from the beginning
    EXPECT_EQ(titles(Filtered(songs, [](const Song&) { return false; })), "");
    EXPECT_EQ(titles(Filtered(songs, [](const Song&) { return true; })), "abcd");
    auto place = filtered.begin();
    EXPECT_EQ((place++)->title, "b");
    EXPECT_EQ(place->title, "d");
}

TEST(IteratorTest, WorksWithTheStandardLibrary) {
    const Filtered filtered(songs, five_minutes);
    EXPECT_EQ(std::distance(songs.begin(), songs.end()), 4);
    EXPECT_EQ(std::count_if(filtered.begin(), filtered.end(), five_minutes), 2);
    const auto longest = std::max_element(songs.begin(), songs.end(),
                                          [](const Song& a, const Song& b) { return a.minutes < b.minutes; });
    EXPECT_EQ(longest->title, "b");
    const int minutes = std::accumulate(songs.begin(), songs.end(), 0,
                                        [](int sum, const Song& song) { return sum + song.minutes; });
    EXPECT_EQ(minutes, 14);
    EXPECT_EQ(std::prev(songs.end())->title, "d");
}

TEST(IteratorTest, TreesInBothOrders) {
    //        r
    //      a   b
    //     c d   e
    const Folder tree{"r", {{"a", {{"c", {}}, {"d", {}}}}, {"b", {{"e", {}}}}}};
    const Walk depth(tree, Order::depth_first);
    const Walk breadth(tree, Order::breadth_first);
    EXPECT_EQ(names(depth), "racdbe");
    EXPECT_EQ(names(breadth), "rabcde");
    EXPECT_EQ(names(depth), "racdbe");
    const Folder single{"x", {}};
    EXPECT_EQ(names(Walk(single, Order::depth_first)), "x");
    // Two walks at the same time do not disturb each other.
    auto one = depth.begin();
    const auto two = one++;
    EXPECT_EQ(one->name, "a");
    EXPECT_EQ(two->name, "r");
}

TEST(IteratorTest, InternalWalkTellsWhetherItWasStopped) {
    std::string seen;
    const auto until = [&seen](const std::string& title) {
        return [&seen, title](const Song& song) {
            seen += song.title;
            return song.title == title ? Next::stop : Next::go_on;
        };
    };
    EXPECT_TRUE(visit(songs, until("b")));
    EXPECT_EQ(seen, "ab");
    seen.clear();
    EXPECT_FALSE(visit(songs, until("x")));
    EXPECT_EQ(seen, "abcd");
    seen.clear();
    EXPECT_TRUE(visit(songs, until("d")));  // stopped at the last one is still stopped
}

TEST(IteratorTest, LimitedWalk) {
    std::string seen;
    const auto add = [&seen](const Song& song) { seen += song.title; };
    EXPECT_EQ(visit_first(songs, 0, add), 0U);
    EXPECT_EQ(seen, "");
    EXPECT_EQ(visit_first(songs, 2, add), 2U);
    EXPECT_EQ(seen, "ab");
    seen.clear();
    EXPECT_EQ(visit_first(songs, 9, add), 4U);
    EXPECT_EQ(seen, "abcd");
    EXPECT_EQ(visit_first(Playlist(), 3, add), 0U);
}

}  // namespace
