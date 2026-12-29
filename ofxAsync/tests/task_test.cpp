// Results, errors, states, order and cancellation, seen through handles.
#include "support.h"

using namespace background;
using namespace testing_support;

namespace {

int seven() { return 7; }
int wantsToken(Token token) { return token.stopRequested() ? 1 : 2; }

struct Object {
    int number = 5;
    int get() const { return number; }
};

// Callable once, and cannot be copied.
struct OnlyOnce {
    std::unique_ptr<int> value;
    std::unique_ptr<int> operator()() && { return std::move(value); }
};

TEST(Results, OfAllKindsOfFunctions) {
    Pool pool(2);
    EXPECT_EQ(pool.submit([] { return 42; }).get(), 42);
    EXPECT_EQ(pool.submit([](Token) { return std::string("text"); }).get(), "text");
    EXPECT_EQ(pool.submit([](const Token& token) { return token.stopRequested(); }).get(), false);
    EXPECT_EQ(pool.submit(seven).get(), 7);
    EXPECT_EQ(pool.submit(&wantsToken).get(), 2);
    EXPECT_EQ(pool.submit(std::function<int()>(seven)).get(), 7);
    EXPECT_EQ(pool.submit(std::bind(&Object::get, Object{})).get(), 5);
    EXPECT_EQ(*pool.submit(OnlyOnce{std::make_unique<int>(3)}).get(), 3);
    EXPECT_EQ(*pool.submit([p = std::make_unique<int>(4)]() mutable { return std::move(p); }).get(), 4);
    int changed = 0;
    pool.submit([&changed] { changed = 1; }).get();
    EXPECT_EQ(changed, 1);
}

TEST(Results, ReferencesAreCopied) {
    Pool pool(1);
    std::string text = "before";
    auto handle = pool.submit([&text]() -> const std::string& { return text; });
    static_assert(std::is_same_v<decltype(handle), Handle<std::string>>);
    handle.wait();
    text = "after";
    EXPECT_EQ(handle.get(), "before");
}

TEST(Results, CanBeTakenOnce) {
    Pool pool(1);
    const auto value = pool.submit([] { return 1; }, "sum");
    const auto copy = value;
    EXPECT_EQ(value.get(), 1);
    const char* const message = "the result of task 'sum' was already requested, by get() or by a callback";
    EXPECT_EQ(messageOfThrown<AlreadyRequested>([&] { copy.get(); }), message);
    EXPECT_EQ(messageOfThrown<AlreadyRequested>([&] { copy.onSuccess([](int) {}); }), message);
    const auto nothing = pool.submit([] {});
    nothing.get();
    EXPECT_THROW(nothing.get(), AlreadyRequested);
    // The request counts, not the outcome.
    const auto failing = pool.submit([] { throw std::runtime_error("bad"); });
    EXPECT_THROW(failing.get(), std::runtime_error);
    EXPECT_THROW(failing.get(), AlreadyRequested);
}

TEST(Results, GoToACallbackOrToTheCaller) {
    Pool pool(1);
    Gate gate;
    const auto handle = pool.submit([&] {
        gate.wait();
        return 1;
    });
    handle.onSuccess([](int) {});
    EXPECT_THROW(handle.get(), AlreadyRequested);  // without waiting for the gate
    EXPECT_THROW(handle.onSuccess([](int) {}), AlreadyRequested);
    handle.onFailure([](std::exception_ptr) {});
    EXPECT_THROW(handle.onFailure([](std::exception_ptr) {}), AlreadyRequested);
    handle.onCancel([] {});
    EXPECT_THROW(handle.onCancel([] {}), AlreadyRequested);
    gate.open();
}

TEST(Errors, KeepTypeAndMessage) {
    Pool pool(1);
    const auto failing = pool.submit([]() -> int { throw std::out_of_range("index 7"); });
    EXPECT_EQ(messageOfThrown<std::out_of_range>([&] { failing.get(); }), "index 7");
    EXPECT_EQ(failing.state(), State::failed);
    const auto strange = pool.submit([] { throw 5; });
    EXPECT_THROW(strange.get(), int);
}

TEST(Errors, FromTheValueItself) {
    struct Difficult {
        Difficult() = default;
        Difficult(Difficult&&) { throw std::runtime_error("cannot be moved"); }
    };
    Pool pool(1);
    const auto task = pool.submit([] { return Difficult(); });
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { task.get(); }), "cannot be moved");
    EXPECT_EQ(task.state(), State::failed);
}

