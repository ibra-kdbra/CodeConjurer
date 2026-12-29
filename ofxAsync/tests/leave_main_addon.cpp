// Leaves main() while the pool of the addon is in the state that the argument names, without an exit event before. The
// status is 0 if everything ended well.
#include "ofxAsync.h"

#include <cstdlib>
#include <cstring>

namespace {

std::atomic<int> running{0};

struct Global {
    std::string text = "some text that does not fit into the string object itself";
    ~Global() {
        if (running != 0) std::_Exit(3);
        text.clear();
    }
} global;

void uses(ofxAsync::Token token) {
    ++running;
    while (token.sleepFor(std::chrono::seconds(100))) {}
    for (int i = 0; i < 100; ++i) {
        std::this_thread::yield();
        ofxAsync::isRunning(i);
        if (global.text.size() != 57) std::_Exit(4);
    }
    --running;
}

// As in openFrameworks: a function of atexit() that sends the exit event if this has not happened before. It was registered
// before the pool of the addon exists, so it runs after the end of it.
void lateExit() {
    standin::exit();
    standin::frame();
    ofxAsync::stopAll();
    ofxAsync::waitForAll();
    try {
        ofxAsync::run([] {});
        std::_Exit(8);
    } catch (const ofxAsync::PoolClosed&) {
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::atexit(lateExit);
    ofxAsync::setWorkers(3);
    const char* const state = argv[1];
    if (std::strcmp(state, "cancelled") == 0) {
        for (int i = 0; i < 4; ++i) ofxAsync::run(uses);
        ofxAsync::stopAll(false);
    } else if (std::strcmp(state, "empty_tasks") == 0) {
        for (int i = 0; i < 20; ++i) ofxAsync::run([] {});
        ofxAsync::waitForAll();
    } else if (std::strcmp(state, "nested_tasks") == 0) {
        for (int i = 0; i < 10; ++i)
            ofxAsync::run([] {
                try {
                    for (int k = 0; k < 3; ++k) ofxAsync::run(uses);
                } catch (const ofxAsync::PoolClosed&) {
                }
            });
        std::this_thread::yield();
    } else if (std::strcmp(state, "active") == 0) {
        for (int i = 0; i < 4; ++i) ofxAsync::submit(uses).onSuccess([] { std::_Exit(6); }).onCancel([] { std::_Exit(7); });
        while (running == 0) std::this_thread::yield();
    } else if (std::strcmp(state, "exit_by_callback") == 0) {
        ofxAsync::submit([] {}).onSuccess([] { std::exit(0); });
        for (int i = 0; i < 4; ++i) ofxAsync::run(uses);
        while (true) standin::frame();
    } else {
        return 2;
    }
    return 0;
}
