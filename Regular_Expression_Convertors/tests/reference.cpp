#include "reference.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace reference {
namespace {

unsigned pick(std::mt19937& random, unsigned count) { return static_cast<unsigned>(random() % count); }

/// Positions behind all parts of the word that begin at one of `starts` and that the tree describes. Bit i stands for
/// position i.
std::uint32_t ends(const Tree& tree, const std::u32string& word, std::uint32_t starts) {
    switch (tree.kind) {
    case Tree::Kind::empty_word: return starts;
    case Tree::Kind::letter_set: {
        std::uint32_t result = 0;
        for (std::size_t i = 0; i < word.size(); ++i) {
            const std::size_t letter = letters.find(word[i]);
            if ((starts >> i & 1) != 0 && (tree.set >> letter & 1) != 0) result |= 2u << i;
        }
        return result;
    }
    case Tree::Kind::sequence:
        for (const TreePtr& child : tree.children) starts = ends(*child, word, starts);
        return starts;
    case Tree::Kind::choice: {
        std::uint32_t result = 0;
        for (const TreePtr& child : tree.children) result |= ends(*child, word, starts);
        return result;
    }
    case Tree::Kind::repetition: {
        for (unsigned i = 0; i < tree.min; ++i) starts = ends(*tree.children[0], word, starts);
        std::uint32_t result = starts;
        if (tree.max == Tree::endless) {
            // Going on from every position reached so far, until that adds nothing.
            for (std::uint32_t before = 0; result != before;) {
                before = result;
                result |= ends(*tree.children[0], word, before);
            }
            return result;
        }
        for (unsigned i = tree.min; i < tree.max; ++i) {
            starts = ends(*tree.children[0], word, starts);
            result |= starts;
        }
        return result;
    }
    }
    return 0;
}

std::string print_set(unsigned set, std::mt19937* random, bool shared) {
    // By members (the last letter is never named), or by what is missing.
    const unsigned named = 3;
    const bool complement = (set & 4) != 0;
    const unsigned listed = complement ? ~set & named : set;
    const std::string both = random && pick(*random, 2) ? "p-q" : random && pick(*random, 2) ? "qpq" : "pq";
    const std::string text = listed == 1 ? "p" : listed == 2 ? "q" : listed == 3 ? both : "";
    if (complement) return listed == 0 ? (shared ? "[^z]" : ".") : "[^" + text + "]";
    if (listed == 0) return R"([^\d\D])";
    if (listed == 3 || shared || !random) return listed == 3 ? "[" + text + "]" : text;
    switch (pick(*random, 6)) {
    case 0: return "[" + text + "]";
    case 1: return listed == 1 ? R"(\x70)" : R"(\u{71})";
    default: return text;
    }
}

enum Level { choice_level, sequence_level, repetition_level };

std::string print(const Tree& tree, Level level, std::mt19937* random, bool shared) {
    std::string text;
    Level own = repetition_level;
    switch (tree.kind) {
    case Tree::Kind::empty_word: text = random && !shared && pick(*random, 2) ? "ε" : "()"; break;
    case Tree::Kind::letter_set: text = print_set(tree.set, random, shared); break;
    case Tree::Kind::sequence:
        own = sequence_level;
        for (const TreePtr& child : tree.children) text += print(*child, repetition_level, random, shared);
        break;
    case Tree::Kind::choice:
        own = choice_level;
        for (const TreePtr& child : tree.children)
            text += (text.empty() ? "" : "|") + print(*child, sequence_level, random, shared);
        break;
    case Tree::Kind::repetition: {
        text = print(*tree.children[0], repetition_level, random, shared);
        // std::regex takes a second sign as a lazy quantifier or an error.
        if (shared && tree.children[0]->kind == Tree::Kind::repetition) text = "(" + text + ")";
        const std::string min = std::to_string(tree.min);
        const bool sign = !random || pick(*random, 4) != 0;
        if (tree.max == Tree::endless)
            text += sign && tree.min == 0 ? "*" : sign && tree.min == 1 ? "+" : "{" + min + ",}";
        else if (tree.max == 1 && tree.min == 0 && sign)
            text += "?";
        else if (tree.max == tree.min && sign)
            text += "{" + min + "}";
        else
            text += "{" + min + "," + std::to_string(tree.max) + "}";
        break;
    }
    }
    if (own < level || (random && pick(*random, 10) == 0)) return "(" + text + ")";
    return text;
}

using StateSet = std::set<unsigned>;

/// An NFA without epsilon moves, as plain containers.
struct Machine {
    std::vector<std::map<std::size_t, StateSet>> moves; // by state and letter
    StateSet starts;
    StateSet accepting;
};

Machine reversed(const Machine& machine) {
    Machine result;
    result.moves.resize(machine.moves.size());
    for (unsigned from = 0; from < machine.moves.size(); ++from)
        for (const auto& [letter, targets] : machine.moves[from])
            for (unsigned to : targets) result.moves[to][letter].insert(from);
    result.starts = machine.accepting;
    result.accepting = machine.starts;
    return result;
}

Machine determinized(const Machine& machine, std::size_t letter_count) {
    Machine result;
    std::map<StateSet, unsigned> numbers{{machine.starts, 0}};
    std::vector<StateSet> sets{machine.starts};
    result.starts = {0};
    for (unsigned i = 0; i < sets.size(); ++i) {
        const StateSet current = sets[i];
        result.moves.emplace_back();
        for (unsigned state : current)
            if (machine.accepting.count(state) != 0) result.accepting.insert(i);
        for (std::size_t letter = 0; letter < letter_count; ++letter) {
            StateSet next;
            for (unsigned state : current) {
                const auto found = machine.moves[state].find(letter);
                if (found != machine.moves[state].end()) next.insert(found->second.begin(), found->second.end());
            }
            const auto [entry, is_new] = numbers.emplace(next, static_cast<unsigned>(sets.size()));
            if (is_new) sets.push_back(next);
            result.moves[i][letter] = {entry->second};
        }
    }
    return result;
}

} // namespace