TEST(Errors, FromTheValueLeaveNothingBehind) {
    // The first move brings the value into the task, the second one out of it.
    struct MovesOnce {
        explicit MovesOnce(std::shared_ptr<Tracked::Record> record) : tracked(std::move(record)) {}
        MovesOnce(MovesOnce&& other) : tracked(other.tracked), moves(other.moves + 1) {
            if (moves == 2) throw std::runtime_error("cannot be moved twice");
        }
        Tracked tracked;
        int moves = 0;
    };
    Pool pool(1);
    const auto record = std::make_shared<Tracked::Record>();
    const auto taken = pool.submit([record] { return MovesOnce(record); });
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { taken.get(); }), "cannot be moved twice");
    EXPECT_EQ(taken.state(), State::succeeded);
    EXPECT_EQ(record->living, 0);
    const auto forCallback = pool.submit([record] { return MovesOnce(record); });
    forCallback.onSuccess([](const MovesOnce&) { ADD_FAILURE() << "there is no value"; });
    forCallback.wait();
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { pool.dispatch(); }), "cannot be moved twice");
    EXPECT_EQ(record->living, 0);
}

TEST(Errors, MessagesOfExceptions) {
    EXPECT_EQ(messageOf(std::make_exception_ptr(std::runtime_error("text"))), "text");
    EXPECT_EQ(messageOf(std::make_exception_ptr(5)), "an exception of an unknown type");
    EXPECT_EQ(messageOf(nullptr), "no error");
}

TEST(Submitting, RefusesEmptyFunctions) {
    Pool pool(1);
    EXPECT_EQ(messageOfThrown<std::invalid_argument>([&] { pool.submit(std::function<void()>()); }),
              "the task is an empty function object");
    EXPECT_THROW(pool.submit(std::function<int(Token)>()), std::invalid_argument);
    int (*const pointer)() = nullptr;
    EXPECT_THROW(pool.submit(pointer), std::invalid_argument);
    const auto handle = pool.submit([] { return 1; });
    EXPECT_EQ(handle.number(), 1u) << "a refused task has no number";
    EXPECT_EQ(messageOfThrown<std::invalid_argument>([&] { handle.onSuccess(std::function<void(int)>()); }),
              "the callback is an empty function object");
    EXPECT_EQ(handle.get(), 1) << "a refused callback has no claim to the result";
}

TEST(Submitting, FunctionsThatOnlyLookAsIfTheyCouldBeEmpty) {
    struct Text {
        Text(const char* givenText) : text(givenText) {}
        std::string operator()() const { return text; }
        std::string text;
    };
    Pool pool(1);
    EXPECT_EQ(pool.submit(Text("abc")).get(), "abc");
    int (*const pointer)() = seven;
    EXPECT_EQ(pool.submit(pointer).get(), 7);
}

TEST(Submitting, FromInsideATask) {
    Pool pool(1);
    const auto outer = pool.submit([&pool] { return pool.submit([] { return 5; }); });
    EXPECT_EQ(outer.get().get(), 5);
}

TEST(Submitting, DoesNotWaitForAWorker) {
    Pool pool(1);
    Gate gate;
    const auto first = pool.submit([&] { gate.wait(); });
    std::vector<Handle<int>> handles;
    for (int i = 0; i < 1000; ++i) handles.push_back(pool.submit([i] { return i; }));
    EXPECT_FALSE(first.isFinished());
    EXPECT_EQ(handles.back().state(), State::waiting);
    gate.open();
    for (int i = 0; i < 1000; ++i) EXPECT_EQ(handles[i].get(), i);
}

TEST(Submitting, TasksStartInOrder) {
    Pool pool(1);
    Gate gate;
    std::vector<int> order;
    pool.submit([&] { gate.wait(); });
    for (int i = 0; i < 100; ++i) pool.submit([&order, i] { order.push_back(i); });
    gate.open();
    pool.waitForAll();
    ASSERT_EQ(order.size(), 100u);
    for (int i = 0; i < 100; ++i) EXPECT_EQ(order[i], i);
}

