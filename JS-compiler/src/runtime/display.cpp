#include "runtime/display.h"

#include "base/numbers.h"
#include "base/unicode.h"
#include "runtime/operations.h"
#include "runtime/text_builder.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace jsteps {

namespace {

// Text in the kind of quotes that needs the fewest escapes.
void addQuoted(TextBuilder& out, std::u16string_view units) {
    constexpr std::size_t kLongest = 10000;
    const std::size_t hidden = units.size() - std::min(units.size(), kLongest);
    units = units.substr(0, kLongest);
    const auto has = [&](char16_t unit) { return units.find(unit) != std::u16string_view::npos; };
    const char16_t quote = !has(u'\'') ? u'\'' : !has(u'"') ? u'"' : !has(u'`') && units.find(u"${") == units.npos ? u'`' : u'\'';
    const auto addHex = [&](char32_t code, int shift, const char* digits) {
        for (; shift >= 0; shift -= 4) {
            out.add(static_cast<char16_t>(digits[(code >> shift) & 15]));
        }
    };
    out.add(quote);
    for (std::size_t at = 0; at < units.size();) {
        const std::size_t start = at;
        const char32_t c = nextCodePoint(units, at);
        if (c == quote || c == '\\') {
            out.add(u'\\');
            out.add(static_cast<char16_t>(c));
        } else if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
            switch (c) {
                case '\b': out.add(u"\\b"); break;
                case '\t': out.add(u"\\t"); break;
                case '\n': out.add(u"\\n"); break;
                case '\f': out.add(u"\\f"); break;
                case '\r': out.add(u"\\r"); break;
                default: out.add(u"\\x"); addHex(c, 4, "0123456789ABCDEF");
            }
        } else if (c >= 0xD800 && c <= 0xDFFF) {
            out.add(u"\\u");
            addHex(c, 12, "0123456789abcdef");  // node uses small letters only here
        } else {
            out.add(units.substr(start, at - start));
        }
    }
    out.add(quote);
    if (hidden != 0) {
        out.add("... " + std::to_string(hidden) + (hidden == 1 ? " more character" : " more characters"));
    }
}

bool isPlainKey(std::u16string_view key) {
    if (key.empty() || isDigit(key[0])) {
        return false;
    }
    return std::all_of(key.begin(), key.end(),
                       [](char16_t unit) { return unit < 0x80 && unit != u'$' && isNamePart(unit); });
}

class Display {
public:
    // Parts of an object are left out as soon as there are `most` units.
    Display(Runtime& runtime, TextBuilder& out, std::uint32_t most = kMaxStringLength)
        : runtime_(runtime), out_(out), most_(most) {}

    void add(Value value) {
        if (value.isNumber()) {
            const double number = value.number();
            out_.add(number == 0 && std::signbit(number) ? "-0" : numberToText(number));
        } else if (value.isString()) {
            addQuoted(out_, value.string()->view(runtime_.heap));
        } else if (value.isObject()) {
            addObject(value.object());
        } else {
            out_.add(toUnits(runtime_, value));  // undefined, null, true, false
        }
    }

private:
    static constexpr std::size_t kLevels = 3;       // that are written out
    static constexpr std::uint32_t kElements = 100;  // of an array that are shown

    void addObject(Object* object) {
        if (std::find(open_.begin(), open_.end(), object) != open_.end()) {
            const auto number = circular_.emplace(object, circular_.size() + 1).first->second;
            out_.add("[Circular *" + std::to_string(number) + "]");
            return;
        }
        const std::u16string_view maker = makerOf(object);
        const bool isList = object->isArray();
        const bool isEmpty = isList ? lengthOf(runtime_, object) == 0 && !hasNamed(object) : !hasAny(object);
        if (open_.size() >= kLevels && !(isEmpty && object->kind != CellKind::Error)) {
            out_.add(u'[');
            out_.add(maker.empty() ? u"Object: null prototype" : maker);
            out_.add(u']');
            return;
        }

        const std::uint32_t start = out_.size();
        open_.push_back(object);
        const bool hasHead = addHead(object, maker);
        if (!isEmpty) {
            out_.add(hasHead ? u" " : u"");
            out_.add(isList ? u"[ " : u"{ ");
            addContent(object, isList);
            out_.add(isList ? u" ]" : u" }");
        } else if (!hasHead) {
            out_.add(isList ? u"[]" : u"{}");
        }
        open_.pop_back();

        if (const auto found = circular_.find(object); found != circular_.end()) {
            out_.insert(start, "<ref *" + std::to_string(found->second) + "> ");
        }
    }

