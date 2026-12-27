#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

#include "message_list.hpp"
#include "nodewise/netlist.hpp"
#include "nodewise/quantity.hpp"
#include "rules.hpp"
#include "statements.hpp"
#include "text.hpp"

namespace nodewise {

using detail::list_names;
using detail::MessageList;
using detail::PartField;
using detail::quote;
using detail::Statement;
using detail::StatementList;
using detail::Token;

namespace {

// Thrown to give up one statement after its problem has been reported.
struct StatementGivenUp {};

// What a number is for. Decides about the warnings for the two classic traps with suffixes.
enum class Purpose { plain, resistance, frequency, capacitance };

class Reader {
public:
    Reader(std::string_view text, const ReadLimits& limits) : limits_(limits), messages_(lines_) {
        if (text.size() > limits.bytes) {
            messages_.error(0, 0, ErrorKind::limit_exceeded,
                            "the netlist has " + std::to_string(text.size()) + " bytes, the limit is " +
                                std::to_string(limits.bytes));
            return;
        }
        if (text.substr(0, 3) == "\xef\xbb\xbf") text.remove_prefix(3);
        while (!text.empty()) {
            const std::size_t end = text.find('\n');
            std::string_view line = text.substr(0, end);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            lines_.push_back(line);
            text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        }
    }

    ReadResult run() {
        // Parameters, options and models may stand behind the parts that need them, so the statements are treated in
        // several rounds. The messages come out in the order of the text all the same.
        if (messages_.errors() == 0) {
            list_ = split_statements(lines_, limits_.line, messages_);
            refuse_unknown_directives();
            each_directive({".param"}, [this] { read_parameter(); });
            for (Parameter* parameter : unresolved_) resolve(*parameter);
            each_directive({".title", ".temp", ".options", ".model"}, [this] { read_setting(); });
            read_parts();
            check_parts_together();
            each_directive({".op", ".dc", ".ac", ".tran", ".print", ".place"}, [this] { read_request(); });
        }
        ReadResult result;
        messages_.hand_over(result);
        if (messages_.errors() == 0) result.circuit = std::move(circuit_);
        return result;
    }

private:
    // ---- moving through a statement ------------------------------------------------------------------------------

    const Token& keyword() const { return list_.tokens[statement_.first]; }
    bool at_end() const { return at_ == statement_.last; }
    const Token& peek() const { return list_.tokens[at_]; }
    const Token& next_or_last() const { return list_.tokens[std::min(at_, statement_.last - 1)]; }
    bool next_is(Token::Kind kind) const { return !at_end() && peek().kind == kind; }
    bool next_is_word(std::string_view folded) const {
        return next_is(Token::Kind::word) && fold_name(peek().text) == folded;
    }

    [[noreturn]] void give_up(const Token& token, ErrorKind kind, const std::string& text,
                              std::vector<std::string> names = {}) {
        messages_.error(token.line, token.offset, kind, text, std::move(names));
        throw StatementGivenUp{};
    }

    static std::string shown(const Token& token) {
        return token.kind == Token::Kind::parameter ? quote("{" + std::string(token.text) + "}") : quote(token.text);
    }

    // Reports what stands at the current position instead of the expected thing.
    [[noreturn]] void expected(const std::string& what) {
        if (!at_end()) give_up(peek(), ErrorKind::syntax, "expected " + what + ", got " + shown(peek()));
        const Token& last = list_.tokens[at_ - 1];
        const std::size_t braces = last.kind == Token::Kind::parameter ? 2 : 0;
        messages_.error(last.line, last.offset + last.text.size() + braces, ErrorKind::syntax,
                        "expected " + what + " after " + shown(last));
        throw StatementGivenUp{};
    }

    const Token& take(Token::Kind kind, const std::string& what) {
        if (!next_is(kind)) expected(what);
        return list_.tokens[at_++];
    }
    const Token& take_word(const std::string& what) { return take(Token::Kind::word, what); }

    std::string take_name(const std::string& what) {
        const Token& token = take_word(what);
        std::string name(token.text);
        if (const auto fault = detail::name_fault(name)) give_up(token, ErrorKind::invalid_name, *fault, {name});
        return name;
    }

    void expect_end(const std::string& after) {
        if (!at_end()) give_up(peek(), ErrorKind::syntax, "unexpected " + shown(peek()) + " after " + after);
    }

    // ---- numbers -------------------------------------------------------------------------------------------------

