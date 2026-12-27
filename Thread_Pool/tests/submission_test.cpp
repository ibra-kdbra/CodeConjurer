#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "support.hpp"

int answer_in_second_unit(crew::Pool& pool); // second_unit.cpp

namespace {
int twice(int value) { return 2 * value; }

struct Account {
    int balance = 10;
    int add(int amount) { return balance += amount; }
};
} // namespace

TEST(Submit, ReturnsResultsOfAllKinds) {
    crew::Pool pool(2);
    EXPECT_EQ(pool.submit([] { return std::string("text"); }).get(), "text");
    EXPECT_EQ(pool.submit(twice, 21).get(), 42);
    EXPECT_EQ(pool.submit(&twice, 4).get(), 8);
    EXPECT_EQ(answer_in_second_unit(pool), 42);

    std::unique_ptr<int> moved = pool.submit([] { return std::make_unique<int>(7); }).get();
    EXPECT_EQ(*moved, 7);

    int variable = 1;
    std::future<int&> reference = pool.submit([&]() -> int& { return variable; });
    EXPECT_EQ(&reference.get(), &variable);

    bool ran = false;
    std::future<void> nothing = pool.submit([&] { ran = true; });
    nothing.get();
    EXPECT_TRUE(ran);

    // A result that can neither be copied nor moved into place later is impossible, one that can only be moved is fine.
    struct NoDefault {
        explicit NoDefault(int v) : value(v) {}
        NoDefault(NoDefault&&) = default;
        int value;
    };
    EXPECT_EQ(pool.submit([] { return NoDefault(3); }).get().value, 3);
}

TEST(Submit, PassesArgumentsLikeStdThread) {
    crew::Pool pool(1);
    int number = 1;
    // By value: the job sees the state at the time of submission.
    Hold hold(pool);
    auto by_value = pool.submit([](int n) { return n; }, number);
    auto by_reference = pool.submit([](int& n) { return ++n; }, std::ref(number));
    number = 5;
    hold.release();
    EXPECT_EQ(by_value.get(), 1);
    EXPECT_EQ(by_reference.get(), 6);
    EXPECT_EQ(number, 6);

    EXPECT_EQ(pool.submit([](std::unique_ptr<int> p) { return *p; }, std::make_unique<int>(9)).get(), 9);
    Account account;
    EXPECT_EQ(pool.submit(&Account::add, &account, 5).get(), 15);
    EXPECT_EQ(pool.submit([](const std::string& text) { return text.size(); }, "a literal").get(), 9u);
}

TEST(Submit, MoveOnlyCallables) {
    crew::Pool pool(1);
    auto number = std::make_unique<int>(3);
    EXPECT_EQ(pool.submit([n = std::move(number)] { return *n; }).get(), 3);
    std::packaged_task<int()> task([] { return 4; });
    std::future<int> result = task.get_future();
    pool.post(std::move(task));
    EXPECT_EQ(result.get(), 4);
    std::promise<int> promise;
    result = promise.get_future();
    EXPECT_TRUE(pool.try_post([p = std::move(promise)]() mutable { p.set_value(5); }));
    EXPECT_EQ(result.get(), 5);
}

TEST(Submit, CopiesNoTemporaryAndANamedCallableOnce) {
    crew::Pool pool(2);
    const auto check = [](const char* what, int copies, auto submit) {
        SCOPED_TRACE(what);
        Travels travels;
        {
            Traveller callable(travels);
            submit(callable);
        }
        EXPECT_EQ(travels.copies, copies);
        EXPECT_LE(travels.moves, 1);
    };
    check("submit, temporary", 0, [&](Traveller& c) { EXPECT_EQ(pool.submit(std::move(c)).get(), 42); });
    check("submit, named", 1, [&](Traveller& c) { EXPECT_EQ(pool.submit(c).get(), 42); });
    check("post, temporary", 0, [&](Traveller& c) { pool.post(std::move(c)), pool.wait_idle(); });
    check("post, named", 1, [&](Traveller& c) { pool.post(c), pool.wait_idle(); });
    check("try_submit, temporary", 0, [&](Traveller& c) { EXPECT_EQ(pool.try_submit(std::move(c))->get(), 42); });
    check("try_post, named", 1, [&](Traveller& c) { EXPECT_TRUE(pool.try_post(c)), pool.wait_idle(); });
    check("post_for, temporary", 0, [&](Traveller& c) {
        EXPECT_TRUE(pool.post_for(std::chrono::hours(1), std::move(c)));
        pool.wait_idle();
    });
}