TEST(Handles, KnowNameAndNumber) {
    Pool pool(1);
    const auto first = pool.submit([] {}, "loading");
    const auto second = pool.submit([] {});
    EXPECT_EQ(first.name(), "loading");
    EXPECT_EQ(first.number(), 1u);
    EXPECT_EQ(second.name(), "");
    EXPECT_EQ(second.number(), 2u);
}

TEST(Handles, CanBeEmpty) {
    Handle<int> handle;
    EXPECT_FALSE(handle);
    EXPECT_EQ(messageOfThrown<std::logic_error>([&] { handle.get(); }), "this handle does not belong to a task");
    EXPECT_THROW(handle.state(), std::logic_error);
    EXPECT_THROW(handle.isFinished(), std::logic_error);
    EXPECT_THROW(handle.wait(), std::logic_error);
    EXPECT_THROW(handle.waitFor(1s), std::logic_error);
    EXPECT_THROW(handle.cancel(), std::logic_error);
    EXPECT_THROW(handle.cancelAndWait(), std::logic_error);
    EXPECT_THROW(handle.name(), std::logic_error);
    EXPECT_THROW(handle.number(), std::logic_error);
    EXPECT_THROW(handle.isCurrentTask(), std::logic_error);
    EXPECT_THROW(handle.onSuccess([](int) {}), std::logic_error);
    EXPECT_THROW(handle.onFailure([](std::exception_ptr) {}), std::logic_error);
    EXPECT_THROW(handle.onCancel([] {}), std::logic_error);
    Pool pool(1);
    handle = pool.submit([] { return 1; });
    EXPECT_TRUE(handle);
    EXPECT_EQ(handle.get(), 1);
}

TEST(States, OfAnUndisturbedTask) {
    Pool pool(1);
    Gate started, mayEnd, blocker;
    const auto first = pool.submit([&] { blocker.wait(); });
    const auto task = pool.submit([&] {
        started.open();
        mayEnd.wait();
    });
    EXPECT_EQ(task.state(), State::waiting);
    EXPECT_FALSE(task.isFinished());
    blocker.open();
    started.wait();
    EXPECT_EQ(task.state(), State::running);
    EXPECT_FALSE(task.isFinished());
    mayEnd.open();
    task.wait();
    EXPECT_EQ(task.state(), State::succeeded);
    EXPECT_TRUE(task.isFinished());
}

TEST(States, HaveNames) {
    EXPECT_STREQ(toString(State::waiting), "waiting");
    EXPECT_STREQ(toString(State::running), "running");
    EXPECT_STREQ(toString(State::succeeded), "succeeded");
    EXPECT_STREQ(toString(State::failed), "failed");
    EXPECT_STREQ(toString(State::cancelled), "cancelled");
}

TEST(States, FunctionIsDestroyedBeforeTheEnd) {
    Pool pool(2);
    const auto record = std::make_shared<Tracked::Record>();
    for (int round = 0; round < 200; ++round) {
        const auto good = pool.submit([tracked = Tracked(record)] {});
        const auto bad = pool.submit([tracked = Tracked(record)] { throw std::runtime_error("bad"); });
        const auto stopped = pool.submit([tracked = Tracked(record)] {});
        stopped.cancel();
        good.wait();
        bad.wait();
        stopped.wait();
        ASSERT_EQ(record->living, 0) << "in round " << round;
        EXPECT_THROW(bad.get(), std::runtime_error);
    }
}

// Destroys itself only when it is allowed to.
class Slow {
public:
    Slow(Gate& gate, std::atomic<bool>& destroyed) : gate_(&gate), destroyed_(&destroyed) {}
    Slow(Slow&& other) noexcept : gate_(std::exchange(other.gate_, nullptr)), destroyed_(other.destroyed_) {}
    ~Slow() {
        if (!gate_) return;
        gate_->wait();
        *destroyed_ = true;
    }

private:
    Gate* gate_;
    std::atomic<bool>* destroyed_;
};

