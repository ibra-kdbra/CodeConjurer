#include "common/trace.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <thread>

namespace {

namespace trace = patterns::trace;

TEST(Trace, SaysNothingWithoutARecording) {
    EXPECT_FALSE(trace::active());
    trace::say("nobody hears this");
    const trace::Step step("nor this");
}

TEST(Trace, IndentsByDepth) {
    std::ostringstream out;
    {
        const trace::Recording recording(out);
        trace::say("one ", 1);
        {
            const trace::Step step("two");
            trace::say("inside");
        }
        trace::say("three");
    }
    trace::say("after the end");
    EXPECT_EQ(out.str(), "~ one 1\n~ two\n~   inside\n~ three\n");
}

TEST(Trace, ReportsTheLifeOfObjects) {
    std::ostringstream out;
    std::optional<trace::Life> early("not heard");
    {
        const trace::Recording recording(out);
        {
            const trace::Life copy_of_early = *early;  // was created before anybody listened, so it has no name
        }
        early.reset();
        const trace::Life a("a");
        const trace::Life copy = a;
        trace::Life moved = trace::Life("b");
        const trace::Life target(std::move(moved));  // moving is no event
    }
    EXPECT_EQ(out.str(), "~ a is created\n~ a is copied\n~ b is created\n~ b is destroyed\n~ a is destroyed\n~ a is destroyed\n");
}

TEST(Trace, BelongsToOneThread) {
    std::ostringstream out;
    const trace::Recording recording(out);
    bool active = true;
    std::thread([&active] { active = trace::active(); }).join();
    EXPECT_FALSE(active);
}

}  // namespace
