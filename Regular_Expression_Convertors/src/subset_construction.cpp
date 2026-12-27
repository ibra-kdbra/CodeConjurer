#include <algorithm>
#include <cstdint>
#include <vector>

#include "automaton_access.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"

namespace regauto {
namespace {

/// Remembers sets of states and gives each distinct set a number. The members of all sets lie in one array.
class SetStore {
public:
    explicit SetStore(const Limits& limits) : limits_(limits), slots_(64, 0) {}

    std::size_t size() const { return begins_.size() - 1; }
    const StateId* begin(std::size_t set) const { return members_.data() + begins_[set]; }
    const StateId* end(std::size_t set) const { return members_.data() + begins_[set + 1]; }

    /// The number of a sorted set, new or old.
    StateId insert(const std::vector<StateId>& set) {
        std::uint64_t hash = 0xCBF29CE484222325u ^ set.size();
        for (StateId member : set) {
            hash = (hash ^ member) * 0x9E3779B97F4A7C15u;
            hash ^= hash >> 32;
        }
        std::size_t slot = hash & (slots_.size() - 1);
        for (; slots_[slot] != 0; slot = (slot + 1) & (slots_.size() - 1)) {
            const std::size_t candidate = slots_[slot] - 1;
            if (hashes_[candidate] == hash && std::equal(begin(candidate), end(candidate), set.begin(), set.end()))
                return static_cast<StateId>(candidate);
        }

        if (size() >= state_cap(limits_)) states_exceeded("DFA", limits_);
        if (set.size() > limits_.max_set_memory / sizeof(StateId) - members_.size())
            throw Error(ErrorKind::memory_limit, "the subset construction needs more memory than the limit of " +
                                                     std::to_string(limits_.max_set_memory / (1024 * 1024)) + " MiB");
        members_.insert(members_.end(), set.begin(), set.end());
        begins_.push_back(members_.size());
        hashes_.push_back(hash);
        slots_[slot] = static_cast<std::uint32_t>(size());
        const auto number = static_cast<StateId>(size() - 1);
        if (size() * 2 > slots_.size()) grow();
        return number;
    }

private:
    void grow() {
        std::vector<std::uint32_t> larger(slots_.size() * 2, 0);
        for (std::size_t set = 0; set < size(); ++set) {
            std::size_t slot = hashes_[set] & (larger.size() - 1);
            while (larger[slot] != 0) slot = (slot + 1) & (larger.size() - 1);
            larger[slot] = static_cast<std::uint32_t>(set + 1);
        }
        slots_ = std::move(larger);
    }

    const Limits& limits_;
    std::vector<StateId> members_;
    std::vector<std::size_t> begins_{0};
    std::vector<std::uint64_t> hashes_;
    std::vector<std::uint32_t> slots_; // set number + 1, or 0; the size is a power of two
};

/// A set of states of the source automaton is represented by the members that matter: those that accept or read a
/// symbol on a way to acceptance. The others only pass on what their epsilon moves reach, and leaving them out keeps
/// sets small and makes more of them equal.
class SubsetConstruction {
public:
    SubsetConstruction(const Automaton& source, const Limits& limits)
        : source_(source), limits_(limits), productive_(productive_states(source)), matters_(source.state_count()),
          round_of_(source.state_count(), 0), known_set_(source.state_count(), unknown),
          targets_(source.alphabet().size()), sets_(limits) {
        for (StateId state = 0; state < source.state_count(); ++state) {
            bool matters = source.accepting(state);
            for (Edge edge : source.edges(state))
                matters = matters || (edge.on != epsilon && productive_[edge.to]);
            matters_[state] = matters;
        }
        find_shortcuts();
    }

