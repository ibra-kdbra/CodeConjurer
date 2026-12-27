#include <regauto/regauto.hpp>

#include <iostream>

int main() {
    const regauto::Automaton automaton =
        regauto::convert(regauto::Pattern("(p|q)*p"), regauto::AutomatonKind::minimal_dfa);
    std::cout << automaton.state_count() << " states\n";
    return regauto::match(automaton, "qqp") ? 0 : 1;
}