    // Whether the next token can only be a number.
    bool next_is_number() const {
        if (next_is(Token::Kind::parameter)) return true;
        if (!next_is(Token::Kind::word)) return false;
        const std::string_view text = peek().text;
        const std::size_t sign = text[0] == '+' || text[0] == '-' ? 1 : 0;
        return text.size() > sign && (detail::is_digit(text[sign]) || text[sign] == '.');
    }

    double take_value(const std::string& what, Purpose purpose = Purpose::plain) {
        if (!next_is(Token::Kind::word) && !next_is(Token::Kind::parameter)) expected(what);
        const Token& token = list_.tokens[at_++];
        const ReadNumber number = number_of(token);
        const auto warn = [&](const std::string& text) { messages_.warning(token.line, token.offset, text); };
        if (number.capital_mega && (purpose == Purpose::resistance || purpose == Purpose::frequency))
            warn(shown(token) + " means " + write_number(number.value) + ", because M stands for milli; mega is written meg");
        if (number.bare_farad && purpose == Purpose::capacitance)
            warn(shown(token) + " means " + write_number(number.value) +
                 " farad, because F stands for femto; leave the letter out for farad");
        return number.value;
    }

    ReadNumber number_of(const Token& token) {
        if (token.kind == Token::Kind::parameter) {
            const auto found = parameters_.find(fold_name(token.text));
            if (found == parameters_.end())
                give_up(token, ErrorKind::unknown_name, "the parameter " + quote(token.text) + " is not defined",
                        {std::string(token.text)});
            if (!resolve(found->second)) throw StatementGivenUp{};  // reported where the parameter is defined
            return *found->second.number;
        }
        try {
            return read_number(token.text);
        } catch (const Error& error) {
            give_up(token, error.kind(), error.what(), error.names());
        }
    }

    std::uint64_t take_count(const std::string& what) {
        const Token& token = take_word(what);
        std::uint64_t count = 0;
        const char* end = token.text.data() + token.text.size();
        const std::from_chars_result read = std::from_chars(token.text.data(), end, count);
        if (read.ec != std::errc() || read.ptr != end)
            give_up(token, ErrorKind::invalid_value, "expected " + what + ", got " + shown(token));
        return count;
    }

    // ---- .param --------------------------------------------------------------------------------------------------

    struct Parameter {
        const Token* value;
        std::size_t line;
        std::optional<ReadNumber> number;
        bool failed = false;
        bool active = false;  // on the chain that is being followed
    };

    void read_parameter() {
        const Token& name_token = next_or_last();
        const std::string name = take_name("the name of the parameter");
        take(Token::Kind::equals, "'='");
        if (!next_is(Token::Kind::word) && !next_is(Token::Kind::parameter)) expected("a value");
        const Token& value = list_.tokens[at_++];
        expect_end("the value");
        const auto [entry, is_new] = parameters_.emplace(fold_name(name), Parameter{&value, name_token.line, {}});
        if (!is_new)
            give_up(name_token, ErrorKind::duplicate_name,
                    "parameter name " + quote(name) + " is already used on line " + std::to_string(entry->second.line),
                    {name});
        unresolved_.push_back(&entry->second);
    }

    // Follows {name} from parameter to parameter. A loop instead of a recursion: the chain can be very long.
    bool resolve(Parameter& start) {
        std::vector<Parameter*> chain;
        Parameter* current = &start;
        const auto fail = [&](ErrorKind kind, const std::string& text) {
            messages_.error(current->value->line, current->value->offset, kind, text);
            current->failed = true;
        };
        while (!current->number && !current->failed) {
            chain.push_back(current);
            current->active = true;
            const Token& value = *current->value;
            if (value.kind != Token::Kind::parameter) {
                try {
                    current->number = read_number(value.text);
                } catch (const Error& error) {
                    fail(error.kind(), error.what());
                }
                break;
            }
            const auto found = parameters_.find(fold_name(value.text));
            if (found == parameters_.end()) {
                fail(ErrorKind::unknown_name, "the parameter " + quote(value.text) + " is not defined");
            } else if (found->second.active) {
                fail(ErrorKind::invalid_value, "the parameter " + quote(value.text) + " is defined by itself");
            } else {
                current = &found->second;
            }
        }
        for (Parameter* parameter : chain) {
            parameter->active = false;
            if (parameter->number) continue;
            if (current->number) parameter->number = current->number;
            else parameter->failed = true;
        }
        return start.number.has_value();
    }

