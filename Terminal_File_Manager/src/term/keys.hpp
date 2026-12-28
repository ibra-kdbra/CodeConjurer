// Turns the bytes a terminal sends into keys.
#pragma once

#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace term {

struct Key {
    enum class Name {
        character,  // something printable; `text` holds its bytes
        control,    // Ctrl with a letter; `text` holds the small letter
        paste,      // text that was pasted in one go, in `text`
        enter,
        tab,
        backspace,
        escape,
        up,
        down,
        left,
        right,
        home,
        end,
        page_up,
        page_down,
        insert,
        erase,  // the key "Delete"
        function,  // F1 to F12; `number` says which
    };
    Name name = Name::character;
    std::string text;
    int number = 0;

    bool is(char c) const { return name == Name::character && text.size() == 1 && text[0] == c; }
    bool is_control(char c) const { return name == Name::control && text.size() == 1 && text[0] == c; }
};

class KeyDecoder {
public:
    void feed(std::string_view bytes);
    std::optional<Key> next();

    // The beginning of a sequence has arrived, and it is open whether more follows: the key Esc sends the same byte with
    // which all sequences begin. Returns how many milliseconds it is worth to wait, or -1 if nothing is pending.
    int patience() const;
    // Nothing more has arrived in that time: what is there is taken for what it is. The part of a pasted text that has
    // arrived is a key of its own. If the rest comes after a pause, as over a bad connection, it is still pasted text and
    // no commands. Should the mark at its end be lost, the key Esc ends this state.
    void give_up();

private:
    void read_pending(bool complete);
    std::size_t read_sequence(bool complete);
    void add(Key::Name name, std::string text = {}, int number = 0);

    std::string pending_;
    std::string pasted_;
    bool pasting_ = false;
    std::deque<Key> keys_;
};

}  // namespace term
