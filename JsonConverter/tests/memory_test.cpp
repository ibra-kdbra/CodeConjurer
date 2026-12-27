// Every allocation fails once, in turn: std::bad_alloc must come out, and nothing may leak.
// This program replaces operator new, so it does not share an executable with the other tests.

#include <jsonconverter/json.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdlib>
#include <new>
#include <string>

namespace json = jsonconverter;
using json::Value;

namespace {

constexpr long never = -1;
long until_failure = never;  // allocations that still succeed
long living = 0;             // blocks that are not freed yet

void* allocate(std::size_t size) {
    if (until_failure == 0) {
        until_failure = never;  // what happens afterwards, such as making a message, works again
        throw std::bad_alloc();
    }
    if (until_failure > 0) {
        --until_failure;
    }
    void* const memory = std::malloc(size > 0 ? size : 1);
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    ++living;
    return memory;
}

void deallocate(void* memory) noexcept {
    if (memory != nullptr) {
        --living;
        std::free(memory);
    }
}

}  // namespace

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocate(size);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept { return operator new(size, tag); }
void operator delete(void* memory) noexcept { deallocate(memory); }
void operator delete[](void* memory) noexcept { deallocate(memory); }
void operator delete(void* memory, std::size_t) noexcept { deallocate(memory); }
void operator delete[](void* memory, std::size_t) noexcept { deallocate(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { deallocate(memory); }
void operator delete[](void* memory, const std::nothrow_t&) noexcept { deallocate(memory); }

namespace {

// Runs the action again and again, with one more successful allocation each time, until it gets
// through. Returns the number of failures.
template <class Action>
long fail_everywhere(Action action) {
    for (long successes = 0;; ++successes) {
        const long before = living;
        bool complete = false;
        until_failure = successes;
        try {
            action();
            complete = true;
        } catch (const std::bad_alloc&) {
        }
        const bool injected = until_failure == never;
        until_failure = never;
        EXPECT_EQ(living, before) << "leak after " << successes << " allocations";
        if (complete) {
            EXPECT_FALSE(injected) << "a failure was swallowed after " << successes << " allocations";
            return successes;
        }
        if (testing::Test::HasFailure()) {
            return successes;
        }
    }
}

const std::string text = R"({"name":"a text that is too long to be stored in place","list":[1,2.5,[true,null],{"x":{}}],)"
                         R"("a name that is too long to be stored in place":"\u00fc\n","list":[3,"another rather long text here"],)"
                         R"("b":1,"c":1,"d":1,"e":1,"f":1,"g":1,"h":1,"i":1,"j":1,"k":1,"l":1,"m":1,"n":1,"o":1})";

}  // namespace

TEST(Memory, Read) {
    EXPECT_GT(fail_everywhere([] { EXPECT_EQ(json::read(text).size(), 17U); }), 40);
    EXPECT_GT(fail_everywhere([] { EXPECT_TRUE(json::try_read(text).ok()); }), 40);
}

TEST(Memory, ReadALongNumber) {
    const std::string number = "0." + std::string(5000, '1');
    fail_everywhere([&number] { EXPECT_GT(json::read(number).as<double>(), 0.1); });
    const std::string tiny = "0." + std::string(5000, '0') + "1";
    fail_everywhere([&tiny] { EXPECT_EQ(json::read(tiny).as<double>(), 0.0); });
}

TEST(Memory, ReadWithAnError) {
    const std::string cut = text.substr(0, text.size() - 1);
    EXPECT_GT(fail_everywhere([&cut] { EXPECT_FALSE(json::try_read(cut).ok()); }), 40);
}

TEST(Memory, ChangeCopyAndCompare) {
    const Value original = json::read(text);
    fail_everywhere([&original] {
        Value value = original;
        value["new"]["inner"] = json::array({1, "a text that is too long to be stored in place"});
        value["list"].append(value["name"]);
        value["list"].insert(0, value);
        value.erase("b");
        value = value["list"];
        EXPECT_EQ(json::first_difference(value[0]["c"], original["c"]), std::nullopt);
        value[0].set_path("/a~1b", original);
        json::merge_patch(value, original);
        value.remove_path("/list");
    });
}

TEST(Memory, AFailedChangeLeavesAUsableValue) {
    const Value original = json::read(text);
    for (long successes = 0;; ++successes) {
        Value value = original;
        until_failure = successes;
        try {
            value["one more name that is too long to be stored in place"] = original;
            until_failure = never;
            break;
        } catch (const std::bad_alloc&) {
            until_failure = never;
            value.erase("one more name that is too long to be stored in place");  // may exist, with null
            ASSERT_EQ(value, original);
        }
    }
}

TEST(Memory, Write) {
    const Value value = json::read(text);
    json::WriteOptions options;
    options.layout = json::Layout::spaces;
    options.sort_names = true;
    options.one_line_width = 30;
    options.ascii_only = true;
    EXPECT_GT(fail_everywhere([&] { EXPECT_FALSE(json::write(value, options).empty()); }), 5);
}

TEST(Memory, Formats) {
    const std::string lines = text + "\n" + text + "\n";
    fail_everywhere([&lines] { EXPECT_FALSE(json::write_lines(json::read_lines(lines)).empty()); });
    const std::string table = "name,a long name for a column in this table\r\nAda,\"a text, too long to be stored in place\"\r\n";
    fail_everywhere([&table] { EXPECT_EQ(json::write_csv(json::read_csv(table)), table); });
}
