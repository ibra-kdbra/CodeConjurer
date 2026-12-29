// Libraries that are loaded and unloaded, and several copies of the hook library in one process.
#include <hook/hook.hpp>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "support.hpp"

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

using hook::Code;
using hook::Hook;

NOINLINE int add(int a, int b) {
    volatile int sum = a;
    sum = sum + b;
    return sum;
}

namespace {

int multiply(int a, int b) { return a * b; }

class Library {
public:
    explicit Library(const char* name) {
#if defined(_WIN32)
        handle_ = LoadLibraryA((std::string(name) + ".dll").c_str());  // from the directory of the program
#else
        handle_ = dlopen((std::string(LIBRARY_DIRECTORY "/") + name + ".so").c_str(), RTLD_NOW);
#endif
    }
    Library(Library&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
    ~Library() { unload(); }

    void unload() {
        if (handle_ != nullptr) {
#if defined(_WIN32)
            FreeLibrary(handle_);
#else
            dlclose(handle_);
#endif
            handle_ = nullptr;
        }
    }
    bool loaded() const { return handle_ != nullptr; }

    template <typename Function>
    Function* find(const char* name) const {
#if defined(_WIN32)
        return reinterpret_cast<Function*>(reinterpret_cast<void*>(GetProcAddress(handle_, name)));
#else
        return reinterpret_cast<Function*>(dlsym(handle_, name));
#endif
    }

private:
#if defined(_WIN32)
    HMODULE handle_ = nullptr;
#else
    void* handle_ = nullptr;
#endif
};

// A library with its own copy of the hook library.
struct User : Library {
    explicit User(const char* name)
        : Library(name),
          install(find<Code(int (*)(int, int))>("user_install")),
          remove(find<Code()>("user_remove")),
          count(find<int()>("user_count")),
          stop(find<bool()>("user_stop")) {}