TEST(Values, NobodyCanAskForAreDestroyedBeforeTheEnd) {
    Pool pool(1);
    Gate handleIsGone, mayBeDestroyed;
    std::atomic<bool> destroyed{false};
    pool.submit([&] {
        handleIsGone.wait();
        return Slow(mayBeDestroyed, destroyed);
    });
    handleIsGone.open();
    EXPECT_FALSE(pool.waitForAllFor(20ms));
    EXPECT_TRUE(pool.find(1));
    EXPECT_FALSE(destroyed);
    mayBeDestroyed.open();
    pool.waitForAll();
    EXPECT_TRUE(destroyed);
}

TEST(Values, AreDestroyedWithTheLastHandle) {
    Pool pool(2);
    const auto record = std::make_shared<Tracked::Record>();
    for (int round = 0; round < 5000; ++round) {
        auto handle = pool.submit([record] { return Tracked(record); });
        AnyHandle other;
        if (round % 3 == 1) other = handle;
        if (round % 3 == 2) other = pool.find(handle.number());  // nothing if the task has already finished
        while (!handle.isFinished()) {}
        handle = {};
        ASSERT_EQ(record->living, other ? 1 : 0) << "in round " << round;
        other = {};
        ASSERT_EQ(record->living, 0) << "in round " << round;
        ASSERT_EQ(record->destroyedBy.load(), std::this_thread::get_id());
    }
}

TEST(Values, DoNotOutliveAScope) {
    Pool pool(2);
    for (int round = 0; round < 5000; ++round) {
        const auto record = std::make_shared<Tracked::Record>();
        {
            const ScopedTask scope = pool.submit([&record] { return Tracked(record); });
            if (round % 2) while (!scope.handle().isFinished()) {}
        }
        ASSERT_EQ(record->living, 0) << "in round " << round;
    }
}

TEST(Values, DestroyedByAWorkerArePartOfTheTask) {
    struct Curious {
        Curious(Pool& p, std::string& l) : pool(&p), log(&l) {}
        Curious(Curious&& other) noexcept : pool(std::exchange(other.pool, nullptr)), log(other.log) {}
        ~Curious() {
            if (pool) *log += messageOfThrown<WaitInsideTask>([&] { pool->waitForAll(); });
        }
        Pool* pool;
        std::string* log;
    };
    Pool pool(1);
    Gate gate;
    std::string log;
    pool.submit([&] {
        gate.wait();
        return Curious(pool, log);
    });
    const auto later = pool.submit([] {});  // the worker would wait for ever for this one
    gate.open();
    later.wait();
    EXPECT_EQ(log, "a task cannot wait for all tasks of its own pool, nor shut it down: it is one of them");
}

TEST(States, WritesOfTheTaskAreVisible) {
    Pool pool(2);
    for (int round = 0; round < 200; ++round) {
        int plain = 0;  // a data race for the thread sanitizer if the end of a task did not synchronize
        const auto task = pool.submit([&plain] { plain = 1; });
        while (!task.isFinished()) std::this_thread::yield();
        ASSERT_EQ(plain, 1);
    }
}

TEST(Waiting, WithATime) {
    Pool pool(1);
    Gate gate;
    const auto task = pool.submit([&] { gate.wait(); });
    EXPECT_FALSE(task.waitFor(0s));
    EXPECT_FALSE(task.waitFor(-5s));
    EXPECT_FALSE(task.waitFor(1ms));
    EXPECT_FALSE(task.waitFor(std::chrono::duration<double>(0.001)));
    EXPECT_FALSE(task.waitFor(std::chrono::duration<double>(std::numeric_limits<double>::quiet_NaN())));
    EXPECT_FALSE(pool.waitForAllFor(1ms));
    gate.open();
    // Times that are longer than the range of the clock.
    EXPECT_TRUE(task.waitFor(std::chrono::hours::max()));
    EXPECT_TRUE(task.waitFor(std::chrono::nanoseconds::max()));
    EXPECT_TRUE(task.waitFor(std::chrono::duration<double>(std::numeric_limits<double>::infinity())));
    EXPECT_TRUE(task.waitFor(0s)) << "a finished task needs no time";
    EXPECT_TRUE(pool.waitForAllFor(std::chrono::hours::max()));
}

