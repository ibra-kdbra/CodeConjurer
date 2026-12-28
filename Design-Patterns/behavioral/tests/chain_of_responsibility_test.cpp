#include "behavioral/chain_of_responsibility.hpp"
#include "behavioral/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

namespace {

using namespace patterns::chain_of_responsibility;

std::shared_ptr<Manager> manager(const char* name, long long limit) { return std::make_shared<Manager>(name, limit); }

TEST(ChainOfResponsibility, SceneOfTheReadme) {
    const auto result = support::run({patterns::behavioral_lessons()}, {"run", "chain-of-responsibility", "--amount", "80",
                                                                        "--amount", "450", "--amount", "25000"});
    EXPECT_EQ(result.out,
              "80: approved by the team lead\n450: approved by the department head\n25000: nobody may approve this\n");
}

TEST(ChainOfResponsibility, LimitsBelongToTheSmallerOne) {
    const auto first = chain({manager("lead", 100), manager("head", 1000)});
    EXPECT_EQ(first->approve(Request(0)), "lead");
    EXPECT_EQ(first->approve(Request(100)), "lead");
    EXPECT_EQ(first->approve(Request(101)), "head");
    EXPECT_EQ(first->approve(Request(1000)), "head");
    EXPECT_EQ(first->approve(Request(1001)), std::nullopt);  // reported, not dropped
}

TEST(ChainOfResponsibility, EmptyChain) { EXPECT_EQ(approve(chain({}), Request(1)), std::nullopt); }

struct JourneyRequest : Request {
    using Request::Request;
};

/// Takes only the new kind of request, whatever it costs.
class TravelOffice : public Approver {
public:
    TravelOffice() : Approver("travel office") {}

private:
    bool may_approve(const Request& request) const override {
        return dynamic_cast<const JourneyRequest*>(&request) != nullptr;
    }
};

TEST(ChainOfResponsibility, NewKindsOfRequestsReachTheirHandler) {
    const std::shared_ptr<const Approver> first = chain({std::make_shared<TravelOffice>(), manager("lead", 100)});
    const JourneyRequest journey(99999);
    const Request& through_the_base = journey;
    EXPECT_EQ(first->approve(through_the_base), "travel office");
    EXPECT_EQ(first->approve(Request(50)), "lead");
}

TEST(ChainOfResponsibility, RefusesARing) {
    const auto a = manager("a", 1);
    const auto b = manager("b", 2);
    const auto c = manager("c", 3);
    a->set_next(b);
    b->set_next(c);
    EXPECT_THROW(c->set_next(a), std::invalid_argument);
    EXPECT_THROW(a->set_next(a), std::invalid_argument);
    EXPECT_EQ(a->approve(Request(9)), std::nullopt);  // the chain is as it was
    b->set_next(nullptr);
    c->set_next(a);  // no ring any more
    EXPECT_EQ(c->approve(Request(2)), "c");
}

TEST(ChainOfResponsibility, AnApproverMayMoveToAnotherChain) {
    const auto a = manager("a", 1);
    const auto b = manager("b", 9);
    chain({a, b});
    EXPECT_EQ(chain({a})->approve(Request(5)), std::nullopt);  // b does not belong to it any more
    chain({a, b});
    EXPECT_EQ(chain({b, a})->approve(Request(1)), "b");  // the other way round is no ring
    EXPECT_THROW(chain({a, b, a}), std::invalid_argument);
    EXPECT_THROW(chain({a, nullptr, b}), std::invalid_argument);
}

}  // namespace