TEST(Submit, ExceptionsReachTheFutureAndThePoolGoesOn) {
    crew::Pool pool(1);
    EXPECT_THROW(pool.submit([] { throw std::runtime_error("broken"); }).get(), std::runtime_error);
    EXPECT_THROW(pool.submit([]() -> int { throw 17; }).get(), int);
    EXPECT_THROW(pool.submit([]() -> int& { throw std::out_of_range("far"); }).get(), std::out_of_range);
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1);
    EXPECT_FALSE(pool.take_exception()); // the futures had them all
}

TEST(Submit, TheCallableIsGoneWhenTheResultIsThere) {
    crew::Pool pool(1);
    for (int round = 0; round < 200; ++round) {
        const auto captured = std::make_shared<int>(round);
        EXPECT_EQ(pool.submit([captured] { return *captured; }).get(), round);
        EXPECT_EQ(captured.use_count(), 1);
        EXPECT_THROW(pool.submit([captured] { throw std::runtime_error("broken"); }).get(), std::runtime_error);
        EXPECT_EQ(captured.use_count(), 1);
    }
}

TEST(Submit, EmptyCallablesAreRefusedAtOnce) {
    crew::Pool pool(1);
    const std::function<void()> no_function;
    void (*const no_pointer)() = nullptr;
    int (Account::*const no_member)(int) = nullptr;
    Account account;
    EXPECT_THROW(pool.post(no_function), crew::EmptyJob);
    EXPECT_THROW(pool.post(std::function<void()>()), crew::EmptyJob);
    EXPECT_THROW(pool.post(no_pointer), crew::EmptyJob);
    EXPECT_THROW((void)pool.submit(no_function), crew::EmptyJob);
    EXPECT_THROW((void)pool.submit(no_member, &account, 1), crew::EmptyJob);
    EXPECT_THROW((void)pool.try_post(no_function), crew::EmptyJob);
    EXPECT_THROW((void)pool.try_submit(no_pointer), crew::EmptyJob);
    EXPECT_THROW((void)pool.post_for(std::chrono::hours(1), no_function), crew::EmptyJob);
    EXPECT_THROW((void)pool.submit_for(std::chrono::hours(1), no_function), crew::EmptyJob);
    EXPECT_THROW(crew::followed_by(no_function, [](const crew::Outcome<void>&) {}), crew::EmptyJob);
    EXPECT_THROW(crew::followed_by([] {}, std::function<void(crew::Outcome<void>)>()), crew::EmptyJob);
    EXPECT_EQ(pool.queued(), 0u);
    EXPECT_EQ(pool.submit(std::function<int()>([] { return 1; })).get(), 1);
}

TEST(Submit, NothingIsLeftBehindIfTheCallableCannotBeStored) {
    struct Fragile {
        Fragile() = default;
        Fragile(const Fragile&) { throw std::runtime_error("cannot be copied today"); }
        void operator()() const {}
    };
    const Fragile fragile;
    crew::Pool pool(options(1, 1));
    // More often than the queue has places, so that a place that is not given back would be noticed.
    for (int i = 0; i < 5; ++i) {
        EXPECT_THROW(pool.post(fragile), std::runtime_error);
        EXPECT_THROW((void)pool.submit(fragile), std::runtime_error);
        EXPECT_THROW((void)pool.try_post(fragile), std::runtime_error);
        EXPECT_THROW((void)pool.submit_for(std::chrono::hours(1), fragile), std::runtime_error);
    }
    EXPECT_EQ(pool.queued(), 0u);
    EXPECT_TRUE(pool.try_post([] {}));
}

TEST(Submit, FromManyThreadsAndFromJobs) {
    crew::Pool pool(4);
    std::atomic<int> count{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 2000; ++i)
                pool.post([&] {
                    ++count;
                    pool.post([&] { ++count; });
                });
        });
    for (std::thread& thread : threads) thread.join();
    pool.wait_idle();
    EXPECT_EQ(count, 4 * 2000 * 2);
}

TEST(Post, ExceptionsGoToTheHandlerOnTheWorker) {
    std::vector<std::string> messages;
    std::thread::id thread;
    crew::Options settings = options(1);
    settings.on_exception = [&](std::exception_ptr error) {
        thread = std::this_thread::get_id();
        messages.push_back(message_of<std::exception>([&] { std::rethrow_exception(error); }));
    };
    crew::Pool pool(settings);
    pool.post([] { throw std::runtime_error("first"); });
    pool.post([] { throw std::runtime_error("second"); });
    pool.wait_idle();
    EXPECT_EQ(messages, (std::vector<std::string>{"first", "second"}));
    EXPECT_EQ(thread, pool.submit([] { return std::this_thread::get_id(); }).get());
    EXPECT_FALSE(pool.take_exception());
}