    // ---- .title .temp .options .model ----------------------------------------------------------------------------

    void only_once(const char* what, std::size_t& line) {
        if (line != 0)
            give_up(keyword(), ErrorKind::syntax,
                    std::string("the ") + what + " is already given on line " + std::to_string(line));
        line = keyword().line;
    }

    void report(const Token& token, const std::optional<detail::Violation>& fault) {
        if (fault) give_up(token, fault->kind, fault->text, fault->names);
    }

    void read_setting() {
        const std::string directive = fold_name(keyword().text);
        if (directive == ".title") {
            only_once("title", title_line_);
            if (at_end()) expected("the text of the title");
            std::string title;
            for (; !at_end(); ++at_) title += (title.empty() ? "" : " ") + std::string(peek().text);
            report(list_.tokens[statement_.first + 1], detail::check_title(title));
            circuit_.set_title(title);
        } else if (directive == ".temp") {
            only_once("temperature", temperature_line_);
            const double celsius = take_value("a temperature in degrees Celsius");
            report(list_.tokens[at_ - 1], detail::check_temperature(celsius));
            circuit_.set_temperature(celsius);
            expect_end("the temperature");
        } else if (directive == ".options") {
            read_options();
        } else {
            read_model();
        }
    }

    void read_options() {
        if (at_end()) expected("a setting such as reltol=1e-4");
        while (!at_end()) {
            const Token& key = take_word("the name of an option");
            const std::string name = fold_name(key.text);
            constexpr std::string_view known = "reltol abstol vntol gmin itl method negr maxstep";
            if ((" " + std::string(known) + " ").find(" " + name + " ") == std::string::npos)
                give_up(key, ErrorKind::unknown_name, "unknown option " + quote(key.text) + "; known are " + std::string(known),
                        {std::string(key.text)});
            take(Token::Kind::equals, "'=' and a value");
            SolverOptions options = circuit_.options();
            if (name == "method") {
                const Token& method = take_word("trap or be");
                const std::string word = fold_name(method.text);
                if (word != "trap" && word != "be")
                    give_up(method, ErrorKind::invalid_value, "expected trap or be, got " + shown(method));
                options.integration = word == "be" ? Integration::backward_euler : Integration::trapezoidal;
            } else {
                const double value = take_value("a value for " + name);
                const Token& token = list_.tokens[at_ - 1];
                if (name == "reltol") options.relative_tolerance = value;
                if (name == "abstol") options.current_tolerance = value;
                if (name == "vntol") options.voltage_tolerance = value;
                if (name == "gmin") options.junction_conductance = value;
                if (name == "maxstep") options.largest_step = value;
                if (name == "itl") {
                    if (value != std::floor(value) || value < 1 || value > 1'000'000)
                        give_up(token, ErrorKind::invalid_value,
                                "itl must be a whole number from 1 to 1000000, got " + shown(token));
                    options.iteration_limit = static_cast<int>(value);
                }
                if (name == "negr") {
                    if (value != 0 && value != 1)
                        give_up(token, ErrorKind::invalid_value, "negr must be 0 or 1, got " + shown(token));
                    options.allow_negative_resistance = value == 1;
                }
            }
            report(list_.tokens[at_ - 1], detail::check_options(options));
            circuit_.set_options(options);
        }
    }

    void read_model() {
        const Token& name_token = next_or_last();
        DiodeModel model;
        model.name = take_name("the name of the model");
        model_names_.insert(fold_name(model.name));
        const Token& type = take_word("the type d");
        if (fold_name(type.text) != "d")
            give_up(type, ErrorKind::syntax, "unknown type of model " + shown(type) + "; only d (diode) exists");
        take(Token::Kind::open, "'('");
        while (!next_is(Token::Kind::close)) {
            const Token& key = take_word("a model parameter or ')'");
            const std::string name = fold_name(key.text);
            const auto target = [&]() -> double* {
                if (name == "is") return &model.saturation_current;
                if (name == "n") return &model.emission;
                if (name == "rs") return &model.series_resistance;
                if (name == "cjo") return &model.capacitance;
                if (name == "bv") return &model.breakdown_voltage.emplace(1);
                if (name == "ibv") return &model.breakdown_current;
                return nullptr;
            }();
            if (target == nullptr)
                give_up(key, ErrorKind::unknown_name,
                        "unknown model parameter " + quote(key.text) + "; known are is n rs cjo bv ibv",
                        {std::string(key.text)});
            take(Token::Kind::equals, "'=' and a value");
            const Purpose purpose = name == "rs"    ? Purpose::resistance
                                    : name == "cjo" ? Purpose::capacitance
                                                    : Purpose::plain;
            *target = take_value("a value for " + name, purpose);
            report(list_.tokens[at_ - 1], detail::check_model(model));
        }
        ++at_;
        expect_end("')'");
        if (circuit_.find_model(model.name) != nullptr)
            give_up(name_token, ErrorKind::duplicate_name, "model name " + quote(model.name) + " is already used",
                    {model.name});
        circuit_.add_model(std::move(model));
    }

