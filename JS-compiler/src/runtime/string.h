#pragma once

#include "runtime/heap.h"

#include <string>
#include <string_view>

namespace jsteps {

// Longest string of a script, in 16 bit units.
constexpr std::uint32_t kMaxStringLength = std::uint32_t{1} << 28;
// Units of longer texts get memory of their own instead of a place behind the
// cell, because the size of a cell has only 32 bits.
constexpr std::uint32_t kLongText = std::uint32_t{1} << 20;

// Text of 16 bit units. A sum of strings first only remembers its two parts; the
// units are written one after the other when somebody wants to see them. So
// adding many small pieces to a text costs time in proportion to its length.
struct String : Cell {
    explicit String(std::uint32_t count) : Cell(CellKind::String), length(count) {}
    ~String();

    std::uint32_t length;
    std::uint32_t hash = 0;           // of atoms, and of others once it was needed
    const char16_t* units = nullptr;  // behind this cell or in memory of its own, null for a sum
    bool ownsUnits = false;
    String* left = nullptr;  // parts of a sum
    String* right = nullptr;

    // The units; joins the parts of a sum first.
    std::u16string_view view(Heap& heap) {
        if (units == nullptr) {
            flatten(heap);
        }
        return {units, length};
    }

private:
    void flatten(Heap& heap);
};

String* makeString(Heap& heap, std::u16string_view units);
String* makeString(Heap& heap, std::string_view utf8);
// Room for `length` units that the caller fills at `out`.
String* makeString(Heap& heap, std::uint32_t length, char16_t*& out);
// The length of the sum must have been checked.
String* joinStrings(Heap& heap, String* left, String* right);

std::uint32_t hashOf(std::u16string_view text);

}  // namespace jsteps
