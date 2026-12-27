#include "base/numbers.h"
#include "base/unicode.h"
#include "runtime/library.h"
#include "runtime/operations.h"
#include "runtime/text_builder.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

// String and its methods. Search values are always texts.

namespace jsteps {

namespace {

using View = std::u16string_view;

Value textValue(Runtime& runtime, View units) {
    return Value::of(units.size() == 1 ? runtime.character(units[0]) : makeString(runtime.heap, units));
}

Value textValue(TextBuilder& text) { return Value::of(text.finish()); }

// `this` as text. It lives at least as long as the call. An object can notice
// each conversion, so there must be only one.
String* thisString(Runtime& runtime, const NativeCall& call, std::string_view function) {
    if (call.self.isNullish()) {
        runtime.raise(ErrorType::Type,
                      "String.prototype." + std::string(function) + " called on null or undefined");
    }
    return toText(runtime, call.self);
}

View thisText(Runtime& runtime, const NativeCall& call, std::string_view function) {
    return thisString(runtime, call, function)->view(runtime.heap);
}

[[noreturn]] void raiseTooLong(Runtime& runtime) { runtime.raise(ErrorType::Range, "Invalid string length"); }

// ------------------------------------------------------------- constructor

Value stringConstructor(Runtime& runtime, NativeCall& call) {
    const Value text = Value::of(call.count == 0 ? runtime.names.empty : toText(runtime, call[0]));
    return call.constructing ? toObject(runtime, text) : text;
}

Value fromCharCode(Runtime& runtime, NativeCall& call) {
    TextBuilder units(runtime);
    for (std::uint32_t i = 0; i < call.count; ++i) {
        units.add(static_cast<char16_t>(toUint32(toNumber(runtime, call.arguments[i]))));
    }
    return textValue(units);
}

Value fromCodePoint(Runtime& runtime, NativeCall& call) {
    TextBuilder units(runtime);
    for (std::uint32_t i = 0; i < call.count; ++i) {
        const double code = toNumber(runtime, call.arguments[i]);
        if (!(code >= 0 && code <= 0x10FFFF && code == std::floor(code))) {
            runtime.raise(ErrorType::Range, "Invalid code point " + numberToText(code));
        }
        std::u16string character;
        appendUtf16(character, static_cast<char32_t>(code));
        units.add(character);
    }
    return textValue(units);
}

Value stringValueOf(Runtime& runtime, NativeCall& call) {
    Value value = call.self;
    if (value.isObject() && value.object()->kind == CellKind::Wrapper) {
        value = static_cast<Wrapper*>(value.object())->primitive;
    }
    if (!value.isString()) {
        runtime.raise(ErrorType::Type, "String.prototype.valueOf requires that 'this' be a String");
    }
    return value;
}

// --------------------------------------------------------- single characters

Value charAt(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "charAt");
    const double at = toWhole(runtime, call[0]);
    return at < 0 || at >= static_cast<double>(text.size()) ? Value::of(runtime.names.empty)
                                                             : textValue(runtime, text.substr(static_cast<std::size_t>(at), 1));
}

Value at(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "at");
    const auto length = static_cast<double>(text.size());
    double place = toWhole(runtime, call[0]);
    place = place < 0 ? place + length : place;
    return place < 0 || place >= length ? Value() : textValue(runtime, text.substr(static_cast<std::size_t>(place), 1));
}

Value charCodeAt(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "charCodeAt");
    const double at = toWhole(runtime, call[0]);
    return Value::number(at < 0 || at >= static_cast<double>(text.size()) ? std::numeric_limits<double>::quiet_NaN()
                                                                           : text[static_cast<std::size_t>(at)]);
}

Value codePointAt(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "codePointAt");
    const double at = toWhole(runtime, call[0]);
    if (at < 0 || at >= static_cast<double>(text.size())) {
        return Value();
    }
    auto place = static_cast<std::size_t>(at);
    return Value::number(nextCodePoint(text, place));
}

// ------------------------------------------------------------------ search