    // ---- parts ---------------------------------------------------------------------------------------------------

    // Remembers which word of the statement each field of the part came from.
    struct PartWords {
        std::array<std::size_t, static_cast<std::size_t>(PartField::waveform) + 1> field{};
        std::vector<std::size_t> waveform;
    };

    void read_parts() {
        std::size_t count = 0;
        for (const Statement& statement : list_.statements) {
            statement_ = statement;
            at_ = statement.first;
            const Token& first = keyword();
            if (is_directive(first)) continue;
            if (++count > limits_.parts) {
                messages_.error(first.line, first.offset, ErrorKind::limit_exceeded,
                                "more than " + std::to_string(limits_.parts) + " parts, the limit");
                return;
            }
            try {
                if (statement.unreadable) throw StatementGivenUp{};
                read_part();
            } catch (const StatementGivenUp&) {
                broken_parts_.insert(fold_name(first.text));
            }
            if (circuit_.node_count() > limits_.nodes) {
                messages_.error(first.line, first.offset, ErrorKind::limit_exceeded,
                                "more than " + std::to_string(limits_.nodes) + " nodes, the limit");
                return;
            }
        }
    }

    void read_part() {
        const Token& name_token = take_word("the name of a part or a directive");
        Part part;
        PartWords words;
        const auto here = [&](PartField field) { words.field[static_cast<std::size_t>(field)] = at_; };
        words.field.fill(statement_.first);

        part.name = std::string(name_token.text);
        const std::optional<PartKind> kind = kind_of_letter(part.name[0]);
        if (!kind)
            give_up(name_token, ErrorKind::syntax,
                    "unknown kind of part " + quote(part.name) + "; its name must begin with R C L W D V I E G F or H");
        part.kind = *kind;
        if (const auto fault = detail::name_fault(part.name)) give_up(name_token, ErrorKind::invalid_name, *fault, {part.name});

        const std::string whose = " of " + part.name;
        here(PartField::first);
        part.first = take_name("the first node" + whose);
        here(PartField::second);
        part.second = take_name("the second node" + whose);
        const auto value = [&](const std::string& what, Purpose purpose = Purpose::plain) {
            here(PartField::value);
            part.value = take_value(what + whose, purpose);
        };
        const auto initial = [&] {
            if (at_end()) return;
            if (!next_is_word("ic")) expected("ic= or the end of the line");
            ++at_;
            take(Token::Kind::equals, "'=' and the initial value");
            here(PartField::initial);
            part.initial = take_value("the initial value" + whose);
        };
        switch (part.kind) {
            case PartKind::resistor: value("the resistance", Purpose::resistance); break;
            case PartKind::capacitor:
                value("the capacitance", Purpose::capacitance);
                initial();
                break;
            case PartKind::inductor:
                value("the inductance");
                initial();
                break;
            case PartKind::wire: break;
            case PartKind::diode:
                here(PartField::model);
                if (!at_end()) part.model = take_name("the model" + whose);
                break;
            case PartKind::voltage_source:
            case PartKind::current_source: read_source(part, words); break;
            case PartKind::voltage_controlled_voltage:
            case PartKind::voltage_controlled_current:
                here(PartField::sense_first);
                part.sense_first = take_name("the first controlling node" + whose);
                here(PartField::sense_second);
                part.sense_second = take_name("the second controlling node" + whose);
                value("the gain");
                break;
            case PartKind::current_controlled_current:
            case PartKind::current_controlled_voltage:
                here(PartField::control);
                part.control = take_name("the controlling part" + whose);
                value("the gain");
                break;
        }
        expect_end("the description" + whose);

        if (const auto fault = detail::check_part(part, circuit_.options().allow_negative_resistance)) {
            const std::size_t index = fault->field == PartField::waveform && !words.waveform.empty()
                                          ? words.waveform[std::min(fault->index, words.waveform.size() - 1)]
                                          : words.field[static_cast<std::size_t>(fault->field)];
            give_up(list_.tokens[index], fault->kind, fault->text, fault->names);
        }
        const auto [place, is_new] = part_lines_.emplace(fold_name(part.name), name_token.line);
        if (!is_new)
            give_up(name_token, ErrorKind::duplicate_name,
                    "part name " + quote(part.name) + " is already used on line " + std::to_string(place->second),
                    {part.name});
        const std::string idle = detail::idle_part_warning(part);
        if (!idle.empty()) {
            const Token& second = list_.tokens[words.field[static_cast<std::size_t>(PartField::second)]];
            messages_.warning(second.line, second.offset, idle, {part.name});
        }
        part_tokens_.push_back(statement_.first);
        circuit_.add(std::move(part));
    }