TEST(Waiting, LongTimesReallyWait) {
    Pool pool(1);
    for (int round = 0; round < 20; ++round) {
        Gate gate;
        const auto task = pool.submit([&] { gate.wait(); });
        std::thread helper([&] { gate.open(); });
        EXPECT_TRUE(task.waitFor(std::chrono::hours::max()));
        helper.join();
    }
}

TEST(Waiting, ForAllDoesNotIncludeLaterTasks) {
    std::atomic<bool> goOn{true};
    std::function<void()> link;
    Pool pool(1);
    // Every task submits the next one before it ends, so there is no moment without an unfinished task.
    link = [&] {
        if (goOn) pool.submit(link);
    };
    pool.submit(link);
    for (int i = 0; i < 100; ++i) pool.waitForAll();
    EXPECT_TRUE(pool.waitForAllFor(patience));
    goOn = false;
}

TEST(Waiting, InsideATaskIsRefused) {
    Pool pool(2);
    Gate gate;
    const auto other = pool.submit([&] { gate.wait(); }, "other");
    const auto finished = pool.submit([] {});
    finished.wait();
    Handle<std::string> self;
    Gate selfIsSet;
    self = pool.submit([&] {
        selfIsSet.wait();
        std::string all;
        const auto note = [&](auto&& function) { all += messageOfThrown<WaitInsideTask>(function) + "\n"; };
        note([&] { other.wait(); });
        note([&] { other.waitFor(0s); });
        note([&] { other.get(); });
        note([&] { other.cancelAndWait(); });
        note([&] { self.wait(); });
        note([&] { pool.waitForAll(); });
        note([&] { pool.waitForAllFor(1s); });
        note([&] { pool.cancelAllAndWait(); });
        note([&] { pool.shutdown(); });
        note([&] { pool.shutdownFor(Shutdown::finish, 1s); });
        note([&] { pool.close(); });
        finished.wait();  // nothing to wait for
        return all;
    });
    selfIsSet.open();
    const std::string oneOther = "a task cannot wait for task 'other' of the same pool: it occupies a worker, and if all "
                                 "workers waited, nobody would do the work\n";
    const std::string allOthers =
        "a task cannot wait for all tasks of its own pool, nor shut it down: it is one of them\n";
    std::string expected = oneOther + oneOther + oneOther + oneOther;
    expected += "a task cannot wait for itself: it occupies a worker, and if all workers waited, nobody would do the work\n";
    for (int i = 0; i < 6; ++i) expected += allOthers;
    EXPECT_EQ(self.get(), expected);
    EXPECT_EQ(other.state(), State::running) << "a refused call must not cancel anything";
    gate.open();
    other.get();  // the refused get() has not used up the result
    EXPECT_EQ(other.state(), State::succeeded);
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1) << "a refused shutdown must not close the pool";
}

TEST(Waiting, InsideATaskOfAnotherPoolIsPossible) {
    Pool outer(1), inner(1);
    const auto task = outer.submit([&] { return inner.submit([] { return 3; }).get(); });
    EXPECT_EQ(task.get(), 3);
}

TEST(Cancelling, BeforeTheStart) {
    Pool pool(1);
    Gate gate;
    pool.submit([&] { gate.wait(); });
    bool hasRun = false;
    const auto task = pool.submit([&] { hasRun = true; }, "never");
    EXPECT_TRUE(task.cancel());
    EXPECT_EQ(task.state(), State::cancelled) << "without waiting for a worker";
    EXPECT_FALSE(task.cancel());
    gate.open();
    pool.waitForAll();
    EXPECT_FALSE(hasRun);
    EXPECT_EQ(messageOfThrown<Cancelled>([&] { task.get(); }), "the task 'never' was cancelled");
}

TEST(Cancelling, DuringTheRun) {
    Pool pool(1);
    Gate started;
    const auto task = pool.submit([&](Token token) {
        started.open();
        while (true) token.throwIfStopRequested();
    });
    started.wait();
    EXPECT_TRUE(task.cancel());
    EXPECT_THROW(task.get(), Cancelled);
    EXPECT_EQ(task.state(), State::cancelled);
}

