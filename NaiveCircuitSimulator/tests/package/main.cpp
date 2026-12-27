#include <nodewise/circuit.hpp>
#include <nodewise/error.hpp>
#include <nodewise/netlist.hpp>
#include <nodewise/quantity.hpp>
#include <nodewise/simulate.hpp>
#include <nodewise/version.hpp>

int main() {
    nodewise::Circuit circuit;
    circuit.add(nodewise::voltage_source("V1", "a", "0", 12)).add(nodewise::resistor("R1", "a", "0", 5));
    const bool built = nodewise::operating_point(circuit).current("R1") == 2.4;
    const bool read = nodewise::read_netlist(nodewise::write_netlist(circuit)).circuit == circuit;
    return built && read ? 0 : 1;
}
