#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"

#include <memory>
#include <string>
#include <vector>

/// Mediator: the appliances of a house share one connection. They do not know each other; only the house knows how much
/// power there is and who has to wait for whom.
namespace patterns::mediator {

class Appliance;

/// Role: mediator. The only thing that an appliance knows about its surroundings.
class PowerControl {
public:
    /// Somebody has turned the switch of this appliance.
    virtual void switched(Appliance& appliance) = 0;

protected:
    ~PowerControl() = default;  // nobody deletes a house through this interface
};

/// Role: colleague. Reports when its switch is turned, and runs when it is given power. It knows neither the limit of
/// the connection nor the other appliances.
class Appliance {
public:
    /// An appliance that can wait may be interrupted to make room for others, such as the charger of a car.
    Appliance(std::string name, int watts, bool can_wait, PowerControl& control);
    Appliance(const Appliance&) = delete;
    Appliance& operator=(const Appliance&) = delete;

    const std::string& name() const { return name_; }
    int watts() const { return watts_; }
    bool can_wait() const { return can_wait_; }
    bool is_on() const { return on_; }            ///< what the user wants
    bool is_running() const { return running_; }  ///< what the mediator allows

    /// Turns the switch and reports it. Does nothing if the switch stands there already.
    void turn(bool on);
    /// Only for the mediator. It knows what it has done, so this is not reported; the two cannot answer each other
    /// for ever.
    void give_power(bool power);

private:
    std::string name_;
    int watts_;
    bool can_wait_;
    bool on_ = false;
    bool running_ = false;
    PowerControl& control_;
    trace::Life life_;
};

/// Role: concrete mediator. Its rules: the appliances that run never need more than the limit. One that cannot wait
/// keeps its power until it is switched off. What is left goes first to the others that cannot wait and then to those
/// that can, in the order in which they were switched on; whoever does not fit waits.
class House final : private PowerControl {
public:
    explicit House(int limit);
    House(const House&) = delete;  // the appliances refer to this object
    House& operator=(const House&) = delete;

    /// Throws std::invalid_argument for a name that exists already and for watts from which it could never run.
    Appliance& add(const std::string& name, int watts, bool can_wait);
    /// Throws std::out_of_range for an unknown name.
    Appliance& find(const std::string& name) const;
    /// Destroys the appliance; its power goes to the others. Throws std::out_of_range for an unknown name.
    void remove(const std::string& name);

    const std::vector<std::unique_ptr<Appliance>>& appliances() const { return appliances_; }
    int limit() const { return limit_; }
    int used() const;  ///< watts of all that run
    /// How many reports of appliances arrived, for the tests.
    int reports() const { return reports_; }

private:
    void switched(Appliance& appliance) override;
    void share_out();

    int limit_;
    int reports_ = 0;
    std::vector<std::unique_ptr<Appliance>> appliances_;
    std::vector<Appliance*> switched_on_;  // in this order
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::mediator