    // Writes what stands in front of the braces. True for things that are shown
    // this way even without properties of their own.
    bool addHead(Object* object, std::u16string_view maker) {
        switch (object->kind) {
            case CellKind::Native:
            case CellKind::Closure:
            case CellKind::Bound: {
                const std::u16string_view name = nameOf(object);
                out_.add(name.empty() ? u"[Function (anonymous)" : u"[Function: ");
                out_.add(name);
                out_.add(u']');
                return true;
            }
            case CellKind::Error:
                out_.add(u'[');
                addError(object);
                out_.add(u']');
                return true;
            case CellKind::Wrapper: {
                const Value value = static_cast<Wrapper*>(object)->primitive;
                out_.add(value.isNumber() ? u"[Number: " : value.isString() ? u"[String: " : u"[Boolean: ");
                add(value);
                out_.add(u']');
                return true;
            }
            case CellKind::Arguments: out_.add(u"[Arguments] "); return false;
            case CellKind::Array:
                if (maker != u"Array") {
                    out_.add(maker.empty() ? u"[Array: null prototype" : maker);
                    out_.add(maker.empty() ? "] " : "(" + std::to_string(static_cast<ArrayObject*>(object)->length) + ") ");
                }
                return false;
            default: break;
        }
        if (maker != u"Object") {
            out_.add(maker.empty() ? u"[Object: null prototype]" : maker);
            out_.add(u' ');
        }
        return false;
    }

    // The name of the function that `constructor` of a prototype refers to.
    std::u16string_view makerOf(Object* object) {
        for (Object* at = object; at != nullptr; at = at->prototype) {
            const NamedValue* found = at->named.find(runtime_.names.constructor);
            if (found == nullptr || !isCallable(found->value)) {
                continue;
            }
            const std::u16string_view name = nameOf(found->value.object());
            const NamedValue* prototype = found->value.object()->named.find(runtime_.names.prototype);
            if (name.empty() || prototype == nullptr || !prototype->value.isObject()) {
                continue;
            }
            for (const Object* above = object->prototype; above != nullptr; above = above->prototype) {
                if (above == prototype->value.object()) {
                    return name;
                }
            }
        }
        return {};
    }

    std::u16string_view nameOf(Object* function) {
        Value name;
        if (!findOwn(runtime_, function, {runtime_.names.name}, name) || !name.isString()) {
            return {};
        }
        return name.string()->view(runtime_.heap);
    }

    void addError(Object* error) {
        const auto addPart = [&](Value part) {
            part.isString() ? out_.add(part.string()->view(runtime_.heap)) : add(part);
        };
        const Value name = getProperty(runtime_, Value::of(error), {runtime_.names.name});
        const Value text = getProperty(runtime_, Value::of(error), {runtime_.names.message});
        const bool hasName = toBoolean(name) || !name.isString();
        const bool hasText = toBoolean(text) || !text.isString();
        if (hasName) {
            addPart(name);
        }
        if (hasText) {
            out_.add(hasName ? u": " : u"");
            addPart(text);
        }
    }

    bool hasNamed(const Object* object) const {
        for (std::uint32_t i = 0; i < object->named.used(); ++i) {
            const NamedValue& property = object->named.at(i);
            if (property.key() != nullptr && (property.limits() & kHidden) == 0) {
                return true;
            }
        }
        return false;
    }
    bool hasAny(const Object* object) const { return object->elements.next(0) != Elements::kNone || hasNamed(object); }

    void addContent(Object* object, bool isList) {
        bool first = true;
        // False if the rest has to be left out.
        const auto separate = [&] {
            out_.add(first ? u"" : u", ");
            first = false;
            if (out_.size() >= most_) {
                out_.add(u"...");
                return false;
            }
            return true;
        };
        const Elements& elements = object->elements;
        if (isList) {
            if (!addElements(object, separate)) {
                return;
            }
        } else {
            for (std::uint32_t at = elements.next(0); at != Elements::kNone; at = elements.next(at + 1)) {
                if (!separate()) {
                    return;
                }
                out_.add("'" + std::to_string(at) + "': ");
                add(elements.get(at));
            }
        }
        for (std::uint32_t i = 0; i < object->named.used(); ++i) {
            const NamedValue& property = object->named.at(i);
            if (property.key() == nullptr || (property.limits() & kHidden) != 0) {
                continue;
            }
            if (!separate()) {
                return;
            }
            const std::u16string_view key = property.key()->view(runtime_.heap);
            if (key == u"__proto__") {
                out_.add(u"['__proto__']");  // as it would have to be written in a literal
            } else {
                isPlainKey(key) ? out_.add(key) : addQuoted(out_, key);
            }
            out_.add(u": ");
            add(property.value);
        }
    }