    void read_source(Part& part, PartWords& words) {
        const auto here = [&](PartField field) { words.field[static_cast<std::size_t>(field)] = at_; };
        const std::string whose = " of " + part.name;
        const bool dc = next_is_word("dc");
        if (dc) ++at_;
        if (dc || next_is_number()) {
            here(PartField::dc);
            part.source.dc = take_value("the value" + whose);
        }
        if (next_is_word("ac")) {
            ++at_;
            here(PartField::ac_magnitude);
            part.source.ac_magnitude = take_value("the ac magnitude" + whose);
            if (next_is_number()) {
                here(PartField::ac_phase);
                part.source.ac_phase = take_value("the ac phase" + whose);
            }
        }
        if (at_end()) return;
        const Token& token = take_word("a value, dc, ac, sin, pulse, exp or pwl");
        const std::string shape = fold_name(token.text);
        if (shape != "sin" && shape != "pulse" && shape != "exp" && shape != "pwl") {
            --at_;
            expected(dc || part.source.dc ? "ac, sin, pulse, exp or pwl" : "a value, dc, ac, sin, pulse, exp or pwl");
        }
        here(PartField::waveform);
        read_waveform(part, words, shape);
    }

    void read_waveform(Part& part, PartWords& words, const std::string& shape) {
        std::vector<double> numbers;
        take(Token::Kind::open, "'('");
        for (int depth = 1; depth > 0;) {
            if (next_is(Token::Kind::comma)) {
                ++at_;
            } else if (next_is(Token::Kind::open)) {
                ++at_;
                ++depth;
            } else if (next_is(Token::Kind::close)) {
                ++at_;
                --depth;
            } else {
                words.waveform.push_back(at_);
                const bool frequency = shape == "sin" && numbers.size() == 2;
                numbers.push_back(take_value("a number or ')'", frequency ? Purpose::frequency : Purpose::plain));
            }
        }
        const auto between = [&](std::size_t least, std::size_t most, const char* what) {
            if (numbers.size() >= least && numbers.size() <= most) return;
            const Token& place = numbers.size() > most ? list_.tokens[words.waveform[most]] : list_.tokens[at_ - 1];
            give_up(place, ErrorKind::syntax,
                    shape + " needs " + what + ", got " + std::to_string(numbers.size()) +
                        (numbers.size() == 1 ? " number" : " numbers"));
        };
        const auto number = [&](std::size_t i) { return i < numbers.size() ? numbers[i] : 0.0; };
        const auto optional = [&](std::size_t i) {
            return i < numbers.size() ? std::optional<double>(numbers[i]) : std::nullopt;
        };
        if (shape == "sin") {
            between(3, 6, "offset, amplitude, frequency and at most delay, damping and phase");
            part.source.waveform = SineWave{number(0), number(1), number(2), number(3), number(4), number(5)};
        } else if (shape == "pulse") {
            between(2, 7, "low, high and at most delay, rise, fall, width and period");
            part.source.waveform =
                PulseWave{number(0), number(1), number(2), number(3), number(4), optional(5), optional(6)};
        } else if (shape == "exp") {
            between(2, 6, "low, high and at most delay1, tau1, delay2 and tau2");
            part.source.waveform = ExponentialWave{number(0), number(1), number(2), number(3), optional(4), optional(5)};
        } else {
            if (numbers.empty() || numbers.size() % 2 != 0)
                give_up(list_.tokens[at_ - 1], ErrorKind::syntax,
                        "pwl needs pairs of time and value, got " + std::to_string(numbers.size()) +
                            (numbers.size() == 1 ? " number" : " numbers"));
            PiecewiseLinearWave wave;
            wave.points.reserve(numbers.size() / 2);
            for (std::size_t i = 0; i < numbers.size(); i += 2) wave.points.emplace_back(numbers[i], numbers[i + 1]);
            part.source.waveform = std::move(wave);
        }
    }