// Position of `wanted` in `text`, both between iterators, or the length of the
// text. The time grows with the sum of the lengths and not with their product.
template <class Iterator>
std::size_t findLong(Runtime& runtime, Iterator text, std::size_t length, Iterator wanted, std::size_t count) {
    // borders[i]: how much of the start is also the end of the first i + 1 units.
    runtime.heap.check(count * sizeof(std::uint32_t));
    std::vector<std::uint32_t> borders(count);
    const auto extend = [&](std::uint32_t same, char16_t unit) {
        while (same > 0 && wanted[same] != unit) {
            same = borders[same - 1];
        }
        return wanted[same] == unit ? same + 1 : 0;
    };
    for (std::size_t i = 1; i < count; ++i) {
        borders[i] = extend(borders[i - 1], wanted[i]);
    }
    std::uint32_t same = 0;
    for (std::size_t i = 0; i < length; ++i) {
        same = extend(same, text[i]);
        if (same == count) {
            return i + 1 - count;
        }
    }
    return length;
}

// For short texts the simple way is the fastest.
constexpr std::size_t kShortSearch = 64;

// First place at or behind `from`, or npos.
std::size_t findText(Runtime& runtime, View text, View wanted, std::size_t from) {
    if (wanted.size() <= kShortSearch || from > text.size() || wanted.size() > text.size() - from) {
        return text.find(wanted, from);
    }
    const View rest = text.substr(from);
    const std::size_t found = findLong(runtime, rest.begin(), rest.size(), wanted.begin(), wanted.size());
    return found == rest.size() ? View::npos : from + found;
}

// Last place at or before `from`, or npos.
std::size_t findLastText(Runtime& runtime, View text, View wanted, std::size_t from) {
    if (wanted.size() <= kShortSearch || wanted.size() > text.size()) {
        return text.rfind(wanted, from);
    }
    const View front = text.substr(0, std::min(from, text.size() - wanted.size()) + wanted.size());
    const std::size_t found = findLong(runtime, front.rbegin(), front.size(), wanted.rbegin(), wanted.size());
    return found == front.size() ? View::npos : front.size() - found - wanted.size();
}

Value indexOf(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "indexOf");
    const View wanted = toUnits(runtime, call[0]);
    const double from = std::max(toWhole(runtime, call[1]), 0.0);
    const std::size_t found =
        findText(runtime, text, wanted, static_cast<std::size_t>(std::min(from, static_cast<double>(text.size()))));
    return Value::number(found == View::npos ? -1 : static_cast<double>(found));
}

Value lastIndexOf(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "lastIndexOf");
    const View wanted = toUnits(runtime, call[0]);
    const double given = toNumber(runtime, call[1]);
    const auto length = static_cast<double>(text.size());
    const double from = std::isnan(given) ? length : std::min(std::max(std::trunc(given), 0.0), length);
    const std::size_t found = findLastText(runtime, text, wanted, static_cast<std::size_t>(from));
    return Value::number(found == View::npos ? -1 : static_cast<double>(found));
}

Value includes(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "includes");
    const View wanted = toUnits(runtime, call[0]);
    const double from = std::min(std::max(toWhole(runtime, call[1]), 0.0), static_cast<double>(text.size()));
    return Value::boolean(findText(runtime, text, wanted, static_cast<std::size_t>(from)) != View::npos);
}

Value startsWith(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "startsWith");
    const View wanted = toUnits(runtime, call[0]);
    const double from = std::min(std::max(toWhole(runtime, call[1]), 0.0), static_cast<double>(text.size()));
    return Value::boolean(text.substr(static_cast<std::size_t>(from), wanted.size()) == wanted);
}

Value endsWith(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "endsWith");
    const View wanted = toUnits(runtime, call[0]);
    const auto length = static_cast<double>(text.size());
    const double end = call[1].isUndefined() ? length : std::min(std::max(toWhole(runtime, call[1]), 0.0), length);
    const View front = text.substr(0, static_cast<std::size_t>(end));
    return Value::boolean(front.size() >= wanted.size() && front.substr(front.size() - wanted.size()) == wanted);
}

// ------------------------------------------------------------------- parts

Value slice(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "slice");
    const auto length = static_cast<double>(text.size());
    const double from = toPlace(runtime, call[0], length, 0);
    const double to = toPlace(runtime, call[1], length, length);
    return textValue(runtime, from >= to ? View() : text.substr(static_cast<std::size_t>(from),
                                                                static_cast<std::size_t>(to - from)));
}