TEST(Post, WithoutAHandlerTheFirstExceptionIsKept) {
    crew::Pool pool(1);
    EXPECT_FALSE(pool.take_exception());
    pool.post([] { throw std::runtime_error("first"); });
    pool.post([] { throw std::runtime_error("second"); });
    pool.wait_idle();
    EXPECT_EQ(message_of<std::runtime_error>([&] { std::rethrow_exception(pool.take_exception()); }), "first");
    EXPECT_FALSE(pool.take_exception());
    pool.post([] { throw std::runtime_error("third"); });
    pool.wait_idle();
    EXPECT_EQ(message_of<std::runtime_error>([&] { std::rethrow_exception(pool.take_exception()); }), "third");
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1);
}

TEST(Post, AnExceptionOfTheHandlerIsKept) {
    crew::Options settings = options(1);
    settings.on_exception = [](const std::exception_ptr&) { throw std::logic_error("from the handler"); };
    crew::Pool pool(settings);
    pool.post([] { throw std::runtime_error("from the job"); });
    pool.wait_idle();
    EXPECT_EQ(message_of<std::logic_error>([&] { std::rethrow_exception(pool.take_exception()); }), "from the handler");
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1);
}

TEST(FollowUp, ReceivesTheValueOnTheThreadOfTheJob) {
    crew::Pool pool(3);
    std::thread::id job_thread;
    auto result = pool.submit(crew::followed_by(
        [&] {
            job_thread = std::this_thread::get_id();
            return 20;
        },
        [&](crew::Outcome<int> outcome) {
            EXPECT_TRUE(outcome);
            EXPECT_FALSE(outcome.error());
            EXPECT_EQ(std::this_thread::get_id(), job_thread);
            EXPECT_NE(std::this_thread::get_id(), std::thread::id());
            return outcome.value() + 1;
        }));
    EXPECT_EQ(result.get(), 21);
    EXPECT_NE(job_thread, std::this_thread::get_id());
}

TEST(FollowUp, ReceivesTheException) {
    crew::Pool pool(1);
    auto message = pool.submit(crew::followed_by([]() -> int { throw std::runtime_error("broken"); },
                                                 [](const crew::Outcome<int>& outcome) {
                                                     EXPECT_FALSE(outcome);
                                                     EXPECT_TRUE(outcome.error());
                                                     return message_of<std::runtime_error>([&] { outcome.value(); });
                                                 }));
    EXPECT_EQ(message.get(), "broken");
}

TEST(FollowUp, WorksForAllResultsAndWaysToSubmit) {
    crew::Pool pool(1);
    int variable = 5;
    int seen = 0;
    // no result
    pool.post(crew::followed_by([] {}, [&](crew::Outcome<void> outcome) { outcome.value(), ++seen; }));
    pool.post(crew::followed_by([] { throw 1; }, [&](crew::Outcome<void> outcome) {
        EXPECT_THROW(outcome.value(), int);
        ++seen;
    }));
    // a reference
    EXPECT_TRUE(pool.try_post(crew::followed_by([&]() -> int& { return variable; }, [&](crew::Outcome<int&> outcome) {
        outcome.value() = 6;
        ++seen;
    })));
    EXPECT_TRUE(pool.try_post(crew::followed_by([]() -> int& { throw 1; }, [&](crew::Outcome<int&> outcome) {
        EXPECT_THROW(outcome.value(), int);
        ++seen;
    })));
    // something that can only be moved, with an argument for the job
    auto result = pool.submit(crew::followed_by([](int n) { return std::make_unique<int>(n); },
                                                [](crew::Outcome<std::unique_ptr<int>> outcome) {
                                                    return std::move(outcome).value();
                                                }),
                              8);
    EXPECT_EQ(*result.get(), 8);
    pool.wait_idle();
    EXPECT_EQ(seen, 4);
    EXPECT_EQ(variable, 6);
    EXPECT_FALSE(pool.take_exception());
}

TEST(FollowUp, ItsOwnExceptionIsTreatedLikeThatOfAJob) {
    crew::Pool pool(1);
    const auto fail = [](const crew::Outcome<void>&) { throw std::runtime_error("follow-up"); };
    EXPECT_THROW(pool.submit(crew::followed_by([] {}, fail)).get(), std::runtime_error);
    pool.post(crew::followed_by([] {}, fail));
    pool.wait_idle();
    EXPECT_EQ(message_of<std::runtime_error>([&] { std::rethrow_exception(pool.take_exception()); }), "follow-up");
}

TEST(FollowUp, NeitherPartIsCopiedIfTemporary) {
    Travels travels;
    crew::Pool pool(1);
    EXPECT_EQ(pool.submit(crew::followed_by(Traveller(travels), [](crew::Outcome<int> o) { return o.value(); })).get(), 42);
    EXPECT_EQ(travels.copies, 0);
}