    void check_parts_together() {
        for (std::size_t i = 0; i < circuit_.parts().size(); ++i) {
            const Part& part = circuit_.parts()[i];
            const auto fault = detail::check_references(circuit_, part);
            // Do not complain about the absence of something that is there but has an error of its own.
            if (!fault || broken_parts_.count(fold_name(part.control)) != 0) continue;
            if (!part.model.empty() && model_names_.count(fold_name(part.model)) != 0) continue;
            const Token& token = list_.tokens[part_tokens_[i]];
            messages_.error(token.line, token.offset, fault->kind, fault->text, fault->names);
        }
    }

    // ---- analyses and output -------------------------------------------------------------------------------------

    void read_request() {
        const std::string directive = fold_name(keyword().text);
        if (directive == ".op") {
            expect_end(".op");
            circuit_.add_analysis(OperatingPointRequest{});
        } else if (directive == ".dc") {
            DcSweep sweep;
            sweep.inner = read_axis();
            if (!at_end()) sweep.outer = read_axis();
            expect_end("the second sweep");
            add_analysis(sweep, {sweep.inner.part, sweep.outer ? sweep.outer->part : ""});
        } else if (directive == ".ac") {
            AcSweep sweep;
            const Token& spacing = take_word("dec, oct or lin");
            const std::string word = fold_name(spacing.text);
            if (word == "dec") sweep.spacing = AcSweep::Spacing::decade;
            else if (word == "oct") sweep.spacing = AcSweep::Spacing::octave;
            else if (word == "lin") sweep.spacing = AcSweep::Spacing::linear;
            else give_up(spacing, ErrorKind::syntax, "expected dec, oct or lin, got " + shown(spacing));
            sweep.count = take_count("the number of points, a whole number of at least 1");
            sweep.start = take_value("the first frequency", Purpose::frequency);
            sweep.stop = take_value("the last frequency", Purpose::frequency);
            expect_end("the last frequency");
            add_analysis(sweep, {});
        } else if (directive == ".tran") {
            TransientRun run;
            run.step = take_value("the print step");
            run.stop = take_value("the stop time");
            if (next_is_number()) run.start = take_value("the start time");
            if (next_is_word("uic")) {
                ++at_;
                run.use_initial = true;
            }
            expect_end("the description of the analysis");
            add_analysis(run, {});
        } else if (directive == ".print") {
            if (at_end()) expected("something to print, such as v(out) or i(R1)");
            while (!at_end()) read_quantity();
        } else {
            read_placement();
        }
    }

    DcSweep::Axis read_axis() {
        DcSweep::Axis axis;
        axis.part = take_name("the name of the part to be swept");
        const Part* part = circuit_.find(axis.part);
        const bool resistor = part != nullptr && part->kind == PartKind::resistor;
        if (part != nullptr) axis.part = part->name;
        const Purpose purpose = resistor ? Purpose::resistance : Purpose::plain;
        axis.start = take_value("the first value of the sweep", purpose);
        axis.stop = take_value("the last value of the sweep", purpose);
        axis.step = take_value("the step of the sweep", purpose);
        return axis;
    }

    void add_analysis(const Analysis& analysis, const std::vector<std::string>& parts) {
        for (const std::string& part : parts) {
            if (broken_parts_.count(fold_name(part)) != 0) return;
        }
        report(keyword(), detail::check_analysis(circuit_, analysis));
        circuit_.add_analysis(analysis);
    }

