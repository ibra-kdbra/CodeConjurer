#include "core/store.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <random>

#include "core/limits.h"
#include "memory_directory.h"

namespace vitefa {
namespace {

using test::Crash;
using test::MemoryDirectory;

const std::string kSecret(32, 's');

Random counter() {
  return [n = std::uint64_t{1000}]() mutable { return ++n * 0x9E3779B97F4A7C15; };
}

void create(Directory& directory) {
  StoreInfo info;
  info.id = 77;
  info.server_name = "main";
  Store::create(directory, info, {{"admin", Role::admin, {}, kSecret, 0}});
}

Edit put(const std::string& name, const std::string& value, ValueType type = ValueType::string) {
  Edit edit;
  edit.name = name;
  edit.value = value;
  edit.type = type;
  return edit;
}

Edit drop(const std::string& name) {
  Edit edit;
  edit.name = name;
  edit.remove = true;
  return edit;
}

std::string status_and_text(const std::function<void()>& action) {
  try {
    action();
  } catch (const Error& error) {
    return std::to_string(static_cast<int>(error.status())) + " " + error.what();
  }
  return "";
}

// Everything that can be seen, as text.
std::string describe(const Database& data) {
  std::string out = "sequence " + std::to_string(data.info().sequence) + "\n";
  for (const auto& [name, key] : data.keys()) out += "key " + name + "\n";
  for (const auto& [name, environment] : data.environments()) {
    out += name + " " + std::to_string(environment.position.identity.sequence) + " revision " + std::to_string(environment.position.revision) +
           " base " + std::to_string(environment.base_revision) + " bytes " + std::to_string(environment.bytes) + "\n";
    for (const SettingPtr& s : environment.settings) {
      out += " " + s->name + "=" + s->value + " " + type_name(s->type) + " " + std::to_string(s->revision) + " " + std::to_string(s->created) +
             " " + std::to_string(s->changed) + " " + s->admin + "\n";
    }
    for (const CommitPtr& commit : environment.history) {
      out += " #" + std::to_string(commit->revision) + " " + commit->admin + " " + commit->comment;
      for (const Change& change : commit->changes) {
        out += " " + change.name() + ":" + (change.before ? change.before->value : "-") + ">" + (change.after ? change.after->value : "-");
      }
      out += "\n";
    }
  }
  return out;
}

class StoreTest : public ::testing::Test {
 protected:
  void SetUp() override {
    create(directory);
    store = std::make_unique<Store>(directory, Rules{}, counter());
    store->add_environment("shop", 1000);
  }
  ChangeResult set(const std::string& name, const std::string& value, std::int64_t now = 2000) {
    return store->change("shop", {put(name, value)}, false, now, "anna", "");
  }
  std::string reopened() { return describe(Store(directory, store->data().rules(), counter()).data()); }

