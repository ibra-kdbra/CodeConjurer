#include "chain_of_responsibility.hpp"

#include <ostream>
#include <stdexcept>

namespace patterns::chain_of_responsibility {

void Approver::set_next(std::shared_ptr<const Approver> next) {
    for (const Approver* other = next.get(); other != nullptr; other = other->next_.get()) {
        if (other == this) throw std::invalid_argument("the chain would lead back to the " + name_);
    }
    next_ = std::move(next);
}

std::optional<std::string> Approver::approve(const Request& request) const {
    if (may_approve(request)) {
        trace::say("the ", name_, " approves");
        return name_;
    }
    if (next_ == nullptr) {
        trace::say("the ", name_, " may not, and there is nobody left to ask");
        return std::nullopt;
    }
    const trace::Step step("the ", name_, " passes the request on");
    return next_->approve(request);
}

std::shared_ptr<const Approver> chain(const std::vector<std::shared_ptr<Approver>>& approvers) {
    for (const auto& approver : approvers) {
        if (approver == nullptr) throw std::invalid_argument("an approver is missing in the chain");
    }
    // An approver may come from another chain. Its old successor does not belong to this one.
    for (const auto& approver : approvers) approver->set_next(nullptr);
    for (std::size_t i = 1; i < approvers.size(); ++i) approvers[i - 1]->set_next(approvers[i]);
    return approvers.empty() ? nullptr : approvers.front();
}

std::optional<std::string> approve(const std::shared_ptr<const Approver>& first, const Request& request) {
    return first == nullptr ? std::nullopt : first->approve(request);
}

std::vector<Option> options() {
    return {Option::number("amount", "an expense to approve; without it 80, 450 and 25000", {0, 1'000'000'000})
                .repeated()};
}

void run(const Options& options, Console& console) {
    std::vector<std::string> amounts = options.all("amount");
    if (amounts.empty()) amounts = {"80", "450", "25000"};

    const auto first = chain({std::make_shared<Manager>("team lead", 100),
                              std::make_shared<Manager>("department head", 1000),
                              std::make_shared<Manager>("director", 10000)});
    for (const std::string& amount : amounts) {
        const Request request(std::stoll(amount));
        // The sender knows the first desk only, and it has to look at the answer: nobody may be in charge.
        const auto name = approve(first, request);
        console.out << request.amount << ": " << (name ? "approved by the " + *name : "nobody may approve this") << '\n';
    }
}

}  // namespace patterns::chain_of_responsibility