TreePtr random_tree(std::mt19937& random, unsigned size, const TreeOptions& options) {
    auto tree = std::make_shared<Tree>();
    if (size <= 1) {
        if (pick(random, 12) == 0) {
            tree->kind = Tree::Kind::empty_word;
            return tree;
        }
        tree->kind = Tree::Kind::letter_set;
        // Mostly single letters; sets of all shapes, the empty one included, from time to time.
        tree->set = options.sets && pick(random, 4) == 0 ? pick(random, 8) : 1 + pick(random, 2);
        return tree;
    }
    const unsigned shape = pick(random, 10);
    if (shape < 4 && size >= 3) {
        tree->kind = Tree::Kind::sequence;
    } else if (shape < 7 && size >= 3) {
        tree->kind = Tree::Kind::choice;
    } else {
        tree->kind = Tree::Kind::repetition;
        const unsigned form = pick(random, options.counts ? 6 : options.plus_and_optional ? 4 : 2);
        tree->min = form == 2 ? 1 : 0;
        tree->max = form == 3 ? 1 : Tree::endless;
        if (form >= 4) {
            tree->min = pick(random, 4);
            tree->max = form == 4 ? tree->min + pick(random, 3) : Tree::endless;
        }
        tree->children.push_back(random_tree(random, size - 1, options));
        return tree;
    }
    unsigned rest = size - 1;
    while (rest > 0 || tree->children.size() < 2) {
        const unsigned part = std::max(1u, tree->children.empty() ? 1 + pick(random, std::max(1u, rest - 1)) : rest);
        const unsigned taken = tree->children.empty() || pick(random, 2) ? part : std::max(1u, part / 2);
        tree->children.push_back(random_tree(random, taken, options));
        rest -= std::min(rest, taken);
    }
    return tree;
}

unsigned repetition_depth(const Tree& tree) {
    unsigned deepest = 0;
    for (const TreePtr& child : tree.children) deepest = std::max(deepest, repetition_depth(*child));
    return deepest + (tree.kind == Tree::Kind::repetition ? 1 : 0);
}

bool matches(const Tree& tree, const std::u32string& word) { return (ends(tree, word, 1) >> word.size() & 1) != 0; }

std::string print_standard(const Tree& tree, std::mt19937* random, bool shared) {
    return print(tree, choice_level, random, shared);
}

std::string print_textbook(const Tree& tree, std::mt19937& random) {
    std::string text;
    switch (tree.kind) {
    case Tree::Kind::empty_word: return pick(random, 2) ? "$" : "()";
    case Tree::Kind::letter_set: return tree.set == 1 ? "p" : "q";
    case Tree::Kind::sequence:
        for (const TreePtr& child : tree.children)
            text += (text.empty() || pick(random, 2) ? "" : ".") + print_textbook(*child, random);
        break;
    case Tree::Kind::choice:
        for (const TreePtr& child : tree.children)
            text += (text.empty() ? "" : pick(random, 2) ? "+" : "|") + print_textbook(*child, random);
        break;
    case Tree::Kind::repetition: return print_textbook(*tree.children[0], random) + "*";
    }
    return "(" + text + ")";
}

std::vector<std::u32string> all_words(std::size_t letter_count, std::size_t longest) {
    std::vector<std::u32string> words{U""};
    std::size_t begin = 0;
    for (std::size_t length = 1; length <= longest; ++length) {
        const std::size_t end = words.size();
        for (std::size_t i = begin; i < end; ++i)
            for (std::size_t letter = 0; letter < letter_count; ++letter) words.push_back(words[i] + letters[letter]);
        begin = end;
    }
    return words;
}

std::size_t minimal_size_by_reversal(const regauto::Automaton& automaton, std::size_t letter_count) {
    Machine machine;
    machine.moves.resize(automaton.state_count());
    machine.starts = {automaton.start()};
    for (regauto::StateId state : automaton.accepting_states()) machine.accepting.insert(state);
    for (regauto::StateId from = 0; from < automaton.state_count(); ++from)
        for (std::size_t letter = 0; letter < letter_count; ++letter)
            for (regauto::Edge edge : automaton.edges(from))
                if (automaton.alphabet()[edge.on].contains(letters[letter])) machine.moves[from][letter].insert(edge.to);

    // The second determinization may only see states that its input can reach, which determinized() guarantees.
    const Machine once = determinized(reversed(machine), letter_count);
    return determinized(reversed(once), letter_count).moves.size();
}

} // namespace reference
