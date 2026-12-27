#include <algorithm>
#include <numeric>
#include <unordered_set>
#include <vector>

#include "network.hpp"
#include "nodewise/simulate.hpp"
#include "text.hpp"

namespace nodewise {

namespace detail {

namespace {

// Sets of connected nodes. The reference is the last member.
class Groups {
public:
    explicit Groups(int nodes) : parent_(static_cast<std::size_t>(nodes) + 1), reference_(nodes) {
        std::iota(parent_.begin(), parent_.end(), 0);
    }

    int of(int node) {
        if (node == none) node = reference_;
        while (parent_[static_cast<std::size_t>(node)] != node) {
            int& parent = parent_[static_cast<std::size_t>(node)];
            parent = parent_[static_cast<std::size_t>(parent)];
            node = parent;
        }
        return node;
    }
    bool join(int a, int b) {  // false when they were together already
        a = of(a);
        b = of(b);
        parent_[static_cast<std::size_t>(a)] = b;
        return a != b;
    }
    bool has_reference(int node) { return of(node) == of(none); }

private:
    std::vector<int> parent_;
    int reference_;
};

// Parts whose current follows from something else than their own voltage.
bool only_pushes(const Element& element, bool at_rest) {
    switch (element.kind) {
        case PartKind::current_source:
        case PartKind::voltage_controlled_current:
        case PartKind::current_controlled_current: return true;
        case PartKind::capacitor: return at_rest;
        default: return false;
    }
}

// Parts that fix a voltage and accept any current.
bool fixes_voltage(const Element& element, bool at_rest) {
    if (element.current == none) return false;
    return element.kind != PartKind::inductor || at_rest;
}

// Whether a controlled source notices when the voltages of all nodes in one group rise together. Then the source may
// fix these voltages, and only the calculation can tell.
bool is_sensed(const Network& network, Groups& groups, int group) {
    return std::any_of(network.elements.begin(), network.elements.end(), [&](const Element& element) {
        if (element.kind != PartKind::voltage_controlled_voltage && element.kind != PartKind::voltage_controlled_current)
            return false;
        return (groups.of(element.sense_a) == group) != (groups.of(element.sense_b) == group);
    });
}

void check_paths(const Network& network, bool at_rest) {
    const int count = static_cast<int>(network.nodes.size());
    Groups conducting(count);
    Groups touching(count);
    for (const Element& element : network.elements) {
        touching.join(element.a, element.b);
        if (!only_pushes(element, at_rest)) conducting.join(element.a, element.b);
    }

    std::vector<std::string> floating;
    int stranded = none;  // the first node that is reached, but not by a conducting part
    std::unordered_set<int> groups;
    for (int node = 0; node < count; ++node) {
        if (conducting.has_reference(node)) continue;
        if (!touching.has_reference(node)) floating.push_back(network.nodes[static_cast<std::size_t>(node)]);
        else if (stranded == none && groups.insert(conducting.of(node)).second && !is_sensed(network, conducting, conducting.of(node)))
            stranded = node;
    }
    if (!floating.empty())
        throw Error(ErrorKind::floating_nodes,
                    (floating.size() == 1 ? "node " + list_names(floating) + " has" : "the nodes " + list_names(floating) + " have") +
                        " no connection to the reference node 0",
                    floating);
    if (stranded == none) return;

    std::vector<std::string> names;
    std::vector<std::string> parts;
    for (int node = 0; node < count; ++node) {
        if (conducting.of(node) == conducting.of(stranded)) names.push_back(network.nodes[static_cast<std::size_t>(node)]);
    }
    for (const Element& element : network.elements) {
        const bool from_inside = conducting.of(element.a) == conducting.of(stranded);
        const bool to_inside = conducting.of(element.b) == conducting.of(stranded);
        if (from_inside != to_inside) parts.push_back(element.part->name);
    }
    const std::string text = (names.size() == 1 ? "node " + list_names(names) + " is" : "the nodes " + list_names(names) + " are") +
                             " reached only through " + list_names(parts) + ", so there is no path for a constant current";
    names.insert(names.end(), parts.begin(), parts.end());
    throw Error(ErrorKind::no_current_path, text, names);
}

class LoopSearch {
public:
    LoopSearch(const Network& network, bool at_rest)
        : network_(network), groups_(static_cast<int>(network.nodes.size())) {
        for (const Element& element : network.elements) {
            if (element.control != none) controlling_.insert(element.control);
        }
        // Wires first: a loop of wires alone is then found as such.
        for (const bool wires : {true, false}) {
            for (const Element& element : network.elements) {
                if ((element.kind == PartKind::wire) != wires || !fixes_voltage(element, at_rest)) continue;
                if (groups_.join(element.a, element.b)) tree_.push_back(&element);
                else report(element);
            }
        }
    }

private:
    // `closing` connects two nodes that are connected in tree_ already; the way between them is the rest of the loop.
    // Any additional current around the loop changes nothing, so its size is undetermined. The exception is a loop
    // whose current controls a source: only the calculation can tell whether that source fixes the current.
    void report(const Element& closing) const {
        const std::size_t reference = network_.nodes.size();
        const auto index = [&](int node) { return node == none ? reference : static_cast<std::size_t>(node); };
        std::vector<std::vector<const Element*>> at_node(reference + 1);
        for (const Element* element : tree_) {
            at_node[index(element->a)].push_back(element);
            at_node[index(element->b)].push_back(element);
        }
        std::vector<const Element*> arrived_by(reference + 1, nullptr);
        std::vector<std::size_t> open = {index(closing.a)};
        for (std::size_t next = 0; next < open.size() && arrived_by[index(closing.b)] == nullptr; ++next) {
            for (const Element* element : at_node[open[next]]) {
                const std::size_t far = index(element->a) == open[next] ? index(element->b) : index(element->a);
                if (far == index(closing.a) || arrived_by[far] != nullptr) continue;
                arrived_by[far] = element;
                open.push_back(far);
            }
        }
        std::vector<const Element*> loop = {&closing};
        bool only_wires = closing.kind == PartKind::wire;
        for (std::size_t node = index(closing.b); node != index(closing.a);) {
            const Element* element = arrived_by[node];
            loop.push_back(element);
            only_wires = only_wires && element->kind == PartKind::wire;
            node = index(element->a) == node ? index(element->b) : index(element->a);
        }
        if (std::any_of(loop.begin(), loop.end(), [&](const Element* e) { return controlling_.count(e->current) != 0; })) return;
        std::sort(loop.begin(), loop.end());  // in the order of the circuit
        std::vector<std::string> names;
        for (const Element* element : loop) names.push_back(element->part->name);
        const std::string who = list_names(names) + (names.size() == 1 ? " forms" : " form");
        if (only_wires)
            throw Error(ErrorKind::wire_loop, who + " a loop of ideal wires, in which the current is not determined", names);
        throw Error(ErrorKind::source_loop, who + " a loop without resistance, in which the current is not determined", names);
    }

    const Network& network_;
    Groups groups_;
    std::vector<const Element*> tree_;
    std::unordered_set<int> controlling_;  // currents that control something
};

}  // namespace

void check_structure(const Network& network, bool at_rest) {
    if (network.elements.empty()) throw Error(ErrorKind::empty_circuit, "the circuit is empty: there is no part in it");
    if (!network.circuit.find_node("0"))
        throw Error(ErrorKind::no_reference, "there is no reference node; one node must have the name 0 (or gnd)");
    check_paths(network, at_rest);
    LoopSearch(network, at_rest);
}

}  // namespace detail

void check_structure(const Circuit& circuit, const Analysis& analysis) {
    const auto* run = std::get_if<TransientRun>(&analysis);
    detail::check_structure(detail::Network(circuit), run == nullptr || !run->use_initial);
}

}  // namespace nodewise
