// Uses the library to answer questions about identifiers of a small ticket system: does an identifier match, how large
// is the automaton behind it, and did a rewritten rule keep its meaning?

#include <iostream>

#include "regauto/regauto.hpp"

int main() {
    try {
        regauto::ParseOptions options;
        options.alphabet = regauto::SymbolSet::parse("A-Z0-9-");

        const regauto::Pattern rule("(BUG|TASK)-[1-9][0-9]{0,3}", options);
        const regauto::Automaton automaton = regauto::convert(rule, regauto::AutomatonKind::minimal_dfa);
        std::cout << "states: " << automaton.state_count() << "\n";
        for (const char* id : {"BUG-17", "TASK-0", "BUG-12345"})
            std::cout << id << ": " << (regauto::match(automaton, id) ? "valid" : "invalid") << "\n";

        const regauto::Pattern rewritten("(BUG|TASK)-[1-9][0-9]*", options);
        const regauto::Comparison comparison = regauto::compare(rule, rewritten);
        if (comparison)
            std::cout << "the rewritten rule means the same\n";
        else
            std::cout << "the rewritten rule differs, for example on " << regauto::quote_word(comparison.word) << "\n";

        regauto::Pattern("(BUG|TASK-1", options);
    } catch (const regauto::Error& error) {
        std::cout << regauto::describe(error, "(BUG|TASK-1") << "\n";
    }
}
