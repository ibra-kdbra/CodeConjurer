// Callbacks and the error handler: where, when, in which order and how often they run.
#include "support.h"

using namespace background;
using namespace testing_support;

namespace {

TEST(Callbacks, GetTheResult) {
    Pool pool(1);
    std::string log;
    pool.submit([] { return 5; }).onSuccess([&](int value) { log += "value " + std::to_string(value) + ";"; });
    pool.submit([] { return std::make_unique<int>(6); })
        .onSuccess([&](std::unique_ptr<int> value) { log += "pointer " + std::to_string(*value) + ";"; });
    pool.submit([] {}).onSuccess([&] { log += "nothing;"; });
    pool.submit([] { return std::string("abc"); }).onSuccess([&](const std::string& value) { log += value + ";"; });
    pool.submit([] { return std::string("def"); }).onSuccess([&](std::string& value) { log += value + ";"; });
    pool.submit([] { return 7; }).onSuccess([&, owned = std::make_unique<int>(1)](int value) {
        log += std::to_string(value + *owned) + ";";
    });
    pool.waitForAll();
    EXPECT_EQ(log, "") << "only dispatch() runs callbacks";
    EXPECT_EQ(pool.dispatch(), 6u);
    EXPECT_EQ(log, "value 5;pointer 6;nothing;abc;def;8;");
    EXPECT_EQ(pool.dispatch(), 0u);
}

TEST(Callbacks, ExactlyOneRuns) {
    Pool pool(1);
    Gate gate;
    std::string log;
    const auto watch = [&](const auto& handle) {
        handle.onSuccess([&] { log += "success;"; })
            .onFailure([&](std::exception_ptr error) { log += "failure " + messageOf(error) + ";"; })
            .onCancel([&] { log += "cancelled;"; });
    };
    pool.setErrorHandler([&](const std::string&, std::exception_ptr) { log += "handler;"; });
    pool.submit([&] { gate.wait(); });
    watch(pool.submit([] {}));
    watch(pool.submit([] { throw std::runtime_error("bad"); }));
    watch(pool.submit([] { throw Cancelled(); }));
    const auto unstarted = pool.submit([] {});
    watch(unstarted);
    unstarted.cancel();
    gate.open();
    pool.waitForAll();
    EXPECT_EQ(pool.dispatch(), 4u);
    EXPECT_EQ(log, "cancelled;success;failure bad;cancelled;") << "in the order in which the tasks finished";
    EXPECT_EQ(pool.dispatch(), 0u);
}

TEST(Callbacks, FailureKeepsTheType) {
    Pool pool(1);
    bool isRight = false;
    const auto task = pool.submit([] { throw std::out_of_range("index 7"); }).onFailure([&](std::exception_ptr error) {
        isRight = messageOfThrown<std::out_of_range>([&] { std::rethrow_exception(error); }) == "index 7";
    });
    task.wait();
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_TRUE(isRight);
    // The handle can tell it, too: only a value goes to a single place.
    EXPECT_THROW(task.get(), std::out_of_range);
}

TEST(Callbacks, RunInTheOrderOfTheEnds) {
    Pool pool(2);
    Gate gate;
    std::string log;
    const auto slow = pool.submit([&] { gate.wait(); });
    const auto quick = pool.submit([] {});
    quick.wait();
    gate.open();
    slow.wait();
    // Also if they are added late and in another order.
    slow.onSuccess([&] { log += "slow;"; });
    quick.onSuccess([&] { log += "quick;"; });
    EXPECT_EQ(pool.dispatch(), 2u);
    EXPECT_EQ(log, "quick;slow;");
}

TEST(Callbacks, AddedLateRunInTheNextDispatch) {
    Pool pool(1);
    const auto task = pool.submit([] { return 1; });
    task.wait();
    EXPECT_EQ(pool.dispatch(), 0u);
    int value = 0;
    task.onSuccess([&](int result) { value = result; });
    EXPECT_EQ(value, 0) << "not inside the call that adds it";
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_EQ(value, 1);
}

TEST(Callbacks, LimitByNumber) {
    Pool pool(1);
    std::string log;
    for (int i = 0; i < 5; ++i) pool.submit([] {}).onSuccess([&log, i] { log += std::to_string(i); });
    pool.waitForAll();
    EXPECT_EQ(pool.dispatch(2), 2u);
    EXPECT_EQ(log, "01");
    EXPECT_EQ(pool.dispatch(0), 1u) << "at least one";
    EXPECT_EQ(log, "012");
    EXPECT_EQ(pool.dispatch(100), 2u);
    EXPECT_EQ(log, "01234");
    EXPECT_EQ(pool.dispatch(0), 0u);
}

TEST(Callbacks, LimitByTime) {
    Pool pool(1);
    int count = 0;
    for (int i = 0; i < 5; ++i) pool.submit([] {}).onSuccess([&count] { ++count; });
    pool.waitForAll();
    EXPECT_EQ(pool.dispatch(0s), 1u) << "at least one";
    EXPECT_EQ(pool.dispatch(-1s), 1u);
    EXPECT_EQ(pool.dispatch(std::chrono::hours::max()), 3u);
    EXPECT_EQ(count, 5);
}

TEST(Callbacks, AddedByCallbacksWaitForTheNextDispatch) {
    Pool pool(1);
    int count = 0;
    std::function<void()> next = [&] {
        ++count;
        const auto task = pool.submit([] {}).onSuccess(next);
        task.wait();  // it is finished within this dispatch
    };
    pool.submit([] {}).onSuccess(next);
    pool.waitForAll();
    for (int frame = 1; frame <= 3; ++frame) {
        EXPECT_EQ(pool.dispatch(), 1u);
        EXPECT_EQ(count, frame);
    }
}

TEST(Callbacks, AddedToATaskThatIsDueWaitForTheNextDispatch) {
    Pool pool(1);
    std::string log;
    pool.setErrorHandler([&](const std::string& task, std::exception_ptr) { log += "handler for " + task + ";"; });
    const auto first = pool.submit([] {});
    const auto second = pool.submit([] { throw std::runtime_error("bad"); });
    first.onSuccess([&] {
        log += "first;";
        second.onFailure([&](std::exception_ptr) { log += "second;"; });
    });
    pool.waitForAll();
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_EQ(log, "first;");
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_EQ(log, "first;second;");
}

TEST(Callbacks, ExceptionsLeaveDispatch) {
    Pool pool(1);
    std::string log;
    pool.submit([] {}).onSuccess([&] { log += "a"; });
    pool.submit([] {}).onSuccess([&] {
        log += "b";
        throw std::runtime_error("from the callback");
    });
    pool.submit([] {}).onSuccess([&] { log += "c"; });
    pool.waitForAll();
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { pool.dispatch(); }), "from the callback");
    EXPECT_EQ(log, "ab");
    EXPECT_EQ(pool.dispatch(), 1u) << "the failed one counts as done, the other one was still waiting";
    EXPECT_EQ(log, "abc");
}