Value substring(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "substring");
    const auto length = static_cast<double>(text.size());
    const double first = std::min(std::max(toWhole(runtime, call[0]), 0.0), length);
    const double second =
        call[1].isUndefined() ? length : std::min(std::max(toWhole(runtime, call[1]), 0.0), length);
    const double from = std::min(first, second);
    return textValue(runtime, text.substr(static_cast<std::size_t>(from),
                                          static_cast<std::size_t>(std::max(first, second) - from)));
}

Value split(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "split");
    const std::uint32_t limit = call[1].isUndefined() ? 0xFFFFFFFF : toUint32(toNumber(runtime, call[1]));
    const View separator = toUnits(runtime, call[0]);
    ArrayObject* parts = runtime.makeArray();
    if (limit == 0) {
        return Value::of(parts);
    }
    if (call[0].isUndefined()) {
        parts->append(runtime.heap, textValue(runtime, text));
        return Value::of(parts);
    }
    if (separator.empty()) {
        for (std::size_t i = 0; i < text.size() && i < limit; ++i) {
            parts->append(runtime.heap, Value::of(runtime.character(text[i])));
        }
        return Value::of(parts);
    }
    for (std::size_t from = 0; parts->length < limit;) {
        const std::size_t found = findText(runtime, text, separator, from);
        parts->append(runtime.heap,
                      textValue(runtime, text.substr(from, found == View::npos ? found : found - from)));
        if (found == View::npos) {
            break;
        }
        from = found + separator.size();
    }
    return Value::of(parts);
}

template <bool front, bool back>
Value trim(Runtime& runtime, NativeCall& call) {
    return textValue(runtime, trimmed(thisText(runtime, call, "trim"), front, back));
}

// ----------------------------------------------------------------- changes

// Letters up to U+00FF. The only ones whose capital lies outside of this range
// are handled one by one.
Value toUpperCase(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "toUpperCase");
    TextBuilder out(runtime);
    for (const char16_t unit : text) {
        if ((unit >= u'a' && unit <= u'z') || (unit >= 0xE0 && unit <= 0xFE && unit != 0xF7)) {
            out.add(static_cast<char16_t>(unit - 0x20));
        } else if (unit == 0xDF) {
            out.add(u"SS");
        } else {
            out.add(unit == 0xFF ? u'\u0178' : unit == 0xB5 ? u'\u039C' : unit);
        }
    }
    return textValue(out);
}

Value toLowerCase(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "toLowerCase");
    char16_t* out = nullptr;
    String* result = makeString(runtime.heap, static_cast<std::uint32_t>(text.size()), out);
    for (const char16_t unit : text) {
        const bool isCapital = (unit >= u'A' && unit <= u'Z') || (unit >= 0xC0 && unit <= 0xDE && unit != 0xD7);
        *out++ = isCapital ? static_cast<char16_t>(unit + 0x20) : unit == 0x178 ? u'\u00FF' : unit;
    }
    return Value::of(result);
}

Value repeat(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, "repeat");
    const double count = toWhole(runtime, call[0]);
    if (count < 0 || std::isinf(count)) {
        runtime.raise(ErrorType::Range, "Invalid count value: " + numberToText(count));
    }
    if (text.empty()) {
        return Value::of(runtime.names.empty);
    }
    const double length = count * static_cast<double>(text.size());
    if (length > kMaxStringLength) {
        raiseTooLong(runtime);
    }
    char16_t* out = nullptr;
    String* result = makeString(runtime.heap, static_cast<std::uint32_t>(length), out);
    for (double i = 0; i < count; ++i) {
        out = std::copy(text.begin(), text.end(), out);
    }
    return Value::of(result);
}

template <bool atStart>
Value pad(Runtime& runtime, NativeCall& call) {
    const View text = thisText(runtime, call, atStart ? "padStart" : "padEnd");
    const double length = toWhole(runtime, call[0]);
    if (length <= static_cast<double>(text.size())) {
        return textValue(runtime, text);
    }
    const View filler = call[1].isUndefined() ? View(u" ") : toUnits(runtime, call[1]);
    if (filler.empty()) {
        return textValue(runtime, text);
    }
    if (length > kMaxStringLength) {
        raiseTooLong(runtime);
    }
    char16_t* out = nullptr;
    String* result = makeString(runtime.heap, static_cast<std::uint32_t>(length), out);
    const std::size_t missing = static_cast<std::size_t>(length) - text.size();
    if (!atStart) {
        out = std::copy(text.begin(), text.end(), out);
    }
    for (std::size_t i = 0; i < missing; ++i) {
        *out++ = filler[i % filler.size()];
    }
    if (atStart) {
        std::copy(text.begin(), text.end(), out);
    }
    return Value::of(result);
}