TEST(Cancelling, IsUnfinishedUntilTheFunctionHasReturned) {
    Pool pool(1);
    Gate started, mayEnd;
    bool hasReturned = false;
    const auto task = pool.submit([&] {
        started.open();
        mayEnd.wait();
        hasReturned = true;
    });
    started.wait();
    EXPECT_TRUE(task.cancel());
    EXPECT_EQ(task.state(), State::running);
    EXPECT_FALSE(task.waitFor(5ms));
    EXPECT_TRUE(task.cancel()) << "a second request is still in time";
    mayEnd.open();
    task.wait();
    EXPECT_TRUE(hasReturned);
    EXPECT_EQ(task.state(), State::cancelled);
    EXPECT_FALSE(task.cancel());
}

TEST(Cancelling, DropsTheValue) {
    Pool pool(1);
    Gate started, mayEnd;
    const auto record = std::make_shared<Tracked::Record>();
    const auto task = pool.submit([&] {
        started.open();
        mayEnd.wait();
        return Tracked(record);
    });
    started.wait();
    task.cancel();
    mayEnd.open();
    task.wait();
    EXPECT_EQ(task.state(), State::cancelled);
    EXPECT_EQ(record->living, 0) << "the handle must not keep the value";
}

TEST(Cancelling, DoesNotHideOtherErrors) {
    Pool pool(1);
    Gate started, mayEnd;
    const auto task = pool.submit([&] {
        started.open();
        mayEnd.wait();
        throw std::runtime_error("disk full");
    });
    started.wait();
    EXPECT_TRUE(task.cancel());
    mayEnd.open();
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { task.get(); }), "disk full");
    EXPECT_EQ(task.state(), State::failed);
}

TEST(Cancelling, AfterTheEnd) {
    Pool pool(1);
    const auto task = pool.submit([] { return 1; });
    task.wait();
    EXPECT_FALSE(task.cancel());
    EXPECT_FALSE(task.cancel());
    EXPECT_EQ(task.state(), State::succeeded);
    EXPECT_EQ(task.get(), 1);
}

TEST(Cancelling, ByTheTaskItself) {
    Pool pool(1);
    const auto throwing = pool.submit([] { throw Cancelled(); });
    EXPECT_THROW(throwing.get(), Cancelled);
    EXPECT_EQ(throwing.state(), State::cancelled);

    Handle<int> task;
    Gate isSet;
    bool inTime = false, isCurrent = false;
    task = pool.submit([&](Token token) {
        isSet.wait();
        isCurrent = task.isCurrentTask();
        inTime = task.cancel();
        return token.stopRequested() ? 1 : 0;
    });
    EXPECT_FALSE(task.isCurrentTask());
    isSet.open();
    EXPECT_THROW(task.get(), Cancelled);
    EXPECT_TRUE(inTime);
    EXPECT_TRUE(isCurrent);
}

TEST(Cancelling, All) {
    Pool pool(2);
    Gate started[2];
    std::vector<AnyHandle> tasks;
    for (Gate& gate : started)
        tasks.push_back(pool.submit([&gate](Token token) {
            gate.open();
            token.sleepFor(patience);
        }));
    for (int i = 0; i < 10; ++i) tasks.push_back(pool.submit([] { ADD_FAILURE() << "was cancelled and started"; }));
    for (Gate& gate : started) gate.wait();
    EXPECT_EQ(pool.cancelAll(), 12u);
    for (std::size_t i = 2; i < tasks.size(); ++i) EXPECT_EQ(tasks[i].state(), State::cancelled);
    pool.waitForAll();
    EXPECT_EQ(pool.cancelAll(), 0u);
    for (const AnyHandle& task : tasks) EXPECT_EQ(task.state(), State::cancelled);
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1) << "the pool can still be used";
}