TEST(Callbacks, CanUseThePool) {
    Pool pool(2);
    std::string log;
    const auto blocked = pool.submit([](Token token) { token.sleepFor(patience); });
    blocked.onCancel([&] { log += "cancelled;"; });
    pool.submit([] { return 2; }).onSuccess([&](int value) {
        blocked.cancel();
        blocked.wait();
        log += std::to_string(pool.submit([value] { return value + 1; }).get()) + ";";
        pool.waitForAll();
    });
    while (pool.dispatch() == 0) std::this_thread::yield();
    EXPECT_EQ(log, "3;");
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_EQ(log, "3;cancelled;");
}

TEST(Callbacks, BelongToOneThread) {
    Pool pool(1);
    EXPECT_EQ(pool.dispatch(), 0u);
    bool hasRun = false;
    pool.submit([] {}).onSuccess([&] { hasRun = true; });
    pool.waitForAll();
    EXPECT_EQ(messageOfThrown<WrongDispatch>([&] { inOtherThread([&] { pool.dispatch(); }); }),
              "only the thread that has called dispatch() first can do it");
    EXPECT_FALSE(hasRun);
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_TRUE(hasRun);
}

TEST(Callbacks, CannotDispatch) {
    Pool pool(1);
    std::string message;
    pool.submit([] {}).onSuccess([&] { message = messageOfThrown<WrongDispatch>([&] { pool.dispatch(); }); });
    pool.waitForAll();
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_EQ(message, "a callback cannot call dispatch()");
    EXPECT_EQ(pool.dispatch(), 0u);
}

TEST(Callbacks, AreNotForTasks) {
    Pool pool(1);
    const auto task = pool.submit([&] { return messageOfThrown<WrongDispatch>([&] { pool.dispatch(); }); });
    EXPECT_EQ(task.get(), "a task cannot run the callbacks, they belong to another thread");
    EXPECT_EQ(pool.dispatch(), 0u) << "the task has not become the owner";
}

TEST(Callbacks, AreDestroyedByTheDispatchingThread) {
    Pool pool(2);
    const auto record = std::make_shared<Tracked::Record>();
    const auto check = [&](const char* what) {
        pool.waitForAll();
        EXPECT_GT(record->living, 0) << what;
        try {
            pool.dispatch();
        } catch (const std::runtime_error&) {
        }
        EXPECT_EQ(record->living, 0) << what;
        EXPECT_EQ(record->destroyedBy.load(), std::this_thread::get_id()) << what;
    };
    for (int round = 0; round < 50; ++round) {
        pool.submit([] {}).onSuccess([tracked = Tracked(record)] {});
        check("one that runs");
        pool.submit([] {}).onFailure([tracked = Tracked(record)](std::exception_ptr) {}).onCancel([tracked = Tracked(record)] {});
        check("two that do not run");
        pool.submit([] {}).onSuccess([tracked = Tracked(record)] { throw std::runtime_error("bad"); });
        check("one that throws");
        const auto finished = pool.submit([] {});
        finished.wait();
        finished.onCancel([tracked = Tracked(record)] {});
        check("one that is late and does not run");
        // The value was created by a worker, but the callback gets it here.
        pool.submit([record] { return Tracked(record); }).onSuccess([](const Tracked&) {});
        check("a value for a callback");
        if (HasFatalFailure() || HasNonfatalFailure()) break;
    }
}

