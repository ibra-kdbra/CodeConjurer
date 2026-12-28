#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"

#include <memory>
#include <optional>
#include <string>

/// Chain of Responsibility: expenses go from desk to desk until somebody may approve them.
namespace patterns::chain_of_responsibility {

/// What travels along the chain. A new kind of request is a derived class.
struct Request {
    explicit Request(long long amount_) : amount(amount_) {}
    virtual ~Request() = default;

    long long amount;
};

/// Role: handler. Either decides itself or passes the request to its successor.
class Approver {
public:
    explicit Approver(std::string name) : name_(std::move(name)), life_("the " + name_) {}
    virtual ~Approver() = default;
    Approver(const Approver&) = delete;
    Approver& operator=(const Approver&) = delete;

    /// Appoints the successor. Throws std::invalid_argument if the chain would lead back to this approver.
    void set_next(std::shared_ptr<const Approver> next);

    /// The name of the one who approves; nothing if nobody in the chain may do it.
    std::optional<std::string> approve(const Request& request) const;

private:
    /// The only thing a concrete handler has to say.
    virtual bool may_approve(const Request& request) const = 0;

    std::string name_;
    std::shared_ptr<const Approver> next_;
    trace::Life life_;
};

/// Role: concrete handler. May approve everything up to a limit.
class Manager : public Approver {
public:
    Manager(std::string name, long long limit) : Approver(std::move(name)), limit_(limit) {}

private:
    bool may_approve(const Request& request) const override { return request.amount <= limit_; }

    long long limit_;
};

/// Links the approvers in the given order, whatever their successors were before, and returns the first one; null
/// for an empty chain. Throws std::invalid_argument if one is null or appears twice.
std::shared_ptr<const Approver> chain(const std::vector<std::shared_ptr<Approver>>& approvers);

/// The same question for a chain that may be empty.
std::optional<std::string> approve(const std::shared_ptr<const Approver>& first, const Request& request);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::chain_of_responsibility