    // Holes that follow each other are counted together. False if the rest of the
    // object has to be left out.
    template <class Separate>
    bool addElements(Object* object, Separate separate) {
        const auto addCount = [&](double count, std::string_view word) {
            out_.add(numberToText(count));
            out_.add(word);
            out_.add(count == 1 ? u"" : u"s");
        };
        const double length = lengthOf(runtime_, object);
        double at = 0;
        for (std::uint32_t shown = 0; at < length; ++shown) {
            if (!separate()) {
                return false;
            }
            if (shown == kElements) {
                out_.add(u"... ");
                addCount(length - at, " more item");
                return true;
            }
            const std::uint32_t found = object->elements.next(static_cast<std::uint32_t>(std::min(at, 4294967294.0)));
            const double next = found == Elements::kNone ? length : std::min<double>(found, length);
            if (next > at) {
                out_.add(u'<');
                addCount(next - at, " empty item");
                out_.add(u'>');
                at = next;
            } else {
                add(object->elements.get(found));
                ++at;
            }
        }
        return true;
    }

    Runtime& runtime_;
    TextBuilder& out_;
    std::uint32_t most_;
    std::vector<Object*> open_;  // objects around the current place
    std::unordered_map<const Object*, std::size_t> circular_;  // numbers of those that something inside refers to
};

}  // namespace

void writeText(Output& out, std::u16string_view units) {
    constexpr std::size_t kPiece = std::size_t{1} << 16;
    while (!units.empty()) {
        std::size_t size = std::min(units.size(), kPiece);
        if (size < units.size() && (units[size - 1] & 0xFC00) == 0xD800) {
            ++size;  // the other half of a surrogate pair may follow
        }
        out.write(toUtf8(units.substr(0, size)));
        units.remove_prefix(size);
    }
}

void writeLine(Runtime& runtime, Output& out, const Value* values, std::uint32_t count) {
    // Values that are too long for a string raise an error. In a line of usual
    // length nothing is written then.
    constexpr std::size_t kUsual = std::size_t{1} << 20;
    TextOutput line;
    const auto add = [&](std::u16string_view units) {
        if (line.text().size() + units.size() > kUsual) {
            out.write(line.text());
            line = TextOutput();
            writeText(out, units);
        } else {
            writeText(line, units);
        }
    };
    for (std::uint32_t i = 0; i < count; ++i) {
        add(i == 0 ? u"" : u" ");
        if (values[i].isString()) {
            add(values[i].string()->view(runtime.heap));
        } else {
            const KeepScope scope(runtime.heap);
            TextBuilder text(runtime);
            Display(runtime, text).add(values[i]);
            add(text.view());
        }
    }
    line.write("\n");
    out.write(line.text());
}

std::string displayed(Runtime& runtime, Value value) {
    constexpr std::uint32_t kEnough = 10000;
    const KeepScope scope(runtime.heap);
    try {
        TextBuilder text(runtime);
        Display(runtime, text, kEnough).add(value);
        return toUtf8(text.view());
    } catch (const ScriptThrow&) {
        return "(too long to be shown)";  // because of a name or a message inside of it
    }
}

Value functionText(Runtime& runtime, const Object* function) {
    std::u16string text;
    if (function->kind == CellKind::Closure) {
        const auto& closure = *static_cast<const Closure*>(function);
        if (closure.info->isArrow) {
            text = u"() => { [code] }";
        } else {
            const String* name = closure.name != nullptr ? closure.name : closure.info->name;
            text = u"function " + (name == nullptr ? std::u16string() : std::u16string(name->units, name->length)) +
                   u"() { [code] }";
        }
    } else {
        const String* name =
            function->kind == CellKind::Native ? static_cast<const NativeFunction*>(function)->name : nullptr;
        text = u"function " + (name == nullptr ? std::u16string() : std::u16string(name->units, name->length)) +
               u"() { [native code] }";
    }
    return Value::of(makeString(runtime.heap, text));
}

}  // namespace jsteps
