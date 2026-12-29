#include <chrono>
#include <thread>

#include "chess3d/engine/thinker.hpp"
#include "helpers.hpp"

using namespace chess;

namespace {

Limits quick(int depth) {
    Limits limits;
    limits.depth = depth;
    return limits;
}

/// Waits for the answer, but not for ever.
std::optional<Report> wait(Thinker& thinker, double seconds = 20) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < end) {
        if (auto report = thinker.answer()) return report;
        std::this_thread::yield();
    }
    return std::nullopt;
}

}  // namespace

TEST(thinker, one_answer_for_each_question) {
    std::atomic<int> woken{0};
    Thinker thinker([&] { ++woken; }, 1);
    CHECK(!thinker.answer());
    thinker.ask({Position{}}, quick(2));
    const auto report = wait(thinker);
    CHECK(report && Position{}.isLegal(report->move));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(!thinker.answer());
    CHECK_EQUAL(woken.load(), 1);
}

TEST(thinker, withdrawn_questions_get_no_answer) {
    Thinker thinker({}, 1);
    thinker.ask({Position{}}, quick(3));
    thinker.withdraw();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(!thinker.answer());
    // Also if the answer was there already.
    thinker.ask({Position{}}, quick(1));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    thinker.withdraw();
    CHECK(!thinker.answer());
}

TEST(thinker, stops_quickly) {
    const Position p = fromFen("r3k2r/1ppq1ppp/p1n1bn2/3pp3/1b1PP3/P1N1BN2/1PPQ1PPP/R3K2R w KQkq - 2 9");
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; ++i) {
        Thinker thinker({}, 1);
        thinker.ask({p}, quick(Limits::maximumDepth));
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    CHECK(used < 10 * 0.25);
}

TEST(thinker, ten_thousand_questions_with_random_stops) {
    // Two positions with different answers show at once if an answer belongs to a question that was withdrawn.
    const Position white = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    const Position black = fromFen("3r2k1/5ppp/8/8/8/8/5PPP/6K1 b - - 0 1");
    Dice dice(99);
    Thinker thinker({}, 1);
    int answers = 0;
    for (int i = 0; i < 10000; ++i) {
        const bool first = dice.below(2) == 0;
        thinker.ask({first ? white : black}, quick(1 + dice.below(3)));
        for (int n = dice.below(200); n > 0; --n) std::this_thread::yield();
        switch (dice.below(4)) {
            case 0: thinker.withdraw(); CHECK(!thinker.answer()); break;
            case 1: break;  // the next question replaces this one
            default: {
                const auto report = wait(thinker);
                if (!report) {
                    check::report(__FILE__, __LINE__, "no answer to question " + std::to_string(i));
                    return;
                }
                CHECK_EQUAL(toSan(first ? white : black, report->move), first ? "Rd8#" : "Rd1#");
                ++answers;
            }
        }
    }
    CHECK(answers > 4000);
}
