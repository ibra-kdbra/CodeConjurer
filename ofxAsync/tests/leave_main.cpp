// Leaves main() while the pool of the library is in the state that the argument names. A second argument decides whether
// the pool is a local or a static object. The status is 0 if everything ended well.
#include "background.h"

#include <cstdlib>
#include <cstring>

namespace {

std::atomic<int> running{0};

// Stands for the global objects of an application, which must outlive the tasks that use them.
struct Global {
    std::string text = "some text that does not fit into the string object itself";
    ~Global() {
        if (running != 0) std::_Exit(3);
        text.clear();
    }
} global;

struct Running {
    Running() { ++running; }
    ~Running() { --running; }
};

void uses(background::Token token) {
    const Running mark;
    while (token.sleepFor(std::chrono::seconds(100))) {}
    for (int i = 0; i < 100; ++i) {
        std::this_thread::yield();
        if (global.text.size() != 57) std::_Exit(4);
    }
}

int leave(background::Pool& pool, const char* state) {
    if (std::strcmp(state, "cancelled") == 0) {
        for (int i = 0; i < 4; ++i) pool.submit(uses);
        pool.cancelAll();
    } else if (std::strcmp(state, "empty_tasks") == 0) {
        for (int i = 0; i < 20; ++i) pool.submit([] {});
        pool.waitForAll();
    } else if (std::strcmp(state, "nested_tasks") == 0) {
        for (int i = 0; i < 10; ++i)
            pool.submit([&pool](background::Token token) {
                try {
                    for (int k = 0; k < 3; ++k) pool.submit(uses);
                } catch (const background::PoolClosed&) {
                    if (!token.stopRequested()) std::_Exit(5);
                }
            });
        std::this_thread::yield();
    } else if (std::strcmp(state, "active") == 0) {
        for (int i = 0; i < 4; ++i)
            pool.submit(uses).onSuccess([] { std::_Exit(6); }).onCancel([] { std::_Exit(7); });
        while (running == 0) std::this_thread::yield();
    } else if (std::strcmp(state, "exit_by_callback") == 0) {
        pool.submit([] {}).onSuccess([] { std::exit(0); });
        for (int i = 0; i < 4; ++i) pool.submit(uses);
        while (true) pool.dispatch();
    } else {
        return 2;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    if (std::strcmp(argv[2], "static") == 0) {
        static background::Pool pool(3);
        return leave(pool, argv[1]);
    }
    background::Pool pool(3);
    return leave(pool, argv[1]);
}