TEST(Cancelling, AllAndWaitDoesNotWaitForLaterTasks) {
    // Submits another task when it is destroyed, which is in the middle of cancelAllAndWait().
    struct Submitting {
        Submitting(Pool& p, AnyHandle& l) : pool(&p), later(&l) {}
        Submitting(Submitting&& other) noexcept : pool(std::exchange(other.pool, nullptr)), later(other.later) {}
        ~Submitting() {
            if (pool) *later = pool->submit([](Token token) { token.sleepFor(patience / 10); });
        }
        Pool* pool;
        AnyHandle* later;
    };
    Pool pool(1);
    AnyHandle later;
    pool.submit([](Token token) { token.sleepFor(patience); });
    pool.submit([submitting = Submitting(pool, later)] {});
    pool.cancelAllAndWait();
    ASSERT_TRUE(later);
    EXPECT_FALSE(later.isFinished());
    EXPECT_TRUE(later.cancel());
}

TEST(Cancelling, ByAHandleThatBelongsToTheTask) {
    // The function has the only pointer to its own handle, so the request destroys the handle that makes it.
    struct Owner {
        AnyHandle handle;
    };
    Pool pool(1);
    for (const bool andWait : {false, true}) {
        Gate gate;
        pool.submit([&] { gate.wait(); });
        auto owner = std::make_shared<Owner>();
        owner->handle = pool.submit([owner] { ADD_FAILURE() << "was started"; });
        const AnyHandle& handle = owner->handle;
        const std::weak_ptr<Owner> observer = owner;
        owner.reset();
        if (andWait) handle.cancelAndWait();
        else EXPECT_TRUE(handle.cancel());
        EXPECT_TRUE(observer.expired());
        gate.open();
        pool.waitForAll();
    }
}

TEST(Cancelling, DroppedHandlesDoNot) {
    Pool pool(1);
    Gate gate;
    std::atomic<bool> hasRun{false};
    pool.submit([&] { gate.wait(); });
    pool.submit([&](Token token) { hasRun = !token.stopRequested(); });
    gate.open();
    pool.waitForAll();
    EXPECT_TRUE(hasRun);
}

TEST(Tokens, SleepEndsEarly) {
    Pool pool(1);
    Gate started;
    const auto begin = std::chrono::steady_clock::now();
    const auto task = pool.submit([&](Token token) {
        started.open();
        EXPECT_FALSE(token.sleepFor(patience));
        EXPECT_FALSE(token.sleepFor(std::chrono::hours::max())) << "at once, when the request is already there";
        EXPECT_FALSE(token.sleepFor(0s));
    });
    started.wait();
    task.cancelAndWait();
    EXPECT_LT(std::chrono::steady_clock::now() - begin, patience);
}

TEST(Tokens, SleepCanLastTheWholeTime) {
    const auto begin = std::chrono::steady_clock::now();
    EXPECT_TRUE(Token().sleepFor(20ms));
    EXPECT_GE(std::chrono::steady_clock::now() - begin, 20ms);
    Pool pool(1);
    EXPECT_TRUE(pool.submit([](Token token) { return token.sleepFor(1ms) && token.sleepFor(0s) && token.sleepFor(-1h); }).get());
}

TEST(Tokens, WithoutATaskNeverStop) {
    const Token token;
    EXPECT_FALSE(token.stopRequested());
    token.throwIfStopRequested();
}

TEST(Scopes, CancelAndWait) {
    Pool pool(1);
    Gate started;
    std::atomic<bool> hasReturned{false};
    {
        const ScopedTask scope = pool.submit([&](Token token) {
            started.open();
            token.sleepFor(patience);
            hasReturned = true;
        });
        EXPECT_TRUE(scope.handle());
        started.wait();
    }
    EXPECT_TRUE(hasReturned);
}

TEST(Scopes, CanBeMovedAndReplaced) {
    Pool pool(2);
    const auto endless = [](Token token) { token.sleepFor(patience); };
    const auto first = pool.submit(endless);
    const auto second = pool.submit(endless);
    ScopedTask scope;
    EXPECT_FALSE(scope.handle());
    scope = first;
    scope = second;
    EXPECT_EQ(first.state(), State::cancelled);
    EXPECT_FALSE(second.isFinished());
    {
        ScopedTask other = std::move(scope);
        EXPECT_FALSE(second.isFinished());
        ScopedTask& same = other;
        other = std::move(same);
        EXPECT_FALSE(second.isFinished());
    }
    EXPECT_EQ(second.state(), State::cancelled);
}

}  // namespace