    void read_quantity() {
        const Token& letter = take_word("v(...), i(...) or p(...)");
        const std::string word = fold_name(letter.text);
        if (word != "v" && word != "i" && word != "p") {
            --at_;
            expected("v(node), v(node,node), i(part) or p(part)");
        }
        take(Token::Kind::open, "'('");
        Quantity quantity;
        const Token& first = next_or_last();
        if (word == "v") {
            quantity = Quantity::voltage(node_in_first_spelling(take_name("the name of a node")));
            if (next_is(Token::Kind::comma)) {
                ++at_;
                quantity.second = node_in_first_spelling(take_name("the name of the second node"));
            }
        } else {
            std::string name = take_name("the name of a part");
            if (const Part* part = circuit_.find(name)) name = part->name;
            quantity = word == "i" ? Quantity::current(name) : Quantity::power(name);
        }
        take(Token::Kind::close, "')'");
        if (const auto fault = detail::check_output(circuit_, quantity)) {
            // A part with an error of its own is not missing, and its nodes may be the ones that were not found.
            const bool consequence = word == "v" ? !broken_parts_.empty() : broken_parts_.count(fold_name(quantity.first)) != 0;
            if (!consequence) messages_.error(first.line, first.offset, fault->kind, fault->text, fault->names);
            return;
        }
        circuit_.add_output(std::move(quantity));
    }

    std::string node_in_first_spelling(const std::string& name) const {
        return is_reference(name) ? "0" : circuit_.find_node(name).value_or(name);
    }

    void read_placement() {
        const Token& name_token = next_or_last();
        const std::string name = take_name("the name of a part");
        std::array<int, 4> numbers{};
        for (int& number : numbers) {
            const Token& token = take_word("four whole numbers for the position");
            const std::string_view text = token.text;
            const std::from_chars_result read = std::from_chars(text.data(), text.data() + text.size(), number);
            constexpr int farthest = 1'000'000;
            if (read.ec != std::errc() || read.ptr != text.data() + text.size() || number < -farthest || number > farthest)
                give_up(token, ErrorKind::invalid_value,
                        "expected a whole number from -1000000 to 1000000, got " + shown(token));
        }
        expect_end("the position");
        if (broken_parts_.count(fold_name(name)) != 0) return;
        const Part* found = circuit_.find(name);
        if (found == nullptr)
            give_up(name_token, ErrorKind::unknown_name, "the part " + quote(name) + " does not exist", {name});
        if (found->placement)
            give_up(name_token, ErrorKind::duplicate_name, "the part " + quote(name) + " already has a position", {name});
        Part part = *found;
        part.placement = Placement{numbers[0], numbers[1], numbers[2], numbers[3]};
        circuit_.replace(name, std::move(part));
    }

    // ---- rounds --------------------------------------------------------------------------------------------------

    static bool is_directive(const Token& token) { return token.kind == Token::Kind::word && token.text[0] == '.'; }

    template <class Work>
    void each_directive(const std::vector<std::string_view>& directives, Work work) {
        for (const Statement& statement : list_.statements) {
            statement_ = statement;
            at_ = statement.first + 1;
            if (!is_directive(keyword()) || statement.unreadable) continue;
            const std::string folded = fold_name(keyword().text);
            if (std::find(directives.begin(), directives.end(), folded) == directives.end()) continue;
            try {
                work();
            } catch (const StatementGivenUp&) {  // already reported
            }
        }
    }

    void refuse_unknown_directives() {
        constexpr std::array<std::string_view, 11> known = {".op",      ".dc",   ".ac",    ".tran",  ".print", ".model",
                                                            ".options", ".temp", ".title", ".place", ".param"};
        for (const Statement& statement : list_.statements) {
            const Token& word = list_.tokens[statement.first];
            if (!is_directive(word)) continue;
            if (std::find(known.begin(), known.end(), fold_name(word.text)) != known.end()) continue;
            messages_.error(word.line, word.offset, ErrorKind::syntax,
                            "unknown directive " + shown(word) +
                                "; known are .op .dc .ac .tran .print .model .param .options .temp .title .place .end");
        }
    }

    ReadLimits limits_;
    std::vector<std::string_view> lines_;
    MessageList messages_;
    StatementList list_;
    Circuit circuit_;

    Statement statement_{};
    std::size_t at_ = 0;

    std::unordered_map<std::string, Parameter> parameters_;
    std::vector<Parameter*> unresolved_;
    std::unordered_map<std::string, std::size_t> part_lines_;
    std::vector<std::size_t> part_tokens_;            // the name of circuit_.parts()[i]
    std::unordered_set<std::string> broken_parts_;    // parts whose description has an error
    std::unordered_set<std::string> model_names_;     // the same for models, including the good ones
    std::size_t title_line_ = 0;
    std::size_t temperature_line_ = 0;
};

}  // namespace

ReadResult read_netlist(std::string_view text, const ReadLimits& limits) { return Reader(text, limits).run(); }

}  // namespace nodewise