    Automaton run() {
        std::vector<bool> accepting;
        std::vector<Transition> transitions;
        set_reached_from({source_.start()});
        for (StateId from = 0; from < sets_.size(); ++from) {
            bool accepts = false;
            touched_.clear();
            for (const StateId* member = sets_.begin(from); member != sets_.end(from); ++member) {
                accepts = accepts || source_.accepting(*member);
                for (Edge edge : source_.edges(*member)) {
                    if (edge.on == epsilon || !productive_[edge.to]) continue;
                    if (targets_[edge.on].empty()) touched_.push_back(edge.on);
                    targets_[edge.on].push_back(shortcut_[edge.to]);
                }
            }
            accepting.push_back(accepts);
            std::sort(touched_.begin(), touched_.end());
            for (ClassId on : touched_) {
                if (transitions.size() >= limits_.max_transitions) transitions_exceeded("DFA", limits_);
                transitions.push_back({from, on, set_reached_from(targets_[on])});
                targets_[on].clear();
            }
        }
        // New sets were numbered in the order in which they were found, which is breadth-first.
        return AutomatonAccess::make(AutomatonKind::dfa, source_.alphabet(), 0, std::move(accepting),
                                     std::move(transitions));
    }

private:
    static constexpr StateId unknown = 0xFFFFFFFF;

    /// A state that does nothing but one epsilon move can be replaced by the target of that move. This makes the
    /// ends of all alternatives of a union the same state, so that their common future is explored only once.
    void find_shortcuts() {
        const std::size_t count = source_.state_count();
        shortcut_.assign(count, unknown);
        const auto only_move = [&](StateId state) {
            StateId target = unknown;
            if (matters_[state]) return unknown;
            for (Edge edge : source_.edges(state)) {
                if (edge.on != epsilon || !productive_[edge.to]) continue;
                if (target != unknown) return unknown;
                target = edge.to;
            }
            return target;
        };
        std::vector<StateId> path;
        std::vector<bool> on_path(count, false);
        for (StateId first = 0; first < count; ++first) {
            StateId state = first;
            path.clear();
            while (shortcut_[state] == unknown && !on_path[state]) {
                path.push_back(state);
                on_path[state] = true;
                const StateId next = only_move(state);
                if (next == unknown) break;
                state = next;
            }
            const StateId end = shortcut_[state] == unknown ? state : shortcut_[state];
            for (StateId passed : path) {
                shortcut_[passed] = end;
                on_path[passed] = false;
            }
        }
    }

    /// The number of the set that consists of `seeds` and everything their epsilon moves reach.
    StateId set_reached_from(const std::vector<StateId>& seeds) {
        // Many symbols often lead to the same single state; its set is only computed once.
        const bool single = std::all_of(seeds.begin(), seeds.end(), [&](StateId s) { return s == seeds.front(); });
        if (single && known_set_[seeds.front()] != unknown) return known_set_[seeds.front()];

        ++round_;
        todo_.clear();
        members_.clear();
        const auto visit = [this](StateId state) {
            if (round_of_[state] == round_) return;
            round_of_[state] = round_;
            todo_.push_back(state);
            if (matters_[state]) members_.push_back(state);
        };
        for (StateId seed : seeds) visit(seed);
        while (!todo_.empty()) {
            const StateId state = todo_.back();
            todo_.pop_back();
            for (Edge edge : source_.edges(state)) {
                if (edge.on != epsilon) break; // epsilon moves come first
                if (productive_[edge.to]) visit(edge.to);
            }
        }
        std::sort(members_.begin(), members_.end());
        const StateId set = sets_.insert(members_);
        if (single) known_set_[seeds.front()] = set;
        return set;
    }

    const Automaton& source_;
    const Limits& limits_;
    std::vector<bool> productive_;
    std::vector<bool> matters_;
    std::vector<StateId> shortcut_;
    std::vector<std::size_t> round_of_; // when a state was last visited
    std::size_t round_ = 0;
    std::vector<StateId> known_set_;             // the set reached from this state alone
    std::vector<std::vector<StateId>> targets_;  // of the set being expanded, by symbol class
    std::vector<ClassId> touched_;               // classes with targets
    std::vector<StateId> todo_;
    std::vector<StateId> members_;
    SetStore sets_;
};

} // namespace

Automaton determinize(const Automaton& automaton, const Limits& limits) {
    return SubsetConstruction(automaton, limits).run();
}

} // namespace regauto
