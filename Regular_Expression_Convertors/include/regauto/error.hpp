#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace regauto {

/// Everything that can go wrong, in one list. `is_limit` tells the last group from the rest.
enum class ErrorKind {
    // The text cannot be read.
    invalid_utf8,

    // The expression is malformed.
    empty_expression,
    empty_alternative,
    nothing_to_repeat,
    nothing_to_join,
    unclosed_group,
    unopened_group,
    unclosed_class,
    empty_class,
    bad_range,
    reversed_range,
    unclosed_repetition,
    bad_repetition,
    reversed_repetition,
    unknown_escape,
    bad_code_point,
    trailing_backslash,
    needs_escape,
    outside_alphabet,

    // The library was asked for something that has no answer.
    empty_alphabet,
    alphabet_mismatch,
    invalid_automaton,
    unsuitable_automaton,
    alphabet_too_large,

    // A resource limit was reached, see `Limits`.
    repetition_limit,
    expression_limit,
    state_limit,
    transition_limit,
    memory_limit,
};

/// True for the kinds that go away when a limit is raised.
bool is_limit(ErrorKind kind) noexcept;

/// The only exception type thrown by the library (apart from std::bad_alloc).
///
/// what() is one sentence without the position. Errors about a text carry the position; errors about automata do not.
class Error : public std::runtime_error {
public:
    /// Where in the text. `character` counts code points from 1, `byte` counts bytes from 0.
    struct Position {
        std::size_t character;
        std::size_t byte;
    };

    Error(ErrorKind kind, const std::string& message, std::optional<Position> position = std::nullopt,
          std::string hint = {});

    ErrorKind kind() const noexcept { return kind_; }
    const std::optional<Position>& position() const noexcept { return position_; }
    /// Advice how to write it instead; may be empty.
    const std::string& hint() const noexcept { return hint_; }

private:
    ErrorKind kind_;
    std::optional<Position> position_;
    std::string hint_;
};

/// Message, position, the text with a marker below the position, and the hint, as several lines.
/// Unprintable characters of `text` are escaped, and long texts are cut around the position.
std::string describe(const Error& error, std::string_view text);

} // namespace regauto