    Code (*install)(int (*)(int, int));
    Code (*remove)();
    int (*count)();
    bool (*stop)();
};

}  // namespace

TEST(Loading, LibraryWithHooksCanBeUnloaded) {
    const Snapshot before(reinterpret_cast<void*>(&add));
    for (int i = 0; i < 20; ++i) {
        User user("user_a");
        ASSERT_TRUE(user.loaded());
        ASSERT_EQ(user.install(&add), Code::none);
        ASSERT_EQ(add(3, 4), 107);
        ASSERT_EQ(user.count(), 1);
        ASSERT_EQ(hook::count(), 0U) << "the program has its own list";
        if (i % 2 == 0) {
            ASSERT_TRUE(user.stop());
        }  // otherwise the destructor of the hook does it
        user.unload();
        ASSERT_EQ(add(3, 4), 7);
        ASSERT_TRUE(before.same());
    }
}

TEST(Loading, LibraryCanBeUnloadedWhileThreadsCallTheFunction) {
    std::atomic<bool> stop{false};
    std::atomic<long> wrong{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([&] {
            while (!stop) {
                for (int j = 0; j < 100; ++j) {
                    const int result = add(3, 4);
                    wrong += result != 7 && result != 107 ? 1 : 0;
                }
                std::this_thread::sleep_for(std::chrono::microseconds(10));
            }
        });
    }
    for (int i = 0; i < 100; ++i) {
        User user("user_a");
        ASSERT_EQ(user.install(&add), Code::none);
        ASSERT_EQ(add(3, 4), 107);
        ASSERT_TRUE(user.stop());
        user.unload();
    }
    stop = true;
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(wrong, 0);
}

TEST(Loading, TargetCanBeUnloaded) {
    Hook<int(int, int)> hook;
    for (int i = 0; i < 3; ++i) {
        Library target("target_library");
        ASSERT_TRUE(target.loaded());
        int (*const function)(int, int) = target.find<int(int, int)>("target_add");
        ASSERT_NE(function, nullptr);
        ASSERT_TRUE(succeeded(hook.install(function, &multiply)));
        EXPECT_EQ(function(3, 4), 12);
        target.unload();
        EXPECT_TRUE(has_code(hook.remove(), Code::module_gone));
        EXPECT_FALSE(hook.installed());
        EXPECT_EQ(hook::count(), 0U);
    }
}

TEST(Loading, ANewLibraryAtTheSamePlaceIsNotChanged) {
    Hook<int(int, int)> hook;
    Library target("target_library");
    int (*const function)(int, int) = target.find<int(int, int)>("target_add");
    ASSERT_TRUE(succeeded(hook.install(function, &multiply)));
    target.unload();
    const Library again("target_library");
    int (*const new_function)(int, int) = again.find<int(int, int)>("target_add");
    if (new_function != function) {
        GTEST_SKIP() << "the library is at another place";
    }
    const Bytes bytes(reinterpret_cast<std::uint8_t*>(new_function), reinterpret_cast<std::uint8_t*>(new_function) + 16);
    EXPECT_EQ(new_function(3, 4), 7);
    // Another hook takes the place of the forgotten one.
    Hook<int(int, int)> second;
    ASSERT_TRUE(succeeded(second.install(new_function, &multiply)));
    EXPECT_TRUE(has_code(hook.remove(), Code::not_hooked));
    EXPECT_EQ(new_function(3, 4), 12);
    ASSERT_TRUE(succeeded(second.remove()));
    EXPECT_EQ(Bytes(reinterpret_cast<std::uint8_t*>(new_function), reinterpret_cast<std::uint8_t*>(new_function) + 16), bytes);
}

TEST(Loading, AFunctionByName) {
    const Library target("target_library");
    int (*const function)(int, int) = target.find<int(int, int)>("target_add");
    Hook<int(int, int)> hook;
#if defined(_WIN32)
    const std::string name = "target_library.dll";
#else
    const std::string name = LIBRARY_DIRECTORY "/target_library.so";
#endif
    ASSERT_TRUE(succeeded(hook.install(name.c_str(), "target_add", &multiply)));
    EXPECT_EQ(function(3, 4), 12);
}

TEST(TwoCopies, LastInFirstOut) {
    const Snapshot before(reinterpret_cast<void*>(&add));
    const User a("user_a");
    const User b("user_b");
    for (int i = 0; i < 3; ++i) {
        ASSERT_EQ(a.install(&add), Code::none);
        ASSERT_EQ(add(3, 4), 107);
        ASSERT_EQ(b.install(&add), Code::none);
        ASSERT_EQ(add(3, 4), 1107);
        ASSERT_EQ(a.count(), 1);
        ASSERT_EQ(b.count(), 1);
        ASSERT_EQ(b.remove(), Code::none);
        ASSERT_EQ(add(3, 4), 107);
        ASSERT_EQ(a.remove(), Code::none);
        ASSERT_EQ(add(3, 4), 7);
        ASSERT_TRUE(before.same());
    }
}

TEST(TwoCopies, FirstInFirstOutIsRefused) {
    const Snapshot before(reinterpret_cast<void*>(&add));
    const User a("user_a");
    const User b("user_b");
    ASSERT_EQ(a.install(&add), Code::none);
    ASSERT_EQ(b.install(&add), Code::none);
    EXPECT_EQ(a.remove(), Code::changed_by_others);
    EXPECT_FALSE(a.stop()) << "the library must stay loaded";
    EXPECT_EQ(add(3, 4), 1107) << "both hooks go on working";
    EXPECT_EQ(b.remove(), Code::none);
    EXPECT_EQ(add(3, 4), 107);
    EXPECT_EQ(a.remove(), Code::none);
    EXPECT_EQ(add(3, 4), 7);
    EXPECT_TRUE(before.same());
}

TEST(TwoCopies, ProgramAndLibrary) {
    const Snapshot before(reinterpret_cast<void*>(&add));
    const User a("user_a");
    Hook<int(int, int)> hook;
    ASSERT_EQ(a.install(&add), Code::none);
    ASSERT_TRUE(succeeded(hook.install(&add, &multiply)));
    EXPECT_EQ(add(3, 4), 12);
    EXPECT_EQ(hook.original(3, 4), 107);
    EXPECT_EQ(a.remove(), Code::changed_by_others);
    ASSERT_TRUE(succeeded(hook.disable()));
    EXPECT_EQ(add(3, 4), 107);
    ASSERT_TRUE(succeeded(hook.remove()));
    EXPECT_EQ(a.remove(), Code::none);
    EXPECT_TRUE(before.same());
}

TEST(TwoCopies, ChangeCodeAtTheSameTime) {
    // Each copy hooks its own function, but the functions are on the same page.
    const Bytes code = load_argument(0) + nops(12) + Bytes{0xc3};
    const Memory memory(code + nops(32 - code.size()) + code);
    const User a("user_a");
    std::atomic<long> wrong{0};
    std::thread thread([&] {
        int (*const function)(int, int) = memory.function<int(int, int)>(32);
        for (int i = 0; i < 300; ++i) {
            wrong += a.install(function) != Code::none ? 1 : 0;
            wrong += function(5, 0) != 105 ? 1 : 0;
            wrong += a.remove() != Code::none ? 1 : 0;
            wrong += function(5, 0) != 5 ? 1 : 0;
        }
    });
    for (int i = 0; i < 300; ++i) {
        Hook<int(int)> hook;
        ASSERT_TRUE(succeeded(hook.install(memory.function(), +[](int value) { return -value; })));
        ASSERT_EQ(memory.function()(5), -5);
        ASSERT_TRUE(succeeded(hook.remove()));
        ASSERT_EQ(memory.function()(5), 5);
    }
    thread.join();
    EXPECT_EQ(wrong, 0);
}

TEST(TwoCopies, HookTheSameFunctionAtTheSameTime) {
    // Either one hook is refused, or the calls go through both.
    const Snapshot before(reinterpret_cast<void*>(&add));
    const User a("user_a");
    const User b("user_b");
    constexpr int rounds = 1000;
    std::atomic<int> round_a{0};
    std::atomic<int> round_b{0};
    Code code_a = Code::none;
    std::thread thread([&] {
        for (int i = 1; i <= rounds; ++i) {
            while (round_a.load() != i) {
                std::this_thread::yield();
            }
            code_a = a.install(&add);
            round_b = i;
        }
    });
    int wrong = 0;
    for (int i = 1; i <= rounds; ++i) {
        round_a = i;
        const Code code_b = b.install(&add);
        while (round_b.load() != i) {
            std::this_thread::yield();
        }
        wrong += code_a != Code::none && code_a != Code::changed_by_others ? 1 : 0;
        wrong += code_b != Code::none && code_b != Code::changed_by_others ? 1 : 0;
        const int expected = 7 + (code_a == Code::none ? 100 : 0) + (code_b == Code::none ? 1000 : 0);
        wrong += add(3, 4) != expected ? 1 : 0;
        // The hook that was installed first can only be removed after the other one.
        const bool a_was_first = code_a == Code::none && a.remove() == Code::changed_by_others;
        wrong += code_b == Code::none && b.remove() != Code::none ? 1 : 0;
        wrong += a_was_first && a.remove() != Code::none ? 1 : 0;
        wrong += before.same() ? 0 : 1;
    }
    thread.join();
    EXPECT_EQ(wrong, 0);
}

#if defined(__linux__)

namespace {

// The hook object goes away at the end of the program, but its hook has to stay, because the library
// has hooked the function too. The replacement still needs the original then.
[[noreturn]] void exit_with_a_hook_that_stays() {
    struct Last {
        ~Last() {
            // The library adds 100 until its own destructor runs, which is later if it was preloaded.
            const int result = add(3, 4);
            std::_Exit(result == 8 || result == 108 ? 0 : 1);
        }
    };
    static const Last last;
    const User* a = new User("user_a");
    static Hook<int(int, int)> guard;
    const bool good = !guard.install(&add, +[](int x, int y) { return guard.original(x, y) + 1; }) &&
                      a->install(&add) == Code::none && add(3, 4) == 108;
    std::exit(good ? 0 : 2);  // destructors: guard, the hook of the library, last
}

}  // namespace

TEST(TwoCopies, AHookThatHasToStayStillFindsTheOriginal) {
    EXPECT_EXIT(exit_with_a_hook_that_stays(), testing::ExitedWithCode(0), "");
}

#endif
