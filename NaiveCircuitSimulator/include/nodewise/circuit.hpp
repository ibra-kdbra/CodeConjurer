#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "nodewise/error.hpp"

namespace nodewise {

inline constexpr std::size_t longest_name = 64;

// The kinds of parts. The first letter of a part's name is the letter in the comment.
enum class PartKind {
    resistor,                    // R
    capacitor,                   // C
    inductor,                    // L
    wire,                        // W: no voltage drop, current is reported
    diode,                       // D
    voltage_source,              // V
    current_source,              // I
    voltage_controlled_voltage,  // E
    voltage_controlled_current,  // G
    current_controlled_current,  // F
    current_controlled_voltage   // H
};

char letter_of(PartKind kind) noexcept;
const char* name_of(PartKind kind) noexcept;                       // "resistor", "voltage source", ...
std::optional<PartKind> kind_of_letter(char letter) noexcept;      // either case

// Time functions of independent sources. Times in seconds.
struct SineWave {
    double offset = 0;
    double amplitude = 0;
    double frequency = 0;
    double delay = 0;
    double damping = 0;  // per second
    double phase = 0;    // degrees
};
struct PulseWave {
    double low = 0;
    double high = 0;
    double delay = 0;
    double rise = 0;                // 0: one print step of the transient analysis
    double fall = 0;                // the same
    std::optional<double> width = std::nullopt;       // absent: stays high
    std::optional<double> period = std::nullopt;      // absent: a single pulse
};
struct ExponentialWave {
    double low = 0;
    double high = 0;
    double rise_delay = 0;
    double rise_time = 0;               // time constant; 0: one print step
    std::optional<double> fall_delay = std::nullopt;  // absent: does not come back
    std::optional<double> fall_time = std::nullopt;   // absent: the same as rise_time
};
struct PiecewiseLinearWave {
    std::vector<std::pair<double, double>> points;  // (time, value), times strictly increasing
};
using Waveform = std::variant<std::monostate, SineWave, PulseWave, ExponentialWave, PiecewiseLinearWave>;

struct Source {
    Source() = default;
    Source(double value) : dc(value) {}  // implicit on purpose: voltage_source("V1", "a", "0", 12)

    std::optional<double> dc = std::nullopt;  // absent: the value of the waveform at time 0, or 0
    double ac_magnitude = 0;
    double ac_phase = 0;       // degrees
    Waveform waveform;
};

// Where the graphical editor draws a part, in grid units. It has no influence on any result.
struct Placement {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
};

// One part between `first` and `second`. Its voltage is v(first) - v(second), and its current is positive when it
// flows from `first` through the part to `second`. Which of the other members count depends on the kind.
struct Part {
    PartKind kind = PartKind::resistor;
    std::string name;
    std::string first;
    std::string second;
    std::string sense_first;    // E, G: the controlling voltage is v(sense_first) - v(sense_second)
    std::string sense_second;
    std::string control;        // F, H: the part whose current controls this one
    std::string model;          // D: name of a DiodeModel, empty for the default model
    double value = 0;           // R: ohm, C: farad, L: henry, E, F: gain, G: siemens, H: ohm
    std::optional<double> initial = std::nullopt;  // C: voltage, L: current at time 0 of a transient analysis with use_initial
    Source source;              // V, I
    std::optional<Placement> placement = std::nullopt;
};

Part resistor(std::string name, std::string first, std::string second, double ohms);
Part capacitor(std::string name, std::string first, std::string second, double farads,
               std::optional<double> initial_voltage = std::nullopt);
Part inductor(std::string name, std::string first, std::string second, double henries,
              std::optional<double> initial_current = std::nullopt);
Part wire(std::string name, std::string first, std::string second);
Part diode(std::string name, std::string anode, std::string cathode, std::string model = {});
Part voltage_source(std::string name, std::string first, std::string second, Source source);
Part current_source(std::string name, std::string first, std::string second, Source source);
Part voltage_controlled_voltage(std::string name, std::string first, std::string second, std::string sense_first,
                                std::string sense_second, double gain);
Part voltage_controlled_current(std::string name, std::string first, std::string second, std::string sense_first,
                                std::string sense_second, double siemens);
Part current_controlled_current(std::string name, std::string first, std::string second, std::string control,
                                double gain);
Part current_controlled_voltage(std::string name, std::string first, std::string second, std::string control,
                                double ohms);

struct DiodeModel {
    std::string name;
    double saturation_current = 1e-14;       // is
    double emission = 1;                     // n
    double series_resistance = 0;            // rs
    double capacitance = 0;                  // cjo, taken as constant
    std::optional<double> breakdown_voltage = std::nullopt;  // bv, absent: no breakdown
    double breakdown_current = 1e-10;        // ibv
};

enum class Integration { trapezoidal, backward_euler };

struct SolverOptions {
    double relative_tolerance = 1e-3;    // reltol
    double current_tolerance = 1e-12;    // abstol
    double voltage_tolerance = 1e-6;     // vntol
    double junction_conductance = 1e-12; // gmin, parallel to every diode junction
    int iteration_limit = 100;           // itl
    Integration integration = Integration::trapezoidal;  // method
    bool allow_negative_resistance = false;              // negr
    std::optional<double> largest_step = std::nullopt;                  // maxstep, absent: chosen by the analysis
};

// The analyses that a netlist can ask for.
struct OperatingPointRequest {};
struct DcSweep {
    struct Axis {
        std::string part;  // V, I or R
        double start = 0;
        double stop = 0;
        double step = 0;
    };
    Axis inner;
    std::optional<Axis> outer = std::nullopt;
};
struct AcSweep {
    enum class Spacing { decade, octave, linear };
    Spacing spacing = Spacing::decade;
    std::uint64_t count = 10;  // points per decade, points per octave, or points in total
    double start = 1;          // hertz
    double stop = 1;
};
struct TransientRun {
    double step = 0;  // distance of the output rows
    double stop = 0;
    double start = 0;  // first output row; the calculation always begins at 0
    bool use_initial = false;  // begin with the `initial` values instead of the operating point
};
using Analysis = std::variant<OperatingPointRequest, DcSweep, AcSweep, TransientRun>;

// Something that can be asked for: v(node), v(node,node), i(part), p(part).
struct Quantity {
    enum class Kind { voltage, current, power };
    Kind kind = Kind::voltage;
    std::string first;   // node or part
    std::string second;  // second node of a voltage, empty for the reference

