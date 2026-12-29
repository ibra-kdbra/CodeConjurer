#include <gtest/gtest.h>

#include <random>
#include <set>

#include "core/image.h"
#include "core/patience.h"
#include "core/store.h"
#include "memory_directory.h"

namespace vitefa {
namespace {

using Kind = Difference::Kind;

Random counter() {
  return [n = std::uint64_t{0}]() mutable { return ++n * 0x9E3779B97F4A7C15; };
}

Edit put(const std::string& name, const std::string& value) {
  Edit edit;
  edit.name = name;
  edit.value = value;
  return edit;
}

TEST(CompareState, EveryRevisionAgainstEveryState) {
  test::MemoryDirectory directory;
  StoreInfo info;
  info.id = 1;
  Store::create(directory, info, {});
  Store store(directory, Rules{10, 1 << 20}, counter());
  store.add_environment("first", 0);
  store.add_environment("shop", 0);
  std::vector<Position> positions{store.data().require("shop").position};
  std::vector<std::map<std::string, std::string>> states{{}};
  std::mt19937 random(5);
  const std::string filler(200, 'f');
  store.change("shop", {put("filler", filler)}, false, 0, "x", "");
  positions.push_back(store.data().require("shop").position);
  states.push_back({{"filler", filler}});
  for (std::size_t round = 0; round < 40; ++round) {
    const std::string name = "n" + std::to_string(random() % 5);
    auto next = states.back();
    Edit edit = put(name, std::to_string(round));
    if (next.count(name) != 0 && random() % 3 == 0) {
      edit.remove = true;
      next.erase(name);
    } else {
      next[name] = edit.value;
    }
    store.change("shop", {edit}, false, 0, "x", "");
    states.push_back(next);
    positions.push_back(store.data().require("shop").position);

    for (std::size_t revision = 0; revision < positions.size(); ++revision) {
      const Difference difference = compare_state(store.data(), "shop", positions[revision]);
      EXPECT_EQ(difference.target, positions.back());
      if (revision + 1 == positions.size()) {
        EXPECT_EQ(difference.kind, Kind::current);
      } else if (revision + 11 < positions.size()) {
        EXPECT_EQ(difference.kind, Kind::complete) << "the history does not reach back to " << revision;
      } else {
        // Applying the difference to the old state gives the new one.
        ASSERT_EQ(difference.kind, Kind::changes);
        auto state = states[revision];
        std::set<std::string> names;
        for (const Change& change : difference.changes) {
          EXPECT_TRUE(names.insert(change.name()).second) << "only the last value of a setting is sent";
          if (change.after) {
            state[change.name()] = change.after->value;
          } else {
            state.erase(change.name());
          }
        }
        EXPECT_EQ(state, states.back());
      }
    }
  }
  const Position ours = positions.back();
  const auto kind = [&](Position theirs, const char* name = "shop") { return compare_state(store.data(), name, theirs).kind; };
  Position other = ours;
  other.revision += 3;
  EXPECT_EQ(kind(other), Kind::behind);
  other = ours;
  other.tag ^= 1;
  EXPECT_EQ(kind(other), Kind::complete) << "same revision after a separate history";
  other = positions[positions.size() - 3];
  other.tag ^= 1;
  EXPECT_EQ(kind(other), Kind::complete);
  other = ours;
  other.identity.random ^= 1;
  EXPECT_EQ(kind(other), Kind::complete);
  other.identity.sequence -= 1;
  other.revision = 1000;
  EXPECT_EQ(kind(other), Kind::complete) << "the environment was created again";
  other.identity.sequence += 5;
  other.revision = 0;
  EXPECT_EQ(kind(other), Kind::behind) << "this server does not know the new environment yet";
  EXPECT_EQ(kind({}), Kind::complete);
  EXPECT_EQ(kind({}, "nowhere"), Kind::missing);
  EXPECT_EQ(kind(ours, "nowhere"), Kind::missing);
  EXPECT_EQ(kind(other, "nowhere"), Kind::behind);
}

TEST(Backoff, DoublesUpToHalfAMinute) {
  Backoff backoff;
  std::int64_t limit = 500;
  for (int i = 0; i < 12; ++i) {
    const std::int64_t delay = backoff.next(static_cast<std::uint64_t>(i) * 7919);
    EXPECT_GE(delay, limit / 2);
    EXPECT_LE(delay, limit);
    limit = std::min<std::int64_t>(limit * 2, 30000);
  }
  backoff.reset();
  EXPECT_LE(backoff.next(UINT64_MAX), 500);
}

TEST(LowerState, IsTakenOverOnlyAfterSomeTime) {
  LowerStateJudge judge(60000);
  judge.begin_round();
  judge.saw_lower(0, 1, 5, 1000);
  EXPECT_FALSE(judge.verdict(2000));
  judge.begin_round();  // nobody answers
  EXPECT_FALSE(judge.verdict(90000));
  judge.begin_round();
  judge.saw_lower(2, 1, 5, 60900);
  EXPECT_FALSE(judge.verdict(60999));
  judge.saw_lower(1, 1, 8, 61000);
  judge.saw_lower(0, 1, 3, 61000);
  EXPECT_EQ(judge.verdict(61000), 1U) << "the server that knows most";
  judge.saw_usable();
  judge.begin_round();
  judge.saw_lower(0, 1, 5, 70000);
  EXPECT_FALSE(judge.verdict(100000)) << "the time starts again";
}

SettingSet settings(const std::vector<std::pair<std::string, std::string>>& values) {
  SettingSet result;
  std::uint64_t revision = 0;
  for (const auto& [name, value] : values) {
    auto setting = std::make_shared<Setting>();
    setting->name = name;
    setting->value = value;
    setting->type = revision % 2 == 0 ? ValueType::string : ValueType::json;
    setting->revision = ++revision;
    put_setting(result, setting);
  }
  return result;
}

// Images must be aligned as in mapped memory.
struct Memory {
  explicit Memory(const std::string& image) : words(image.size() / 8 + 1) { std::memcpy(words.data(), image.data(), image.size()); }
  std::vector<std::uint64_t> words;
};

TEST(Image, Contents) {
  const std::string image = build_image("shop", {{3, 4}, 9, 5}, settings({{"b", "2"}, {"a", ""}, {"c\xC3\xA9", std::string(1000, 'v')}}), {1000, 2000, true});
  const Memory memory(image);
  ImageView view;
  ASSERT_EQ(view.open(memory.words.data(), image.size()), "");
  EXPECT_EQ(view.environment(), "shop");
  EXPECT_EQ(view.position(), (Position{{3, 4}, 9, 5}));
  EXPECT_EQ(view.count(), 3U);
  EXPECT_TRUE(view.body_intact());
  EXPECT_EQ(view.at(0)->name, "a");
  EXPECT_EQ(view.at(1)->name, "b");
  EXPECT_FALSE(view.at(3));
  ImageView::Item item;
  ASSERT_EQ(view.find("b", item), ImageView::Lookup::found);
  EXPECT_EQ(item.value, "2");
  EXPECT_EQ(item.value.data()[1], '\0');
  EXPECT_EQ(item.revision, 1U);
  ASSERT_EQ(view.find("a", item), ImageView::Lookup::found);
  EXPECT_EQ(item.value, "");
  EXPECT_EQ(item.type, ValueType::json);
  EXPECT_EQ(view.find("aa", item), ImageView::Lookup::missing);
  EXPECT_EQ(view.find("", item), ImageView::Lookup::missing);
  EXPECT_EQ(view.find("zzz", item), ImageView::Lookup::missing);
}

TEST(Image, EveryDamageIsRefusedOrHarmless) {
  const std::string image = build_image("shop", {{3, 4}, 9, 5}, settings({{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}}), {});
  int refused = 0;
  for (std::size_t length = 0; length < image.size(); ++length) {
    const Memory memory(image.substr(0, length));
    ImageView view;
    EXPECT_NE(view.open(memory.words.data(), length), "") << length;
  }
  for (std::size_t i = 0; i < image.size(); ++i) {
    for (const int value : {0, 1, 0x7F, 0xFF}) {
      std::string changed = image;
      if (changed[i] == static_cast<char>(value)) continue;
      changed[i] = static_cast<char>(value);
      const Memory memory(changed);
      ImageView view;
      if (!view.open(memory.words.data(), changed.size()).empty()) {
        ++refused;
        continue;
      }
      EXPECT_TRUE(i >= sizeof(ImageHeader) ? !view.body_intact() : i >= offsetof(ImageHeader, superseded)) << i;
      std::size_t sum = 0;
      for (std::size_t k = 0; k < view.count(); ++k) {
        if (const auto item = view.at(k)) sum += item->name.size() + item->value.size() + static_cast<unsigned char>(*item->value.end());
      }
      EXPECT_LT(sum, image.size());
      ImageView::Item item;
      view.find("b", item);
    }
  }
  EXPECT_GT(refused, 200);
  // Header with a correct checksum, but wrong contents.
  std::string foreign(4096, 'x');
  ImageView view;
  const Memory memory(foreign);
  EXPECT_EQ(view.open(memory.words.data(), foreign.size()), "this is not a file of a vitefa agent");
}

TEST(Image, EmptyEnvironment) {
  const std::string image = build_image(std::string(128, 'e'), {}, {}, {});
  const Memory memory(image);
  ImageView view;
  ASSERT_EQ(view.open(memory.words.data(), image.size()), "");
  EXPECT_EQ(view.environment().size(), 128U);
  EXPECT_EQ(view.count(), 0U);
  ImageView::Item item;
  EXPECT_EQ(view.find("a", item), ImageView::Lookup::missing);
}

}  // namespace
}  // namespace vitefa
