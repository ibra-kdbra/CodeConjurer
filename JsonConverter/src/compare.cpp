#include <jsonconverter/changes.hpp>
#include <jsonconverter/value.hpp>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace jsonconverter {

namespace {

bool equal_numbers(const Value& left, const Value& right) {
    if (left.is_floating() && right.is_floating()) {
        return left.as<double>() == right.as<double>();
    }
    // At least one is an integer, so equal numbers are both exact as a 64-bit integer. Converting
    // the integer to double instead would make 9007199254740993 equal to 9007199254740992.0.
    return left.try_as<std::int64_t>() == right.try_as<std::int64_t>() &&
           left.try_as<std::uint64_t>() == right.try_as<std::uint64_t>();
}

// Everything but the content of arrays and objects.
bool equal_at_surface(const Value& left, const Value& right) {
    if (left.is_number() && right.is_number()) {
        return equal_numbers(left, right);
    }
    if (left.kind() != right.kind()) {
        return false;
    }
    switch (left.kind()) {
        case Kind::boolean: return left.as<bool>() == right.as<bool>();
        case Kind::string: return left.as_string() == right.as_string();
        default: return true;
    }
}

// Walks through both values at the same time, with a list of open containers instead of recursion.
class Comparison {
public:
    // True if the values are equal. Otherwise path() leads to the first difference.
    bool run(const Value& left, const Value& right) {
        if (!enter(left, right)) {
            return false;
        }
        while (!open_.empty()) {
            Open& last = open_.back();
            const bool same = last.left->is_array() ? next_item(last) : next_member(last);
            if (!same) {
                return false;
            }
        }
        return true;
    }

    std::string path() const {
        std::string result;
        for (const Open& open : open_) {
            result += open.name != nullptr ? path_part(*open.name) : path_part(std::to_string(open.index));
        }
        return result;
    }

private:
    struct Open {
        const Value* left;
        const Value* right;
        std::size_t next = 0;
        Object::const_iterator next_member{};
        // The place that is being compared.
        std::size_t index = 0;
        const std::string* name = nullptr;
    };

    bool enter(const Value& left, const Value& right) {
        if (!equal_at_surface(left, right)) {
            return false;
        }
        if (left.is_array()) {
            open_.push_back({&left, &right});
        } else if (left.is_object()) {
            open_.push_back({&left, &right, 0, left.as_object().begin()});
        }
        return true;
    }

    bool next_item(Open& last) {
        const Array& left = last.left->as_array();
        const Array& right = last.right->as_array();
        last.index = last.next++;
        if (last.index >= left.size() || last.index >= right.size()) {
            const bool same = left.size() == right.size();
            if (same) {
                open_.pop_back();
            }
            return same;
        }
        return enter(left[last.index], right[last.index]);
    }

    bool next_member(Open& last) {
        const Object& left = last.left->as_object();
        const Object& right = last.right->as_object();
        if (last.next_member != left.end()) {
            const Member& member = *last.next_member++;
            last.name = &member.name();
            const Value* const other = right.find(member.name());
            return other != nullptr && enter(member.value(), *other);
        }
        if (left.size() != right.size()) {
            // All members of `left` are in `right`, which has at least one more.
            const auto extra = std::find_if(right.begin(), right.end(),
                                            [&left](const Member& member) { return !left.contains(member.name()); });
            last.name = &extra->name();
            return false;
        }
        open_.pop_back();
        return true;
    }

    std::vector<Open> open_;
};

}  // namespace

bool operator==(const Value& left, const Value& right) { return Comparison().run(left, right); }

bool operator==(const Array& left, const Array& right) {
    return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin());
}

bool operator==(const Object& left, const Object& right) {
    return left.size() == right.size() && std::all_of(left.begin(), left.end(), [&right](const Member& member) {
               const Value* const other = right.find(member.name());
               return other != nullptr && member.value() == *other;
           });
}

std::optional<std::string> first_difference(const Value& left, const Value& right) {
    Comparison comparison;
    if (comparison.run(left, right)) {
        return std::nullopt;
    }
    return comparison.path();
}

void merge_patch(Value& target, Value patch) {
    // Pairs that still have to be merged. Members keep their address while others are added or
    // removed, so the pointers stay valid.
    struct Pair {
        Value* target;
        Value* patch;
    };
    std::vector<Pair> open{{&target, &patch}};
    while (!open.empty()) {
        const Pair pair = open.back();
        open.pop_back();
        if (!pair.patch->is_object()) {
            *pair.target = std::move(*pair.patch);
            continue;
        }
        if (!pair.target->is_object()) {
            *pair.target = Object();
        }
        Object& changes = pair.patch->as_object();
        Object& members = pair.target->as_object();
        const auto removes = [](const Member& change) { return change.value().is_null(); };
        if (std::any_of(changes.begin(), changes.end(), removes)) {
            // All at once: removing them one by one takes too long in a large object.
            members.erase_if([&changes](const Member& member) {
                const Value* const change = changes.find(member.name());
                return change != nullptr && change->is_null();
            });
        }
        for (auto& [name, change] : changes) {
            if (!change.is_null()) {
                open.push_back({&members[name], &change});
            }
        }
    }
}

}  // namespace jsonconverter
