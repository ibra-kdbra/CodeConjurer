// The examples of the README that are not a part of the example programs.
#include <HookLib.h>
#include <hook/hook.hpp>

#include <cstdio>
#include <ctime>

#include "support.hpp"

// The library

NOINLINE int volume(int level) {
    volatile int result = level;
    return result * 10;
}
NOINLINE int balance(int left, int right) {
    volatile int result = left;
    return result - right;
}

class Player {
public:
    NOINLINE bool play(int track) {
        track_ = track;
        return track_ > 0;
    }
    int track() const { return track_; }

private:
    volatile int track_ = 0;
};

namespace {

int silent(int) { return 0; }
int centered(int, int) { return 0; }

}  // namespace

// By name

#if defined(_WIN32)
hook::Hook<void WINAPI(DWORD)> sleep_hook;
void WINAPI no_sleep(DWORD) {}

bool skip_all_pauses() { return !sleep_hook.install("kernel32.dll", "Sleep", &no_sleep); }
#else
hook::Hook<int(const timespec*, timespec*)> sleep_hook;
int no_sleep(const timespec*, timespec*) { return 0; }

bool skip_all_pauses() { return !sleep_hook.install("libc.so.6", "nanosleep", &no_sleep); }
#endif

TEST(Readme, ByName) {
    ASSERT_TRUE(skip_all_pauses());
    const auto begin = std::chrono::steady_clock::now();
#if defined(_WIN32)
    Sleep(5000);
#else
    const timespec time = {5, 0};
    nanosleep(&time, nullptr);
#endif
    EXPECT_LT(std::chrono::steady_clock::now() - begin, std::chrono::seconds(4));
    ASSERT_TRUE(succeeded(sleep_hook.remove()));
}

// Members

#if defined(_WIN32) && !defined(_WIN64)
#define THISCALL __thiscall
#else
#define THISCALL
#endif

hook::Hook<bool THISCALL(Player*, int)> play_hook;

bool THISCALL play_next(Player* player, int track) { return play_hook.original(player, track + 1); }

bool change_player() { return !play_hook.install_address(hook::member_address(&Player::play), &play_next); }

TEST(Readme, Members) {
    ASSERT_TRUE(change_player());
    Player player;
    EXPECT_TRUE(player.play(7));
    EXPECT_EQ(player.track(), 8);
    ASSERT_TRUE(succeeded(play_hook.remove()));
}

// Several hooks

hook::Hook<int(int)> volume_hook;
hook::Hook<int(int, int)> balance_hook;

hook::Error mute() {
    hook::Transaction transaction;
    transaction.install(volume_hook, &volume, &silent);
    transaction.install(balance_hook, &balance, &centered);
    return transaction.commit();
}

TEST(Readme, Transactions) {
    ASSERT_TRUE(succeeded(mute()));
    EXPECT_EQ(volume(3), 0);
    EXPECT_EQ(balance(3, 2), 0);
    ASSERT_TRUE(succeeded(hook::remove_all()));
    EXPECT_EQ(volume(3), 30);
    EXPECT_EQ(balance(3, 2), 1);
}

// The old interface

bool use_old_interface() {
    void* target = reinterpret_cast<void*>(&volume);
    void* replacement = reinterpret_cast<void*>(&silent);
    if (!HookLib::InstallHook(target, replacement, HookLib::JMP_LONG)) {
        return false;
    }
    std::printf("volume: %d\n", volume(3));  // volume: 0
    return HookLib::RemoveHook(target);
}

TEST(Readme, OldInterface) {
    EXPECT_TRUE(use_old_interface());
    EXPECT_EQ(volume(3), 30);
}
