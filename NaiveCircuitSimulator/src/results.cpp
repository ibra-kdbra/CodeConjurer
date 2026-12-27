#include <cmath>
#include <limits>

#include "equations.hpp"
#include "nodewise/simulate.hpp"
#include "text.hpp"

namespace nodewise {

using detail::quote;

OperatingPoint::OperatingPoint(std::vector<NodeResult> nodes, std::vector<PartResult> parts, Method method, int iterations)
    : nodes_(std::move(nodes)), parts_(std::move(parts)), method_(method), iterations_(iterations) {
    for (std::size_t i = 0; i < nodes_.size(); ++i) node_index_.emplace(fold_node(nodes_[i].name), i);
    for (std::size_t i = 0; i < parts_.size(); ++i) part_index_.emplace(fold_name(parts_[i].name), i);
}

const NodeResult& OperatingPoint::node_result(std::string_view node) const {
    static const NodeResult reference{"0"};
    const std::string folded = fold_node(node);
    if (folded == "0") return reference;
    const auto found = node_index_.find(folded);
    if (found == node_index_.end())
        throw Error(ErrorKind::unknown_name, "there is no node " + quote(node), {std::string(node)});
    return nodes_[found->second];
}

double OperatingPoint::voltage(std::string_view node) const { return node_result(node).voltage; }

double OperatingPoint::voltage(std::string_view node, std::string_view against) const {
    const NodeResult& a = node_result(node);
    const NodeResult& b = node_result(against);
    return detail::difference_without_noise({a.voltage, a.remainder}, {b.voltage, b.remainder}).hi;
}

const PartResult& OperatingPoint::part_result(std::string_view part) const {
    const auto found = part_index_.find(fold_name(part));
    if (found == part_index_.end())
        throw Error(ErrorKind::unknown_name, "there is no part " + quote(part), {std::string(part)});
    return parts_[found->second];
}

double OperatingPoint::value(const Quantity& quantity) const {
    switch (quantity.kind) {
        case Quantity::Kind::voltage:
            return quantity.second.empty() ? voltage(quantity.first) : voltage(quantity.first, quantity.second);
        case Quantity::Kind::current: return current(quantity.first);
        case Quantity::Kind::power: return power(quantity.first);
    }
    return 0;
}

double OperatingPoint::delivered_power() const {
    double sum = 0;
    for (const PartResult& part : parts_) sum -= std::fmin(part.power, 0);
    return sum;
}

double OperatingPoint::absorbed_power() const {
    double sum = 0;
    for (const PartResult& part : parts_) sum += std::fmax(part.power, 0);
    return sum;
}

template <class Number>
std::size_t BasicTable<Number>::index_of(std::string_view column) const {
    const std::string wanted = fold_name(column);
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (fold_name(columns[i].name) == wanted) return i;
    }
    throw Error(ErrorKind::unknown_name, "there is no column " + quote(column), {std::string(column)});
}

template <class Number>
std::vector<Number> BasicTable<Number>::column(std::string_view name) const {
    const std::size_t index = index_of(name);
    std::vector<Number> values;
    values.reserve(rows.size());
    for (const std::vector<Number>& row : rows) values.push_back(row[index]);
    return values;
}

template struct BasicTable<double>;
template struct BasicTable<std::complex<double>>;

double phase_degrees(std::complex<double> value) {
    if (value == 0.0) return 0;
    const double degrees = std::atan2(value.imag(), value.real()) * (180 / 3.14159265358979323846);
    return degrees <= -180 ? 180 : degrees;
}

double decibel(std::complex<double> value) {
    const double size = std::abs(value);
    return size > 0 ? 20 * std::log10(size) : -std::numeric_limits<double>::infinity();
}

}  // namespace nodewise
