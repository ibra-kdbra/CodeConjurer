#include "readable_names.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "isolated_worker.h"
#include "text.h"

#if defined(__has_include)
#if __has_include(<cxxabi.h>)
#include <cxxabi.h>
#define ABIDUMP_HAS_RUNTIME_DEMANGLER 1
#endif
#endif

namespace abidump {
namespace {

// Up to this limit a name is translated in this process: less than a millisecond and little stack.
constexpr std::uint64_t harmless = std::uint64_t{1} << 16;
// The same for systems on which no second process can be started.
constexpr std::uint64_t tolerable = std::uint64_t{1} << 24;

ReadableName unchanged(std::string_view name, NameStatus status) { return {std::string(name), status}; }

ReadableName translate(std::string_view name) {
#ifdef ABIDUMP_HAS_RUNTIME_DEMANGLER
    const std::string terminated(name);
    int status = 0;
    const std::unique_ptr<char, void (*)(void*)> text(abi::__cxa_demangle(terminated.c_str(), nullptr, nullptr, &status),
                                                      &std::free);
    if (status != 0 || text == nullptr) return unchanged(name, NameStatus::unknown);
    const std::size_t length = std::strlen(text.get());
    if (length > max_readable_length) return unchanged(name, NameStatus::refused);
    return {std::string(text.get(), length), NameStatus::readable};
#else
    return unchanged(name, NameStatus::unknown);
#endif
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

std::uint64_t capped_product(std::uint64_t a, std::uint64_t b) { return a != 0 && b > UINT64_MAX / a ? UINT64_MAX : a * b; }

}  // namespace

std::uint64_t expansion_limit(std::string_view mangled) {
    // The longest text for one character comes from `Ss`: 70 characters for std::string in full.
    std::uint64_t limit = capped_product(mangled.size(), 40);
    std::uint64_t repeated_names = 0;
    for (std::size_t i = 0; i + 1 < mangled.size(); ++i) {
        const char c = mangled[i], next = mangled[i + 1];
        // Constructors and destructors repeat the name of the class.
        if ((c == 'C' || c == 'D') && (is_digit(next) || next == 'I')) ++repeated_names;
    }
    limit += capped_product(repeated_names, mangled.size());
    for (std::size_t i = 0; i + 1 < mangled.size() && limit != UINT64_MAX; ++i) {
        const char c = mangled[i], next = mangled[i + 1];
        if (c == 'S' || c == 'T') {  // `S_`, `S1A_`, `T_`, `T0_`, `TL0__`
            std::size_t end = i + 1;
            while (end < mangled.size() && (is_digit(mangled[end]) || (mangled[end] >= 'A' && mangled[end] <= 'Z'))) ++end;
            if (end < mangled.size() && mangled[end] == '_') limit = capped_product(limit, 2);
        }
        // The expansion of a parameter pack repeats its pattern for each argument.
        if ((c == 'D' && next == 'p') || (c == 's' && (next == 'p' || next == 'P' || next == 'Z'))) {
            limit = capped_product(limit, mangled.size());
        }
    }
    return limit;
}

std::vector<ReadableName> make_readable(const std::vector<std::string_view>& names) {
    std::vector<ReadableName> results(names.size());
    std::vector<std::size_t> risky;
    for (std::size_t i = 0; i < names.size(); ++i) {
        // The runtime also translates the code of a type, so without this check a C function `f` would become `float`.
        if (!starts_with(names[i], "_Z")) {
            results[i] = unchanged(names[i], NameStatus::not_mangled);
        } else if (names[i].size() > max_mangled_length) {
            results[i] = unchanged(names[i], NameStatus::refused);
        } else if (expansion_limit(names[i]) <= harmless) {
            results[i] = translate(names[i]);
        } else {
            risky.push_back(i);
        }
    }
    if (risky.empty()) return results;

    std::vector<std::string_view> tasks;
    std::uint64_t input = 0;
    for (const std::size_t i : risky) {
        tasks.push_back(names[i]);
        input += names[i].size();
    }
    WorkLimits limits;
    // Real libraries stay far below; a file that wants more is made to fill the memory.
    limits.total_output = (std::uint64_t{64} << 20) + 32 * input;
    const auto answers = run_isolated(
        tasks.size(),
        [&](std::size_t i) {
            const ReadableName name = translate(tasks[i]);
            return static_cast<char>('0' + static_cast<int>(name.status)) + (name.status == NameStatus::readable ? name.text : "");
        },
        limits);
    for (std::size_t i = 0; i < risky.size(); ++i) {
        ReadableName& result = results[risky[i]];
        if (!answers) {
            result = expansion_limit(tasks[i]) <= tolerable ? translate(tasks[i]) : unchanged(tasks[i], NameStatus::refused);
        } else if (const auto& answer = (*answers)[i]; !answer || answer->empty()) {
            result = unchanged(tasks[i], NameStatus::refused);
        } else {
            const NameStatus status = static_cast<NameStatus>((*answer)[0] - '0');
            result = status == NameStatus::readable ? ReadableName{answer->substr(1), status} : unchanged(tasks[i], status);
        }
    }
    return results;
}

void NameBook::want(std::string_view name) {
    const std::string_view plain = without_version(name);
    if (names_.emplace(plain, ReadableName()).second) waiting_.push_back(plain);
}

void NameBook::resolve() {
    std::vector<ReadableName> results = make_readable(waiting_);
    for (std::size_t i = 0; i < waiting_.size(); ++i) {
        if (results[i].status == NameStatus::unknown) ++unknown_;
        if (results[i].status == NameStatus::refused) ++refused_;
        names_[waiting_[i]] = std::move(results[i]);
    }
    waiting_.clear();
}

std::string NameBook::readable(std::string_view name) const {
    const std::string_view plain = without_version(name);
    const auto found = names_.find(plain);
    if (found == names_.end()) return std::string(name);
    std::string text = found->second.text;
    text += name.substr(plain.size());
    return text;
}

std::size_t NameBook::readable_length(std::string_view name) const {
    const std::string_view plain = without_version(name);
    const auto found = names_.find(plain);
    return found == names_.end() ? name.size() : found->second.text.size() + (name.size() - plain.size());
}

NameStatus NameBook::status(std::string_view name) const {
    const auto found = names_.find(without_version(name));
    return found == names_.end() ? NameStatus::unknown : found->second.status;
}

// ---- parts of readable names ----------------------------------------------------------------------------------------

namespace {

/// Position behind the bracket that belongs to the one at `open`, or npos.
std::size_t behind_bracket(std::string_view text, std::size_t open) {
    std::size_t depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '(' || c == '<' || c == '[' || c == '{') ++depth;
        if (c == '>' && i > 0 && text[i - 1] == '-') continue;  // the arrow in `decltype (a->b)`
        if (c == ')' || c == '>' || c == ']' || c == '}') {
            if (--depth == 0) return i + 1;
        }
    }
    return std::string_view::npos;
}

bool is_identifier_character(char c) {
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || static_cast<unsigned char>(c) >= 0x80;
}

}  // namespace