TEST(Callbacks, LeaveNothingInHandles) {
    Pool pool(1);
    const auto record = std::make_shared<Tracked::Record>();
    const auto task = pool.submit([record] { return Tracked(record); }).onSuccess([tracked = Tracked(record)](Tracked) {});
    pool.waitForAll();
    pool.dispatch();
    EXPECT_EQ(record->living, 0);
}

TEST(ErrorHandler, GetsWhatNobodyLooksAt) {
    Pool pool(1);
    std::string log;
    std::thread::id thread;
    pool.setErrorHandler([&](const std::string& task, std::exception_ptr error) {
        log += task + ": " + messageOf(error) + ";";
        thread = std::this_thread::get_id();
    });
    pool.submit([] { throw std::out_of_range("bad"); }, "loading");
    pool.submit([] { throw std::runtime_error("worse"); });
    const auto withSuccess = pool.submit([] { throw std::runtime_error("third"); });
    withSuccess.onSuccess([] {});
    pool.waitForAll();
    EXPECT_EQ(log, "");
    EXPECT_EQ(pool.dispatch(1), 1u) << "counts like a callback";
    EXPECT_EQ(log, "task 'loading': bad;");
    EXPECT_EQ(pool.dispatch(), 2u);
    EXPECT_EQ(log, "task 'loading': bad;task 2: worse;task 3: third;");
    EXPECT_EQ(thread, std::this_thread::get_id());
    EXPECT_EQ(pool.dispatch(), 0u);
}

TEST(ErrorHandler, IsNotCalledForOtherTasks) {
    Pool pool(1);
    int calls = 0;
    pool.setErrorHandler([&](const std::string&, std::exception_ptr) { ++calls; });
    const auto taken = pool.submit([] { throw std::runtime_error("a"); });
    EXPECT_THROW(taken.get(), std::runtime_error);
    const auto takenLate = pool.submit([] { throw std::runtime_error("b"); });
    takenLate.wait();  // its error is already on the way to the handler
    EXPECT_THROW(takenLate.get(), std::runtime_error);
    pool.submit([] { throw std::runtime_error("c"); }).onFailure([](std::exception_ptr) {});
    pool.submit([] { throw Cancelled(); });
    pool.submit([] {}).cancel();
    pool.submit([] {});
    pool.waitForAll();
    EXPECT_EQ(pool.dispatch(), 1u);
    EXPECT_EQ(calls, 0);
}

TEST(ErrorHandler, ExceptionsAreNotDestroyedByWorkers) {
    struct Error : std::runtime_error {
        explicit Error(std::shared_ptr<Tracked::Record> record) : runtime_error("bad"), tracked(std::move(record)) {}
        Tracked tracked;
    };
    const auto record = std::make_shared<Tracked::Record>();
    const auto here = std::this_thread::get_id();
    Pool pool(2);
    pool.setErrorHandler([](const std::string&, std::exception_ptr) {});
    for (int round = 0; round < 500; ++round) {
        ASSERT_THROW(pool.submit([record] { throw Error(record); }).get(), Error);
        ASSERT_EQ(record->living, 0);
        ASSERT_EQ(record->destroyedBy.load(), here);
        pool.submit([record] { throw Error(record); });
        while (pool.dispatch() == 0) std::this_thread::yield();
        ASSERT_EQ(record->living, 0);
        ASSERT_EQ(record->destroyedBy.load(), here);
    }
}

TEST(ErrorHandler, ItsExceptionsLeaveDispatch) {
    Pool pool(1);
    pool.setErrorHandler([](const std::string&, std::exception_ptr error) { std::rethrow_exception(error); });
    pool.submit([] { throw std::runtime_error("one"); });
    pool.submit([] { throw std::runtime_error("two"); });
    pool.waitForAll();
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { pool.dispatch(); }), "one");
    EXPECT_EQ(messageOfThrown<std::runtime_error>([&] { pool.dispatch(); }), "two");
    EXPECT_EQ(pool.dispatch(), 0u);
}

TEST(ErrorHandler, PrintsOneLineByDefault) {
    Pool pool(1);
    pool.setErrorHandler([](const std::string&, std::exception_ptr) {});
    pool.setErrorHandler(nullptr);
    pool.submit([] { throw std::runtime_error("two\nlines"); }, "loading");
    pool.submit([] { throw 5; });
    pool.waitForAll();
    ::testing::internal::CaptureStderr();
    EXPECT_EQ(pool.dispatch(), 2u);
    EXPECT_EQ(::testing::internal::GetCapturedStderr(),
              "background: task 'loading' failed: two lines\nbackground: task 2 failed: an exception of an unknown type\n");
}

}  // namespace
