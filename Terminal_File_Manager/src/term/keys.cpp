#include "term/keys.hpp"

#include "term/text.hpp"

namespace term {
namespace {

constexpr std::string_view paste_end = "\x1b[201~";

std::optional<Key::Name> name_of_letter(char letter) {
    switch (letter) {
        case 'A': return Key::Name::up;
        case 'B': return Key::Name::down;
        case 'C': return Key::Name::right;
        case 'D': return Key::Name::left;
        case 'H': return Key::Name::home;
        case 'F': return Key::Name::end;
        default: return std::nullopt;
    }
}

std::optional<Key::Name> name_of_number(int number) {
    switch (number) {
        case 1:
        case 7: return Key::Name::home;
        case 2: return Key::Name::insert;
        case 3: return Key::Name::erase;
        case 4:
        case 8: return Key::Name::end;
        case 5: return Key::Name::page_up;
        case 6: return Key::Name::page_down;
        default: return std::nullopt;
    }
}

int function_key(int number) {
    if (number >= 11 && number <= 15) return number - 10;
    if (number >= 17 && number <= 21) return number - 11;
    if (number == 23 || number == 24) return number - 12;
    return 0;
}

// True if the bytes at `at` may still become one character when more arrive.
bool is_unfinished_character(std::string_view bytes, std::size_t at) {
    const auto first = static_cast<unsigned char>(bytes[at]);
    const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC2 ? 2 : 1;
    if (at + length <= bytes.size()) return false;
    for (std::size_t index = at + 1; index < bytes.size(); ++index) {
        if ((static_cast<unsigned char>(bytes[index]) & 0xC0) != 0x80) return false;
    }
    return true;
}

}  // namespace

void KeyDecoder::add(Key::Name name, std::string text, int number) {
    keys_.push_back(Key{name, std::move(text), number});
}

void KeyDecoder::feed(std::string_view bytes) {
    pending_ += bytes;
    read_pending(false);
}

std::optional<Key> KeyDecoder::next() {
    if (keys_.empty()) return std::nullopt;
    Key key = std::move(keys_.front());
    keys_.pop_front();
    return key;
}

int KeyDecoder::patience() const {
    if (pasting_) return pasted_.empty() && pending_.empty() ? -1 : 1000;
    return pending_.empty() ? -1 : 25;
}

void KeyDecoder::give_up() {
    if (pasting_ && pasted_.empty() && pending_ == "\x1b") {
        pasting_ = false;  // the key Esc after a pause
        pending_.clear();
        return;
    }
    if (pasting_) {
        // The beginning of the mark at the end may have arrived and must not be torn apart, unless nothing else is there.
        const std::size_t begin = pending_.rfind('\x1b');
        const std::string tail = begin == std::string::npos ? std::string() : pending_.substr(begin);
        const bool may_be_mark = paste_end.substr(0, tail.size()) == tail && !(begin == 0 && pasted_.empty());
        const std::size_t kept = may_be_mark ? tail.size() : 0;
        pasted_.append(pending_, 0, pending_.size() - kept);
        pending_.erase(0, pending_.size() - kept);
        add(Key::Name::paste, std::move(pasted_));
        pasted_.clear();
        return;
    }
    read_pending(true);
}

void KeyDecoder::read_pending(bool complete) {
    std::size_t at = 0;
    while (at < pending_.size()) {
        if (pasting_) {
            const std::size_t end = pending_.find(paste_end, at);
            if (end == std::string::npos) {
                // The end mark itself may arrive in two parts, so its possible beginning stays.
                const std::size_t kept = std::min(pending_.size() - at, paste_end.size() - 1);
                pasted_.append(pending_, at, pending_.size() - at - kept);
                at = pending_.size() - kept;
                break;
            }
            pasted_.append(pending_, at, end - at);
            at = end + paste_end.size();
            pasting_ = false;
            add(Key::Name::paste, std::move(pasted_));
            pasted_.clear();
            continue;
        }

        const char byte = pending_[at];
        if (byte == '\x1b') {
            pending_.erase(0, at);
            at = read_sequence(complete);
            if (at == 0) return;
            continue;
        }
        if (byte == '\r' || byte == '\n') {
            add(Key::Name::enter);
        } else if (byte == '\t') {
            add(Key::Name::tab);
        } else if (byte == '\x7f' || byte == '\b') {
            add(Key::Name::backspace);
        } else if (byte > 0 && byte < 0x1b) {
            add(Key::Name::control, std::string(1, static_cast<char>(byte + 'a' - 1)));
        } else if (byte < 0 || byte >= 0x20) {
            if (!complete && is_unfinished_character(pending_, at)) break;
            const CodePoint point = decode(pending_, at);
            add(Key::Name::character, pending_.substr(at, point.length));
            at += point.length;
            continue;
        }
        ++at;
    }
    pending_.erase(0, at);
}

// Reads the sequence at the start of `pending_` and returns its length, 0 if its end has not arrived yet.
std::size_t KeyDecoder::read_sequence(bool complete) {
    const std::size_t size = pending_.size();
    if (size == 1) {
        if (!complete) return 0;
        add(Key::Name::escape);
        return 1;
    }

    const char kind = pending_[1];
    if (kind != '[' && kind != 'O') {
        add(Key::Name::escape);  // Esc and then another key, typed quickly
        return 1;
    }
    if (size == 2) {
        if (!complete) return 0;
        add(Key::Name::escape);
        return 1;
    }
    if (kind == 'O') {
        const char letter = pending_[2];
        if (const auto name = name_of_letter(letter)) {
            add(*name);
        } else if (letter >= 'P' && letter <= 'S') {
            add(Key::Name::function, {}, letter - 'P' + 1);
        } else if (letter == 'M') {
            add(Key::Name::enter);  // the number pad
        }
        return 3;
    }
    if (pending_[2] == '[') {  // the Linux console: ESC [ [ A for F1
        if (size == 3) return complete ? 3 : 0;
        if (pending_[3] >= 'A' && pending_[3] <= 'E') add(Key::Name::function, {}, pending_[3] - 'A' + 1);
        return 4;
    }

    std::size_t end = 2;
    while (end < size && pending_[end] >= 0x20 && pending_[end] < 0x40) ++end;
    if (end == size) return complete ? size : 0;

    int number = 0;
    for (std::size_t index = 2; index < end && pending_[index] >= '0' && pending_[index] <= '9' && number < 1000; ++index) {
        number = number * 10 + (pending_[index] - '0');
    }
    const char last = pending_[end];
    if (last == '~') {
        if (number == 200) {
            pasting_ = true;
        } else if (const auto name = name_of_number(number)) {
            add(*name);
        } else if (const int function = function_key(number)) {
            add(Key::Name::function, {}, function);
        }
    } else if (const auto name = name_of_letter(last)) {
        add(*name);
    } else if (last >= 'P' && last <= 'S') {
        add(Key::Name::function, {}, last - 'P' + 1);
    }
    // A byte that cannot end a sequence is not swallowed with it.
    return last >= 0x40 && last < 0x7f ? end + 1 : end;
}

}  // namespace term
