#include "builder.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <ostream>
#include <stdexcept>

namespace patterns::builder {

namespace {

[[noreturn]] void not_started() { throw std::logic_error("the building of a train has not been started"); }

}  // namespace

void Yardmaster::put_together(TrainBuilder& builder) const {
    const trace::Step step("the yardmaster calls ", steps_.size(), " steps");
    builder.start();
    for (const Step& next : steps_) {
        if (next.kind == Step::Kind::engine) {
            builder.add_engine();
        } else {
            builder.add_wagon(next.load);
        }
    }
}

std::vector<Step> read_steps(const std::string& text) {
    std::vector<Step> steps;
    if (text.find_first_not_of(' ') == std::string::npos) return steps;
    for (std::string part : text::split(text, ',')) {
        part.erase(0, part.find_first_not_of(' '));
        part.erase(part.find_last_not_of(' ') + 1);
        if (part == "engine") {
            steps.push_back({Step::Kind::engine});
            continue;
        }
        const std::string wagon = part.substr(0, part.find(' '));
        const std::size_t number = part.find_first_not_of(' ', wagon.size());
        const auto load = number == std::string::npos ? 0 : text::whole_number(part.substr(number));
        if (wagon != "wagon" || !load || *load < 0 || *load > 1000) {
            throw InputError("step " + std::to_string(steps.size() + 1) + ": " + text::quoted(part) +
                             " is neither \"engine\" nor \"wagon\" with a load from 0 to 1000");
        }
        steps.push_back({Step::Kind::wagon, static_cast<int>(*load)});
    }
    return steps;
}

std::vector<Step> regular_steps(int wagons) {
    std::vector<Step> steps = {{Step::Kind::engine}};
    const int loads = train::GoodsWagon::data().capacity + 1;
    for (int wagon = 1; wagon <= wagons; ++wagon) steps.push_back({Step::Kind::wagon, wagon * 17 % loads});
    return steps;
}

Train& RealTrainBuilder::train() {
    if (!train_) not_started();
    return *train_;
}

void RealTrainBuilder::add_engine() {
    train().set_engine(std::make_unique<train::GoodsEngine>());
    trace::say("the engine is created");
}

void RealTrainBuilder::add_wagon(int load) {
    train().append(std::make_unique<train::GoodsCoupling>(), std::make_unique<train::GoodsWagon>(load));
    trace::say("a wagon for ", load, " t is created and coupled");
}

Train RealTrainBuilder::take_train() {
    Train result = std::move(train());
    train_.reset();
    return result;
}

void BrakeSheetBuilder::start() {
    sheet_.emplace();
    vehicles_ = 0;
}

void BrakeSheetBuilder::add_engine() { add(train::GoodsEngine::data(), 0, true); }

void BrakeSheetBuilder::add_wagon(int load) { add(train::GoodsWagon::data(), load, false); }

void BrakeSheetBuilder::add(const train::Model& model, int load, bool is_engine) {
    if (!sheet_) not_started();
    train::check_place(vehicles_, is_engine);
    train::check_load(vehicles_, model, load);
    const int mass = model.mass + load;
    sheet_->length += model.length;
    sheet_->mass += mass;
    sheet_->axles += model.axles;
    const double axle = static_cast<double>(mass) / model.axles;
    if (vehicles_ == 0 || axle > sheet_->heaviest_axle) {
        sheet_->heaviest_axle = axle;
        sheet_->heaviest_vehicle = vehicles_;
    }
    ++vehicles_;
    trace::say("the brake sheet gets ", mass, " t on ", text::counted(static_cast<std::size_t>(model.axles), "axle"));
}

const BrakeSheet& BrakeSheetBuilder::sheet() const {
    if (!sheet_) not_started();
    return *sheet_;
}

std::string BrakeSheet::text() const {
    std::string result = std::to_string(length) + " m, " + std::to_string(mass) + " t, " +
                         text::counted(static_cast<std::size_t>(axles), "axle");
    if (axles == 0) return result;
    return result + ", heaviest axle " + text::one_decimal(heaviest_axle) + " t in " +
           (heaviest_vehicle == 0 ? "the engine" : "wagon " + std::to_string(heaviest_vehicle));
}

std::vector<Option> options() {
    return {Option::text("steps", "LIST", "\"engine\" and \"wagon\" with its load in tonnes, one after another")
                .with_default("engine, wagon 12, wagon 66, wagon"),
            Option::number("wagons", "instead of the steps: an engine and so many wagons with loads that follow a rule",
                           {0, 500})};
}

void run(const Options& options, Console& console) {
    if (options.given("wagons") && options.given("steps")) {
        throw UsageError("the options --steps and --wagons exclude each other");
    }
    const Yardmaster yardmaster(options.given("wagons") ? regular_steps(static_cast<int>(options.number("wagons")))
                                                        : read_steps(options.text("steps")));
    RealTrainBuilder real;
    yardmaster.put_together(real);
    real.take_train().draw(console.out);

    BrakeSheetBuilder paper;
    yardmaster.put_together(paper);
    console.out << paper.sheet().text() << '\n';
}

}  // namespace patterns::builder