    static Quantity voltage(std::string node, std::string against = {}) {
        return {Kind::voltage, std::move(node), std::move(against)};
    }
    static Quantity current(std::string part) { return {Kind::current, std::move(part), {}}; }
    static Quantity power(std::string part) { return {Kind::power, std::move(part), {}}; }

    std::string text() const;  // "v(a,b)"
};

// A circuit together with everything else a netlist can say. Names are not case sensitive; the spelling of the first
// use is kept. The reference node is "0", and "gnd" means the same.
//
// Every circuit that exists has legal names and values. What depends on several parts (a controlling part that does
// not exist, for example) is checked by validate(). An analysis checks the same for the parts and for its own request.
class Circuit {
public:
    // Throws Error with kind invalid_name, duplicate_name or invalid_value, and leaves the circuit as it was.
    Circuit& add(Part part);
    void replace(std::string_view name, Part part);  // the new part may have another name; it takes the same place
    void remove(std::string_view name);
    void clear_parts();

    const std::vector<Part>& parts() const noexcept { return parts_; }
    const Part* find(std::string_view name) const;  // nullptr when there is none
    const Part& part(std::string_view name) const;  // throws unknown_name
    std::vector<std::string> nodes() const;         // in order of first use, the reference included
    std::size_t node_count() const noexcept { return nodes_.size(); }
    std::optional<std::string> find_node(std::string_view name) const;  // in the spelling of its first use

    const std::string& title() const noexcept { return title_; }
    void set_title(std::string title);

    void add_model(DiodeModel model);
    const std::vector<DiodeModel>& models() const noexcept { return models_; }
    const DiodeModel* find_model(std::string_view name) const;

    const SolverOptions& options() const noexcept { return options_; }
    void set_options(const SolverOptions& options);
    double temperature() const noexcept { return temperature_; }  // degrees Celsius
    void set_temperature(double celsius);

    void add_analysis(Analysis analysis);
    void clear_analyses() { analyses_.clear(); }
    const std::vector<Analysis>& analyses() const noexcept { return analyses_; }

    // The quantities that every analysis reports. None: all node voltages.
    void add_output(Quantity quantity);
    void clear_outputs() { outputs_.clear(); }
    const std::vector<Quantity>& outputs() const noexcept { return outputs_; }

    // Throws the first problem: missing controlling parts and models, analyses and outputs that name unknown things.
    void validate() const;

private:
    struct NodeUse {
        std::string spelling;
        std::size_t uses = 0;
    };

    std::string enter_node(const std::string& name);
    void leave_node(const std::string& name);
    void enter_nodes(Part& part);
    void leave_nodes(const Part& part);
    void check(const Part& part) const;

    std::string title_;
    std::vector<Part> parts_;
    std::unordered_map<std::string, std::size_t> part_index_;  // folded name -> position
    std::unordered_map<std::string, NodeUse> nodes_;           // folded name
    std::vector<DiodeModel> models_;
    SolverOptions options_;
    double temperature_ = 27;
    std::vector<Analysis> analyses_;
    std::vector<Quantity> outputs_;
};

// Equal parts in equal order, equal settings, equal analyses. Names are compared without regard to case.
bool operator==(const Circuit& a, const Circuit& b);
inline bool operator!=(const Circuit& a, const Circuit& b) { return !(a == b); }

// Lower case; "gnd" becomes "0" only in fold_node().
std::string fold_name(std::string_view name);
std::string fold_node(std::string_view name);
inline bool is_reference(std::string_view node) { return fold_node(node) == "0"; }

}  // namespace nodewise