std::string_view signature_of(std::string_view readable) {
    for (const std::string_view thunk : {"non-virtual thunk to ", "virtual thunk to ", "covariant return thunk to "}) {
        if (starts_with(readable, thunk)) readable.remove_prefix(thunk.size());
    }
    std::size_t start = 0;  // of the last name that is not inside brackets
    for (std::size_t i = 0; i < readable.size();) {
        const std::string_view rest = readable.substr(i);
        const bool begins_name = i == start;
        if (begins_name && starts_with(rest, "operator") && (rest.size() == 8 || !is_identifier_character(rest[8]))) {
            return rest;  // the characters behind it may be brackets
        }
        if (starts_with(rest, "::")) {
            i += 2;
            start = i;
            continue;
        }
        if (rest[0] == '(' || rest[0] == '<' || rest[0] == '[' || rest[0] == '{') {
            const std::size_t behind = behind_bracket(readable, i);
            if (behind == std::string_view::npos) break;
            if (rest[0] == '(') {
                // Either the parameters, which end the name, or a part of the way to it: `(anonymous namespace)::f()`,
                // `f(int) const::Local::g()`.
                std::size_t next = behind;
                for (const std::string_view word : {" const", " volatile", " &&", " &"}) {
                    if (starts_with(readable.substr(next), word)) next += word.size();
                }
                if (!starts_with(readable.substr(next), "::")) break;
                i = next;
                continue;
            }
            i = behind;
            continue;
        }
        ++i;
    }
    return readable.substr(start);
}

DestructorKind destructor_kind(std::string_view mangled, std::string_view readable) {
    const DestructorKind kind = destructor_ending(mangled);
    return kind != DestructorKind::none && starts_with(signature_of(readable), "~") ? kind : DestructorKind::none;
}

}  // namespace abidump
