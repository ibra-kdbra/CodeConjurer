#include "runtime/string.h"

#include "base/unicode.h"

#include <cstdlib>
#include <cstring>

namespace jsteps {

String::~String() {
    if (ownsUnits) {
        std::free(const_cast<char16_t*>(units));
    }
}

void String::flatten(Heap& heap) {
    heap.charge(length * sizeof(char16_t));
    auto* memory = static_cast<char16_t*>(std::malloc(length * sizeof(char16_t)));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    // The parts are written from the end to the start: sums mostly grow to the
    // right, and so the list of waiting parts stays short.
    char16_t* end = memory + length;
    std::vector<const String*> waiting{left, right};
    while (!waiting.empty()) {
        const String* part = waiting.back();
        waiting.pop_back();
        if (part->units == nullptr) {
            waiting.push_back(part->left);
            waiting.push_back(part->right);
        } else {
            end -= part->length;
            std::memcpy(end, part->units, part->length * sizeof(char16_t));
        }
    }
    units = memory;
    ownsUnits = true;
    left = right = nullptr;
}

String* makeString(Heap& heap, std::uint32_t length, char16_t*& out) {
    if (length > kLongText) {
        auto* text = heap.make<String>(0, length);
        heap.charge(length * sizeof(char16_t));
        out = static_cast<char16_t*>(std::malloc(length * sizeof(char16_t)));
        if (out == nullptr) {
            heap.discharge(length * sizeof(char16_t));
            text->length = 0;
            throw std::bad_alloc();
        }
        text->units = out;
        text->ownsUnits = true;
        return text;
    }
    auto* text = heap.make<String>(length * sizeof(char16_t), length);
    out = reinterpret_cast<char16_t*>(text + 1);
    text->units = out;
    return text;
}

String* makeString(Heap& heap, std::u16string_view units) {
    char16_t* out = nullptr;
    String* text = makeString(heap, static_cast<std::uint32_t>(units.size()), out);
    if (!units.empty()) {
        std::memcpy(out, units.data(), units.size() * sizeof(char16_t));
    }
    return text;
}

String* makeString(Heap& heap, std::string_view utf8) { return makeString(heap, toUtf16(utf8)); }

String* joinStrings(Heap& heap, String* left, String* right) {
    if (left->length == 0) {
        return right;
    }
    if (right->length == 0) {
        return left;
    }
    const std::uint32_t length = left->length + right->length;
    constexpr std::uint32_t kShort = 32;
    if (length <= kShort) {
        const std::u16string_view first = left->view(heap);
        const std::u16string_view second = right->view(heap);
        char16_t* out = nullptr;
        String* text = makeString(heap, length, out);
        std::memcpy(out, first.data(), first.size() * sizeof(char16_t));
        std::memcpy(out + first.size(), second.data(), second.size() * sizeof(char16_t));
        return text;
    }
    auto* text = heap.make<String>(0, length);
    text->left = left;
    text->right = right;
    return text;
}

std::uint32_t hashOf(std::u16string_view text) {
    std::uint32_t hash = 2166136261u;
    for (const char16_t unit : text) {
        hash = (hash ^ unit) * 16777619u;
    }
    hash ^= hash >> 15;
    return hash == 0 ? 1 : hash;
}

}  // namespace jsteps
