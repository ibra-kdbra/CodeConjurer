#include "factory_method.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <ostream>
#include <sstream>
#include <stdexcept>

namespace patterns::factory_method {

namespace {

/// A field in quotation marks if it has to be, so that a kind with a comma stays one field.
std::string csv_field(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
    std::string result = "\"";
    for (const char c : value) {
        if (c == '"') result += '"';
        result += c;
    }
    return result + '"';
}

/// Both classes that publish use this, so that a factory method that gives nothing is noticed.
void check(const std::unique_ptr<const TrainFormat>& format) {
    if (format == nullptr) throw std::logic_error("no format has been created");
    trace::say("the format \"", format->name(), "\" is created");
}

}  // namespace

void TableFormat::write(const Train& train, std::ostream& out) const {
    out << "number,kind,length,mass,axles,load\n";
    for (std::size_t number = 0; number < train.size(); ++number) {
        const train::Vehicle& vehicle = train.vehicle(number);
        const train::Model& model = vehicle.model();
        out << number << ',' << csv_field(model.kind) << ',' << model.length << ',' << vehicle.mass() << ','
            << model.axles << ',' << vehicle.load() << '\n';
    }
}

void SvgFormat::write(const Train& train, std::ostream& out) const {
    constexpr int gap = 1;  // between two vehicles
    constexpr int height = 4;
    const int gaps = train.size() < 2 ? 0 : static_cast<int>(train.size()) - 1;
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " << train.length() + gaps * gap << ' ' << height
        << "\" font-size=\"3\" text-anchor=\"middle\">\n";
    int left = 0;
    for (std::size_t number = 0; number < train.size(); ++number) {
        const int length = train.vehicle(number).model().length;
        out << "  <rect x=\"" << left << "\" width=\"" << length << "\" height=\"" << height << "\" fill=\""
            << (number == 0 ? "tan" : "lightgray") << "\"/>\n"
            << "  <text x=\"" << left + length / 2 << (length % 2 == 0 ? "" : ".5") << "\" y=\"3\">" << number
            << "</text>\n";
        left += length + gap;
    }
    out << "</svg>\n";
}

void Publisher::publish(const Train& train, std::ostream& out) {
    const std::unique_ptr<const TrainFormat> format = make_format();
    check(format);
    ++created_;
    format->write(train, out);
}

std::unique_ptr<const TrainFormat> NamedPublisher::make(const std::string& name) const {
    if (name == "text") return std::make_unique<DrawnFormat>();
    if (name == "csv") return std::make_unique<TableFormat>();
    if (name == "svg") return std::make_unique<SvgFormat>();
    throw InputError("unknown format " + text::quoted(name) + "; known are " + text::joined(known()));
}

void ThriftyPublisher::publish(const Train& train, std::ostream& out) {
    if (format_ == nullptr) {
        std::unique_ptr<const TrainFormat> format = maker_();
        check(format);
        format_ = std::move(format);
    }
    format_->write(train, out);
}

std::vector<Option> options() {
    return {Option::text("format", "NAME", "publish the train once: text, csv or svg; without it all four ways")};
}

void run(const Options& options, Console& console) {
    const Train train = train::example_train();
    if (options.given("format")) {
        NamedPublisher(options.text("format")).publish(train, console.out);
        return;
    }

    std::ostringstream table;
    TableFormat().write(train, table);
    console.out << table.str();

    const auto twice = [&](const char* who, auto& publisher) {
        std::ostringstream out;
        const trace::Step step("published twice, ", who, " decides");
        publisher.publish(train, out);
        publisher.publish(train, out);
        const bool same = out.str() == table.str() + table.str();
        console.out << text::padded(std::string(who) + " decides:", 29) << (same ? "this table" : "SOMETHING ELSE")
                    << " twice, " << text::counted(static_cast<std::size_t>(publisher.created()), "format")
                    << " created\n";
    };
    TablePublisher by_subclass;
    twice("a subclass", by_subclass);
    NamedPublisher by_name("csv");
    twice("a parameter", by_name);
    PublisherOf<TableFormat> by_template;
    twice("a template argument", by_template);
    ThriftyPublisher by_function([] { return std::make_unique<const TableFormat>(); });
    twice("a function, once,", by_function);
}

}  // namespace patterns::factory_method
