#include "ofxAsync.h"

#include <atomic>
#include <limits>

namespace ofxAsync {

namespace {

const char* const logName = "ofxAsync";

// The pool, as long as it exists. openFrameworks can send the exit event when static objects like the pool are already
// destroyed: always after std::exit(), and up to version 0.12.0 also at the end of a main() that calls ofRunMainLoop().
// Variables without a destructor can still be read then.
std::atomic<background::Pool*> existing{nullptr};
std::atomic<bool> isDestroyed{false};

struct Configuration {
    std::mutex mutex;
    background::Settings pool;
    std::chrono::microseconds timePerFrame = std::chrono::microseconds::max();
};

Configuration& configuration() {
    static Configuration instance;
    return instance;
}

void onUpdate(ofEventArgs&) { update(); }

// The last moment at which the window and its graphics context exist.
void onExit(ofEventArgs&) {
    background::Pool* const pool = existing;
    if (!pool) return;
    try {
        if (!pool->shutdownFor(background::Shutdown::cancel, std::chrono::seconds(1)))
            for (const std::string& task : pool->runningTasks())
                ofLogWarning(logName) << task << " was asked to stop, but is still running; the application waits for it";
        pool->close();
    } catch (const std::exception& error) {
        ofLogError(logName) << "at the exit of the application: " << error.what();
    }
}

struct SharedPool {
    SharedPool() : pool(configuration().pool) {
        pool.setErrorHandler([](const std::string& task, std::exception_ptr error) {
            ofLogError(logName) << task << " failed: " << messageOf(error);
        });
        ofAddListener(ofEvents().update, onUpdate);
        ofAddListener(ofEvents().exit, onExit);
        existing = &pool;
    }
    ~SharedPool() {
        // Tasks may still use the functions of the addon until the last one has returned.
        if (!pool.isInsideTask()) pool.close();
        existing = nullptr;
        isDestroyed = true;
    }

    background::Pool pool;
};

}  // namespace

namespace detail {

background::Pool& pool() {
    if (background::Pool* const pool = existing) return *pool;
    if (isDestroyed) throw background::PoolClosed("ofxAsync takes no new tasks at the end of the program");
    // Created by the first task and destroyed at the end of the program, before all static objects that are older.
    Configuration& settings = configuration();
    const std::lock_guard<std::mutex> lock(settings.mutex);
    static SharedPool shared;
    return shared.pool;
}

int idOf(const AnyHandle& task) {
    if (task.number() > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        task.cancel();
        throw std::overflow_error("ofxAsync::run() has no numbers left, use ofxAsync::submit()");
    }
    return static_cast<int>(task.number());
}

}  // namespace detail

namespace {

// The unfinished task with this number, or an empty handle.
AnyHandle find(int id) {
    background::Pool* const pool = existing;
    return pool && id > 0 ? pool->find(static_cast<std::uint64_t>(id)) : AnyHandle();
}

}  // namespace

void setWorkers(int count) {
    if (count < 1) throw std::invalid_argument("ofxAsync::setWorkers() needs at least one worker, not " + std::to_string(count));
    Configuration& settings = configuration();
    const std::lock_guard<std::mutex> lock(settings.mutex);
    if (existing) throw std::logic_error("ofxAsync::setWorkers() was called after the first task");
    settings.pool.workers = count;
}

void setTimePerFrame(std::chrono::microseconds time) {
    Configuration& settings = configuration();
    const std::lock_guard<std::mutex> lock(settings.mutex);
    settings.timePerFrame = time;
}

bool isRunning(int id) { return static_cast<bool>(find(id)); }

bool exists(int id) { return isRunning(id); }

void stop(int id, bool wait) {
    const AnyHandle task = find(id);
    if (!task) return;
    if (wait && !task.isCurrentTask()) task.cancelAndWait();
    else task.cancel();
}

void stopAll(bool wait) {
    background::Pool* const pool = existing;
    if (!pool) return;
    if (wait) pool->cancelAllAndWait();
    else pool->cancelAll();
}

void waitFor(int id) {
    if (const AnyHandle task = find(id)) task.wait();
}

void waitForAll() {
    if (background::Pool* const pool = existing) pool->waitForAll();
}

void update() {
    background::Pool* const pool = existing;
    if (!pool) return;
    std::chrono::microseconds time;
    {
        Configuration& settings = configuration();
        const std::lock_guard<std::mutex> lock(settings.mutex);
        time = settings.timePerFrame;
    }
    try {
        pool->dispatch(time);
    } catch (const background::WrongDispatch& error) {
        ofLogError(logName) << "update(): " << error.what();
    } catch (...) {
        ofLogError(logName) << "a callback failed: " << messageOf(std::current_exception());
    }
}

}  // namespace ofxAsync