  MemoryDirectory directory;
  std::unique_ptr<Store> store;
};

TEST_F(StoreTest, RevisionsGrowWithoutGaps) {
  EXPECT_EQ(store->data().require("shop").position.revision, 0U);
  EXPECT_EQ(set("a", "1").revision, 1U);
  EXPECT_EQ(set("b", "1").revision, 2U);
  const ChangeResult same = set("a", "1", 9000);
  EXPECT_TRUE(same.changes.empty());
  EXPECT_EQ(same.revision, 2U);
  EXPECT_EQ(store->change("shop", {put("a", "1", ValueType::json)}, false, 3000, "ben", "").revision, 3U);  // other type
  const SettingPtr a = find_setting(store->data().require("shop").settings, "a");
  EXPECT_EQ(a->revision, 3U);
  EXPECT_EQ(a->created, 2000);
  EXPECT_EQ(a->changed, 3000);
  EXPECT_EQ(a->admin, "ben");
  store->change("shop", {drop("a")}, false, 4000, "ben", "");
  EXPECT_EQ(set("a", "1", 5000).revision, 5U);
  EXPECT_EQ(find_setting(store->data().require("shop").settings, "a")->created, 5000);
  EXPECT_EQ(reopened(), describe(store->data()));
}

TEST_F(StoreTest, NamesAreComparedByteByByte) {
  store->add_environment("Shop", 0);
  set("Key", "1");
  set("key", "2");
  set("k\xC3\xA9y", "3");
  EXPECT_EQ(store->data().require("shop").settings.size(), 3U);
  EXPECT_EQ(store->data().require("Shop").settings.size(), 0U);
  std::string order;
  for (const SettingPtr& s : store->data().require("shop").settings) order += s->value;
  EXPECT_EQ(order, "123");
}

TEST_F(StoreTest, ErrorsNameTheirObject) {
  set("a", "1");
  EXPECT_EQ(status_and_text([&] { store->change("tset", {put("a", "1")}, false, 0, "x", ""); }), "3 environment 'tset' does not exist");
  EXPECT_EQ(status_and_text([&] { store->change("shop", {drop("zz")}, false, 0, "x", ""); }), "3 setting 'zz' does not exist in environment 'shop'");
  EXPECT_EQ(status_and_text([&] { store->add_environment("shop", 0); }), "1 environment 'shop' exists already");
  EXPECT_EQ(status_and_text([&] { store->remove_environment("shop", false); }), "1 environment 'shop' has 1 settings; use --force to delete them too");
  EXPECT_EQ(status_and_text([&] { store->change("shop", {put("a", "1"), put("a", "2")}, false, 0, "x", ""); }), "2 setting 'a' is changed twice");
  EXPECT_EQ(status_and_text([&] { store->remove_key("ghost"); }), "3 key 'ghost' does not exist");
  EXPECT_EQ(status_and_text([&] { store->remove_key("admin"); }), "1 key 'admin' is the last one with the role 'admin'");
  EXPECT_EQ(status_and_text([&] { store->add_key({"r", Role::reader, {"nowhere"}, kSecret, 0}); }), "3 environment 'nowhere' does not exist");
  EXPECT_EQ(status_and_text([&] { store->add_key({"r", Role::admin, {"shop"}, kSecret, 0}); }),
            "2 a key with the role 'admin' can not be limited to environments");
  EXPECT_NE(status_and_text([&] { store->add_key({"r", Role::reader, {}, "short", 0}); }), "");
  EXPECT_NE(status_and_text([&] { store->change("shop", {put("a", "2")}, false, 0, "x", std::string(1025, 'c')); }), "");
  EXPECT_NE(status_and_text([&] { store->change("shop", {put("a", "2")}, false, 0, "x", "a\nb"); }), "");
  EXPECT_EQ(store->data().require("shop").position.revision, 1U);
}

TEST_F(StoreTest, SetOnlyIfUnchanged) {
  const auto attempt = [&](const std::string& name, std::uint64_t revision) {
    Edit edit = put(name, "v" + std::to_string(revision));
    edit.if_revision = revision;
    return status_and_text([&] { store->change("shop", {edit}, false, 0, "x", ""); });
  };
  EXPECT_EQ(attempt("a", 0), "");
  EXPECT_EQ(attempt("a", 0), "4 setting 'a' has revision 1, not 0");
  EXPECT_EQ(attempt("a", 1), "");
  EXPECT_EQ(attempt("a", 1), "4 setting 'a' has revision 2, not 1");
  EXPECT_EQ(attempt("b", 5), "4 setting 'b' does not exist (revision 0), expected was revision 5");
}

TEST_F(StoreTest, SeveralChangesInOneRevision) {
  set("old", "x");
  const ChangeResult result = store->change("shop", {put("a", "1"), put("b", "2")}, true, 0, "x", "import");
  EXPECT_EQ(result.revision, 2U);
  EXPECT_EQ(result.changes.size(), 3U);
  EXPECT_EQ(find_setting(store->data().require("shop").settings, "old"), nullptr);
  // One wrong value refuses all of them.
  EXPECT_NE(status_and_text([&] { store->change("shop", {put("c", "1"), put("d", "x", ValueType::json)}, false, 0, "x", ""); }), "");
  EXPECT_EQ(find_setting(store->data().require("shop").settings, "c"), nullptr);
}

TEST_F(StoreTest, EnvironmentCreatedAgainIsAnotherOne) {
  set("a", "1");
  const Identity first = store->data().require("shop").position.identity;
  store->remove_environment("shop", true);
  EXPECT_EQ(store->data().find("shop"), nullptr);
  store->add_environment("shop", 0);
  EXPECT_NE(store->data().require("shop").position.identity, first);
  EXPECT_EQ(store->data().require("shop").position.revision, 0U);
  EXPECT_TRUE(store->data().require("shop").settings.empty());
  EXPECT_EQ(reopened(), describe(store->data()));
}

TEST_F(StoreTest, SizeOfAnEnvironmentIsLimited) {
  store->set_rules({1000, 100});
  EXPECT_EQ(set("a", std::string(99, 'x')).revision, 1U);  // exactly 100 with the name
  EXPECT_NE(status_and_text([&] { set("a", std::string(100, 'x')); }), "");
  EXPECT_EQ(status_and_text([&] { set("b", ""); }), "1 environment 'shop' would have 101 bytes of names and values, 100 are allowed");
  set("a", std::string(98, 'x'));
  set("b", "");
  store->set_rules({1000, 50});  // a lowered limit still allows to shrink
  EXPECT_EQ(status_and_text([&] { set("a", std::string(60, 'x')); }), "");
  EXPECT_NE(status_and_text([&] { set("a", std::string(61, 'x')); }), "");
}

TEST_F(StoreTest, NumberOfSettingsIsLimited) {
  std::vector<Edit> edits;
  for (std::size_t i = 0; i < kMaxSettings; ++i) edits.push_back(put("n" + std::to_string(i), ""));
  EXPECT_EQ(store->change("shop", edits, false, 0, "x", "").revision, 1U);
  EXPECT_EQ(status_and_text([&] { set("one more", ""); }), "1 environment 'shop' would have 100001 settings, 100000 are allowed");
  EXPECT_EQ(status_and_text([&] { set("n5", "changed"); }), "");
}

TEST_F(StoreTest, RollbackMakesANewRevision) {
  set("a", "1");
  set("b", "1");
  set("a", "2");
  store->change("shop", {drop("b"), put("c", "3")}, false, 0, "x", "");
  const ChangeResult result = store->rollback("shop", 2, 7000, "anna", "");
  EXPECT_EQ(result.revision, 5U);
  const Environment& shop = store->data().require("shop");
  EXPECT_EQ(shop.settings.size(), 2U);
  EXPECT_EQ(find_setting(shop.settings, "a")->value, "1");
  EXPECT_EQ(find_setting(shop.settings, "a")->revision, 5U);
  EXPECT_EQ(find_setting(shop.settings, "b")->value, "1");
  EXPECT_EQ(shop.history.size(), 5U);
  EXPECT_EQ(shop.history.back()->comment, "rollback to revision 2");
  EXPECT_TRUE(store->rollback("shop", 5, 0, "x", "").changes.empty());
  EXPECT_EQ(store->rollback("shop", 0, 0, "x", "").revision, 6U);
  EXPECT_TRUE(store->data().require("shop").settings.empty());
  EXPECT_EQ(status_and_text([&] { store->rollback("shop", 7, 0, "x", ""); }), "3 environment 'shop' has no revision 7, the newest is 6");
}

TEST_F(StoreTest, HistoryIsLimited) {
  store->set_rules({3, 1 << 20});
  for (int i = 1; i <= 10; ++i) set("a", std::to_string(i));
  const Environment& shop = store->data().require("shop");
  EXPECT_EQ(shop.history.size(), 3U);
  EXPECT_EQ(shop.base_revision, 7U);
  EXPECT_EQ(status_and_text([&] { store->rollback("shop", 6, 0, "x", ""); }),
            "3 revision 6 of environment 'shop' is not in the history any more, the oldest is 7");
  EXPECT_EQ(store->rollback("shop", 7, 0, "x", "").changes.size(), 1U);
  EXPECT_EQ(find_setting(store->data().require("shop").settings, "a")->value, "7");
  EXPECT_EQ(reopened(), describe(store->data()));
  store->set_rules({1000, 2});  // too small for two old values
  EXPECT_EQ(shop.history.size(), 1U);
  EXPECT_EQ(shop.base_revision, 10U);
}

TEST_F(StoreTest, CompactingChangesNothing) {
  store->set_rules({5, 1 << 20});
  for (int i = 0; i < 50; ++i) set("a" + std::to_string(i % 7), std::to_string(i));
  store->change("shop", {drop("a3")}, false, 0, "x", "gone");
  const std::string before = describe(store->data());
  const std::size_t size = directory.content(Store::kFile).size();
  store->compact();
  EXPECT_LT(directory.content(Store::kFile).size(), size);
  EXPECT_EQ(describe(store->data()), before);
  EXPECT_EQ(reopened(), before);
  set("b", "after");
  EXPECT_EQ(reopened(), describe(store->data()));
}

TEST_F(StoreTest, FileDoesNotGrowForEver) {
  const std::string value(100000, 'x');
  store->set_rules({2, 1 << 20});
  for (int i = 0; i < 300; ++i) set("a", value + std::to_string(i));
  EXPECT_LT(directory.content(Store::kFile).size(), std::size_t{10} << 20);
  EXPECT_EQ(reopened(), describe(store->data()));
}

// A model with nothing but maps, compared after every step.
TEST(StoreModel, RandomOperations) {
  MemoryDirectory directory;
  create(directory);
  auto store = std::make_unique<Store>(directory, Rules{20, 1 << 20}, counter());
  using State = std::map<std::string, std::string>;
  std::map<std::string, std::vector<State>> model;  // each revision of each environment
  std::mt19937 random(4711);
  for (int step = 0; step < 6000; ++step) {
    const std::string environment = "e" + std::to_string(random() % 3);
    const std::string name = "n" + std::to_string(random() % 8);
    const bool exists = model.count(environment) != 0;
    const unsigned action = random() % 100;
    std::string error;
    if (action < 3) {
      error = status_and_text([&] { store->add_environment(environment, step); });
      EXPECT_EQ(error.empty(), !exists);
      if (!exists) model[environment] = {State{}};
    } else if (action < 5) {
      error = status_and_text([&] { store->remove_environment(environment, true); });
      EXPECT_EQ(error.empty(), exists);
      model.erase(environment);
    } else if (action < 60) {
      const std::string value = std::to_string(random() % 4);
      error = status_and_text([&] { store->change(environment, {put(name, value)}, false, step, "x", ""); });
      EXPECT_EQ(error.empty(), exists);
      if (exists && (model[environment].back().count(name) == 0 || model[environment].back()[name] != value)) {
        model[environment].push_back(model[environment].back());
        model[environment].back()[name] = value;
      }
    } else if (action < 80) {
      error = status_and_text([&] { store->change(environment, {drop(name)}, false, step, "x", ""); });
      const bool possible = exists && model[environment].back().count(name) != 0;
      EXPECT_EQ(error.empty(), possible);
      if (possible) {
        model[environment].push_back(model[environment].back());
        model[environment].back().erase(name);
      }
    } else if (action < 90 && exists) {
      const std::size_t newest = model[environment].size() - 1;
      const std::size_t target = newest - random() % (newest + 1);
      const std::size_t oldest = newest > 20 ? newest - 20 : 0;
      error = status_and_text([&] { store->rollback(environment, target, step, "x", ""); });
      EXPECT_EQ(error.empty(), target >= oldest) << target << " " << newest;
      if (target >= oldest && model[environment][target] != model[environment].back()) model[environment].push_back(model[environment][target]);
    } else if (action < 95) {
      store->compact();
    } else {
      const std::string before = describe(store->data());
      store = std::make_unique<Store>(directory, Rules{20, 1 << 20}, counter());
      ASSERT_EQ(describe(store->data()), before);
    }
    ASSERT_EQ(store->data().environments().size(), model.size());
    for (const auto& [name_of, revisions] : model) {
      const Environment& actual = store->data().require(name_of);
      ASSERT_EQ(actual.position.revision, revisions.size() - 1);
      State state;
      std::uint64_t bytes = 0;
      for (const SettingPtr& s : actual.settings) {
        state[s->name] = s->value;
        bytes += s->bytes();
      }
      ASSERT_EQ(state, revisions.back());
      ASSERT_EQ(actual.bytes, bytes);
    }
  }
}

// A sequence with all kinds of records; `confirmed` is the last state that was reported as done.
void work(Store& store, std::string& confirmed, std::string& pending) {
  const auto run = [&](const std::function<void()>& action) {
    pending.clear();
    action();
    confirmed = describe(store.data());
  };
  run([&] { store.add_environment("one", 1); });
  for (int i = 0; i < 4; ++i) run([&] { store.change("one", {put("a", std::string(50, static_cast<char>('a' + i)))}, false, i, "x", "c"); });
  run([&] { store.add_key({"web", Role::agent, {"one"}, kSecret, 0}); });
  run([&] { store.change("one", {put("b", "2"), drop("a")}, false, 7, "x", ""); });
  run([&] { store.compact(); });
  run([&] { store.change("one", {put("c", "3")}, false, 8, "x", ""); });
  run([&] { store.remove_environment("one", true); });
  run([&] { store.remove_key("web"); });
}

TEST(StoreCrash, PowerFailureAtEveryStep) {
  int steps = 0;
  {
    MemoryDirectory directory;
    create(directory);
    Store store(directory, Rules{}, counter());
    directory.before_step = [&](const char*) { ++steps; };
    std::string confirmed;
    std::string pending;
    work(store, confirmed, pending);
  }
  ASSERT_GT(steps, 25);
  // The states a complete run passes through.
  std::vector<std::string> states;
  {
    MemoryDirectory directory;
    create(directory);
    Store store(directory, Rules{}, counter());
    states.push_back(describe(store.data()));
    store.set_observer([&](const Database::Touched&) { states.push_back(describe(store.data())); });
    std::string confirmed;
    std::string pending;
    work(store, confirmed, pending);
  }
  int warnings = 0;
  for (int stop = 1; stop <= steps; ++stop) {
    MemoryDirectory directory;
    create(directory);
    Store store(directory, Rules{}, counter());
    std::string confirmed = describe(store.data());
    std::string pending;
    int step = 0;
    directory.before_step = [&](const char*) {
      if (++step == stop) throw Crash{};
    };
    try {
      work(store, confirmed, pending);
      FAIL() << "no crash at step " << stop;
    } catch (const Crash&) {
    }
    for (const double share : {0.0, 0.01, 0.5, 0.99, 1.0}) {
      for (const bool names_arrived : {false, true}) {
        const auto left = directory.after_power_failure(share, names_arrived);
        Store after(*left, Rules{}, counter());
        warnings += static_cast<int>(after.warnings().size());
        const std::string state = describe(after.data());
        // The last confirmed state, or the next one if everything of it had arrived.
        const auto place = std::find(states.begin(), states.end(), confirmed);
        ASSERT_NE(place, states.end());
        const bool next = place + 1 != states.end() && state == *(place + 1);
        EXPECT_TRUE(state == confirmed || next) << "stopped at step " << stop << " with share " << share << "\n" << state << "\n" << confirmed;
        if (after.data().find("one") != nullptr) after.change("one", {put("later", "1")}, false, 9, "x", "");  // it goes on
      }
    }
  }
  EXPECT_GT(warnings, 0);
}

TEST(StoreCrash, FullDiskAtEveryStep) {
  for (int stop = 1; stop < 40; ++stop) {
    MemoryDirectory directory;
    create(directory);
    Store store(directory, Rules{}, counter());
    int step = 0;
    int failures = 0;
    directory.before_step = [&](const char*) {
      if (++step >= stop && step < stop + 3) throw StorageError("memory: no space left");
    };
    const auto run = [&](const std::function<void()>& action) {
      const std::string before = describe(store.data());
      const std::string error = status_and_text(action);
      if (error.empty()) return;
      ++failures;
      EXPECT_NE(error.find("no space left"), std::string::npos) << error;
      EXPECT_EQ(describe(store.data()), before);
    };
    run([&] { store.add_environment("one", 1); });
    for (int i = 0; i < 12; ++i) {
      if (store.data().find("one") == nullptr) {
        run([&] { store.add_environment("one", 1); });
      } else {
        run([&] { store.change("one", {put("a", std::to_string(i))}, false, i, "x", ""); });
      }
      if (i == 5) run([&] { store.compact(); });
    }
    if (stop < 20) {
      EXPECT_GT(failures, 0) << stop;
    }
    directory.before_step = nullptr;
    store.change("one", {put("end", "1")}, false, 0, "x", "");  // works again without a restart
    Store again(directory, Rules{}, counter());
    EXPECT_EQ(describe(again.data()), describe(store.data()));
    EXPECT_TRUE(again.warnings().empty());
  }
}

TEST(StoreCrash, HalfWrittenRecordOnAFullDisk) {
  MemoryDirectory directory;
  create(directory);
  Store store(directory, Rules{}, counter());
  store.add_environment("one", 1);
  store.change("one", {put("a", "1")}, false, 1, "x", "");
  directory.space = 30;
  EXPECT_NE(status_and_text([&] { store.change("one", {put("a", std::string(500, 'x'))}, false, 1, "x", ""); }), "");
  EXPECT_EQ(find_setting(store.data().require("one").settings, "a")->value, "1");
  directory.space = SIZE_MAX;
  store.change("one", {put("a", "3")}, false, 1, "x", "");
  EXPECT_EQ(describe(Store(directory, Rules{}, counter()).data()), describe(store.data()));
}

TEST(StoreDamage, EveryChangedByteIsNoticed) {
  MemoryDirectory directory;
  create(directory);
  {
    Store store(directory, Rules{}, counter());
    store.add_environment("one", 1);
    store.change("one", {put("a", "value")}, false, 1, "x", "");
  }
  const std::string good = directory.content(Store::kFile);
  for (std::size_t i = 0; i < good.size(); ++i) {
    for (const int change : {1, 0x80, 0xFF}) {
      const auto copy = directory.copy();
      copy->content(Store::kFile)[i] = static_cast<char>(good[i] ^ change);
      const std::string error = status_and_text([&] { Store(*copy, Rules{}, counter()); });
      EXPECT_EQ(error.rfind("1 store 'memory/store.vfa' ", 0), 0U) << i << " " << error;
    }
  }
}

TEST(StoreDamage, CutOffAnywhere) {
  MemoryDirectory directory;
  create(directory);
  const std::size_t start = directory.content(Store::kFile).size();
  std::string before_last;
  std::size_t last = 0;
  std::string newest;
  {
    Store store(directory, Rules{}, counter());
    store.add_environment("one", 1);
    before_last = describe(store.data());
    last = directory.content(Store::kFile).size();
    store.change("one", {put("a", "value")}, false, 1, "x", "");
    newest = describe(store.data());
  }
  const std::string good = directory.content(Store::kFile);
  for (std::size_t length = last; length < good.size(); ++length) {
    const auto copy = directory.copy();
    copy->content(Store::kFile).resize(length);
    Store store(*copy, Rules{}, counter());
    EXPECT_EQ(describe(store.data()), before_last);
    EXPECT_EQ(store.warnings().size(), length == last ? 0U : 1U);
    // Zeros in place of the missing bytes are the same case.
    const auto zeros = directory.copy();
    std::string& content = zeros->content(Store::kFile);
    if (length <= good.size() - 8) {
      std::fill(content.begin() + static_cast<std::ptrdiff_t>(length), content.end(), '\0');
      EXPECT_EQ(describe(Store(*zeros, Rules{}, counter()).data()), before_last) << length;
    }
  }
  for (std::size_t length = 0; length < start; ++length) {
    const auto copy = directory.copy();
    copy->content(Store::kFile).resize(length);
    EXPECT_NE(status_and_text([&] { Store(*copy, Rules{}, counter()); }), "") << "an empty store in place of a damaged one";
  }
  MemoryDirectory empty;
  EXPECT_EQ(status_and_text([&] { Store(empty, Rules{}, counter()); }), "1 there is no store at 'memory/store.vfa'");
}

void copy_state(const Store& from, Store& to) {
  to.begin_replacement();
  SnapshotSource source(from.data());
  std::string record;
  while (source.next(record)) to.add_to_replacement(record);
  to.finish_replacement();
}

TEST(StoreFollower, FollowsAndIsPromoted) {
  MemoryDirectory first;
  create(first);
  Store primary(first, Rules{}, counter());
  primary.add_environment("one", 1);
  primary.change("one", {put("a", "1")}, false, 1, "x", "");

  MemoryDirectory second;
  StoreInfo info;
  info.id = 5;
  info.role = ServerRole::follower;
  info.server_name = "copy";
  Store::create(second, info, {});
  Store follower(second, Rules{}, counter());
  EXPECT_NE(status_and_text([&] { follower.promote(); }), "");
  copy_state(primary, follower);
  EXPECT_EQ(describe(follower.data()), describe(primary.data()));
  EXPECT_EQ(follower.data().info().role, ServerRole::follower);
  EXPECT_EQ(follower.data().info().server_name, "copy");
  EXPECT_EQ(follower.data().info().id, 77U);

  primary.change("one", {put("b", "2")}, false, 1, "x", "");
  primary.remove_environment("one", true);
  for (const Store::Recent& recent : primary.recent()) {
    if (recent.sequence > follower.data().info().sequence) follower.append(*recent.record);
  }
  EXPECT_EQ(describe(follower.data()), describe(primary.data()));
  EXPECT_EQ(follower.data().info().tag, primary.data().info().tag);

  // A record that does not fit is refused and leaves no trace.
  EXPECT_THROW(follower.append(*primary.recent().front().record), std::invalid_argument);
  EXPECT_THROW(follower.append("nonsense"), std::invalid_argument);
  EXPECT_EQ(describe(Store(second, Rules{}, counter()).data()), describe(primary.data()));

  follower.promote();
  Store promoted(second, Rules{}, counter());
  EXPECT_EQ(promoted.data().info().role, ServerRole::primary);
  promoted.add_environment("two", 1);
  EXPECT_NE(status_and_text([&] { promoted.promote(); }), "");
}

}  // namespace
}  // namespace vitefa