Value concat(Runtime& runtime, NativeCall& call) {
    String* result = thisString(runtime, call, "concat");
    for (std::uint32_t i = 0; i < call.count; ++i) {
        result = concatenate(runtime, result, toText(runtime, call.arguments[i]));
    }
    return Value::of(result);
}

// Puts in what stands for $$, $&, $` and $' in a replacement.
void addReplacement(TextBuilder& out, View replacement, View text, std::size_t at, std::size_t length) {
    for (std::size_t i = 0; i < replacement.size(); ++i) {
        const char16_t next = replacement[i] == u'$' && i + 1 < replacement.size() ? replacement[i + 1] : u'\0';
        switch (next) {
            case u'$': out.add(u'$'); break;
            case u'&': out.add(text.substr(at, length)); break;
            case u'`': out.add(text.substr(0, at)); break;
            case u'\'': out.add(text.substr(at + length)); break;
            default: out.add(replacement[i]); continue;
        }
        ++i;
    }
}

template <bool all>
Value replace(Runtime& runtime, NativeCall& call) {
    String* const whole = thisString(runtime, call, all ? "replaceAll" : "replace");
    const View text = whole->view(runtime.heap);
    const View wanted = toUnits(runtime, call[0]);
    const bool isFunction = isCallable(call[1]);
    const View replacement = isFunction ? View() : toUnits(runtime, call[1]);
    TextBuilder out(runtime);
    std::size_t done = 0;
    const std::size_t step = std::max<std::size_t>(wanted.size(), 1);
    for (std::size_t at = findText(runtime, text, wanted, 0); at != View::npos;
         at = findText(runtime, text, wanted, at + step)) {
        out.add(text.substr(done, at - done));
        if (isFunction) {
            const KeepScope round(runtime.heap);
            const Value match = Value::of(makeString(runtime.heap, wanted));
            const Value result =
                runtime.call(call[1], Value(), {match, Value::number(static_cast<double>(at)), Value::of(whole)});
            out.add(toUnits(runtime, result));
        } else {
            addReplacement(out, replacement, text, at, wanted.size());
        }
        done = at + wanted.size();
        if (!all || at == text.size()) {
            break;
        }
    }
    out.add(text.substr(done));
    return textValue(out);
}

}  // namespace

void installStrings(Runtime& runtime) {
    runtime.stringPrototype = runtime.makeObject();
    addFunctions(runtime, runtime.stringPrototype,
                 {{"at", at, 1},
                  {"charAt", charAt, 1},
                  {"charCodeAt", charCodeAt, 1},
                  {"codePointAt", codePointAt, 1},
                  {"concat", concat, 1},
                  {"endsWith", endsWith, 1},
                  {"includes", includes, 1},
                  {"indexOf", indexOf, 1},
                  {"lastIndexOf", lastIndexOf, 1},
                  {"padEnd", pad<false>, 1},
                  {"padStart", pad<true>, 1},
                  {"repeat", repeat, 1},
                  {"replace", replace<false>, 2},
                  {"replaceAll", replace<true>, 2},
                  {"slice", slice, 2},
                  {"split", split, 2},
                  {"startsWith", startsWith, 1},
                  {"substring", substring, 2},
                  {"toLowerCase", toLowerCase, 0},
                  {"toString", stringValueOf, 0},
                  {"toUpperCase", toUpperCase, 0},
                  {"trim", trim<true, true>, 0},
                  {"trimEnd", trim<false, true>, 0},
                  {"trimStart", trim<true, false>, 0},
                  {"valueOf", stringValueOf, 0}});
    Object* string = addConstructor(runtime, "String", stringConstructor, 1, runtime.stringPrototype);
    addFunctions(runtime, string, {{"fromCharCode", fromCharCode, 1}, {"fromCodePoint", fromCodePoint, 1}});
}

}  // namespace jsteps
