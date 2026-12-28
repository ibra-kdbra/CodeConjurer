#pragma once

#include "common/lesson.hpp"
#include "train.hpp"

#include <optional>
#include <string>
#include <vector>

/// Builder: the same steps lead to a train or to its brake sheet, depending on who carries them out.
namespace patterns::builder {

using train::Train;

/// Role: builder. The steps by which a train is put together.
class TrainBuilder {
public:
    virtual ~TrainBuilder() = default;
    /// Begins a new train; whatever was built before is forgotten.
    virtual void start() = 0;
    /// These throw std::logic_error before start() and std::invalid_argument, with the number of the vehicle, for
    /// a step that breaks a rule of train.hpp.
    virtual void add_engine() = 0;
    virtual void add_wagon(int load) = 0;
};

struct Step {
    enum class Kind { engine, wagon };

    Kind kind;
    int load = 0;  ///< tonnes in a wagon
};

/// Role: director. Knows which vehicles follow each other, but not what comes out in the end.
class Yardmaster {
public:
    explicit Yardmaster(std::vector<Step> steps) : steps_(std::move(steps)) {}
    void put_together(TrainBuilder& builder) const;

private:
    std::vector<Step> steps_;
};

/// Reads "engine, wagon 12, wagon": a wagon without a number is empty. Throws InputError with the number of the step.
std::vector<Step> read_steps(const std::string& text);
/// An engine and `wagons` wagons. Each one has 17 t more than the one before; what is above 66 begins again at 0.
std::vector<Step> regular_steps(int wagons);

/// Role: concrete builder. Creates engine, couplings and wagons; its product is a train.
class RealTrainBuilder : public TrainBuilder {
public:
    void start() override { train_.emplace(); }
    void add_engine() override;
    void add_wagon(int load) override;
    /// Hands the train over. Throws std::logic_error if there is none, also when it is asked twice.
    Train take_train();

private:
    Train& train();

    std::optional<Train> train_;
};

/// What the driver has to know before the train leaves.
struct BrakeSheet {
    int length = 0;
    int mass = 0;
    int axles = 0;
    double heaviest_axle = 0;          ///< the largest load of one axle in tonnes
    std::size_t heaviest_vehicle = 0;  ///< the first one with such an axle

    /// "76 m, 196 t, 16 axles, heaviest axle 21.0 t in wagon 2"
    std::string text() const;
};

/// Role: concrete builder. Its product is a brake sheet; no vehicle is ever created for it.
class BrakeSheetBuilder : public TrainBuilder {
public:
    void start() override;
    void add_engine() override;
    void add_wagon(int load) override;
    const BrakeSheet& sheet() const;  ///< for the steps so far; throws std::logic_error before start()

private:
    void add(const train::Model& model, int load, bool is_engine);

    std::optional<BrakeSheet> sheet_;
    std::size_t vehicles_ = 0;
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::builder
