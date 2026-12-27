#include "base/numbers.h"
#include "base/unicode.h"
#include "runtime/library.h"
#include "runtime/operations.h"
#include "runtime/text_builder.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

// JSON.stringify and JSON.parse.

namespace jsteps {

namespace {

Key keyOf(Value listed) {
    return listed.isNumber() ? Key{nullptr, static_cast<std::uint32_t>(listed.number())} : Key{listed.string()};
}

void addHex(TextBuilder& out, unsigned unit) {
    static constexpr char kHex[] = "0123456789abcdef";
    out.add(u"\\u");
    for (int shift = 12; shift >= 0; shift -= 4) {
        out.add(static_cast<char16_t>(kHex[(unit >> shift) & 15]));
    }
}

void addQuoted(TextBuilder& out, std::u16string_view units) {
    out.add(u'"');
    for (std::size_t at = 0; at < units.size();) {
        const std::size_t start = at;
        const char32_t c = nextCodePoint(units, at);
        switch (c) {
            case '"': out.add(u"\\\""); break;
            case '\\': out.add(u"\\\\"); break;
            case '\b': out.add(u"\\b"); break;
            case '\f': out.add(u"\\f"); break;
            case '\n': out.add(u"\\n"); break;
            case '\r': out.add(u"\\r"); break;
            case '\t': out.add(u"\\t"); break;
            default:
                if (c < 0x20 || (c >= 0xD800 && c <= 0xDFFF)) {
                    addHex(out, c);
                } else {
                    out.add(units.substr(start, at - start));
                }
        }
    }
    out.add(u'"');
}

class Writer {
public:
    Writer(Runtime& runtime, Value replacer, Value space) : runtime_(runtime), out_(runtime) {
        if (isCallable(replacer)) {
            replacer_ = replacer;
        } else if (replacer.isObject() && replacer.object()->isArray()) {
            readSelection(static_cast<const ArrayObject*>(replacer.object()));
        }
        if (space.isObject() && space.object()->kind == CellKind::Wrapper) {
            const Value inside = static_cast<Wrapper*>(space.object())->primitive;
            space = inside.isNumber()   ? Value::number(toNumber(runtime, space))
                    : inside.isString() ? Value::of(toText(runtime, space))
                                        : space;
        }
        if (space.isNumber()) {
            step_.assign(static_cast<std::size_t>(std::min(std::max(toWhole(runtime, space), 0.0), 10.0)), u' ');
        } else if (space.isString()) {
            step_ = space.string()->view(runtime.heap).substr(0, 10);
        }
    }

    Value run(Value value) {
        Object* holder = runtime_.makeObject();
        defineProperty(runtime_, holder, {runtime_.names.empty}, value);
        if (!write(Value::of(holder), {runtime_.names.empty}, value)) {
            return Value();
        }
        return Value::of(out_.finish());
    }

private:
    void readSelection(const ArrayObject* list) {
        hasSelection_ = true;
        for (std::uint32_t i = 0; i < list->length; ++i) {
            const Value item = list->elements.get(i);
            const bool wrapped = item.isObject() && item.object()->kind == CellKind::Wrapper &&
                                 !static_cast<Wrapper*>(item.object())->primitive.isBoolean();
            if (!item.isString() && !item.isNumber() && !wrapped) {
                continue;
            }
            const Value key = runtime_.keep(keyValue(toKey(runtime_, Value::of(toText(runtime_, item)))));
            const bool known =
                std::any_of(selection_.begin(), selection_.end(), [&](Value other) { return other.same(key); });
            if (!known) {
                selection_.push_back(key);
            }
        }
    }

    // Writes the value or returns false if JSON has no form for it.
    bool write(Value holder, Key key, Value value) {
        if (value.isObject()) {
            const Value method = getProperty(runtime_, value, {runtime_.names.toJson});
            if (isCallable(method)) {
                value = runtime_.call(method, value, {Value::of(keyText(runtime_, key))});
            }
        }
        if (!replacer_.isUndefined()) {
            value = runtime_.call(replacer_, holder, {Value::of(keyText(runtime_, key)), value});
        }
        if (value.isObject() && value.object()->kind == CellKind::Wrapper) {
            const Value inside = static_cast<Wrapper*>(value.object())->primitive;
            value = inside.isNumber()   ? Value::number(toNumber(runtime_, value))
                    : inside.isString() ? Value::of(toText(runtime_, value))
                                        : inside;
        }
        if (value.isString()) {
            addQuoted(out_, value.string()->view(runtime_.heap));
        } else if (value.isNumber()) {
            out_.add(std::isfinite(value.number()) ? std::string_view(numberToText(value.number())) : "null");
        } else if (value.isNull() || value.isBoolean()) {
            out_.add(toUnits(runtime_, value));
        } else if (value.isObject() && !isCallable(value)) {
            writeObject(value);
        } else {
            return false;
        }
        return true;
    }

    void writeObject(Value value) {
        Object* object = value.object();
        if (!open_.insert(object).second) {
            runtime_.raise(ErrorType::Type, "Converting circular structure to JSON");
        }
        const Runtime::Level level(runtime_);
        const KeepScope scope(runtime_.heap);
        runtime_.keep(value);
        const std::size_t outer = indent_.size();
        indent_ += step_;
        const bool isArray = object->isArray();
        const std::uint32_t start = out_.size();
        out_.add(isArray ? u'[' : u'{');
        isArray ? writeElements(value) : writeMembers(value);
        const bool isEmpty = out_.size() == start + 1;
        indent_.resize(outer);
        if (!isEmpty) {
            newLine();
        }
        out_.add(isArray ? u']' : u'}');
        open_.erase(object);
    }

    void writeElements(Value array) {
        const double length = lengthOf(runtime_, array.object());
        for (std::uint32_t i = 0; i < length; ++i) {
            if (i > 0) {
                out_.add(u',');
            }
            newLine();
            const KeepScope scope(runtime_.heap);
            const Key key{nullptr, i};
            if (!write(array, key, runtime_.keep(getProperty(runtime_, array, key)))) {
                out_.add(u"null");
            }
        }
    }

    void writeMembers(Value object) {
        std::vector<Value> keys = selection_;
        if (!hasSelection_) {
            listKeys(runtime_, object.object(), keys);
            // A toJSON method may delete properties while their keys are in use.
            for (const Value key : keys) {
                runtime_.keep(key);
            }
        }
        bool first = true;
        for (const Value listed : keys) {
            const KeepScope scope(runtime_.heap);
            const Key key = keyOf(listed);
            const std::uint32_t before = out_.size();
            if (!first) {
                out_.add(u',');
            }
            newLine();
            addQuoted(out_, keyText(runtime_, key)->view(runtime_.heap));
            out_.add(step_.empty() ? std::u16string_view(u":") : u": ");
            if (write(object, key, runtime_.keep(getProperty(runtime_, object, key)))) {
                first = false;
            } else {
                out_.shorten(before);
            }
        }
    }

    void newLine() {
        if (!step_.empty()) {
            out_.add(u'\n');
            out_.add(indent_);
        }
    }

    Runtime& runtime_;
    Value replacer_;
    bool hasSelection_ = false;
    std::vector<Value> selection_;
    std::u16string step_;
    std::u16string indent_;
    TextBuilder out_;
    std::unordered_set<const Object*> open_;  // objects around the current place
};

class Reader {
public:
    Reader(Runtime& runtime, std::u16string_view text) : runtime_(runtime), text_(text) {}

    Value run() {
        const Value value = read();
        skipSpace();
        if (at_ < text_.size()) {
            fail("something follows after the end of the value");
        }
        return value;
    }

private:
    [[noreturn]] void fail(const std::string& what) {
        const std::string place = at_ < text_.size() ? " at position " + std::to_string(at_) : " at the end";
        runtime_.raise(ErrorType::Syntax, "invalid JSON" + place + ": " + what);
    }

    char16_t now() const { return at_ < text_.size() ? text_[at_] : u'\0'; }

    void skipSpace() {
        while (now() == u' ' || now() == u'\t' || now() == u'\n' || now() == u'\r') {
            ++at_;
        }
    }

    Value read() {
        skipSpace();
        switch (now()) {
            case u'{': return readObject();
            case u'[': return readArray();
            case u'"': return Value::of(makeString(runtime_.heap, readText()));
            case u't': return word(u"true", Value::boolean(true));
            case u'f': return word(u"false", Value::boolean(false));
            case u'n': return word(u"null", Value::null());
            default: break;
        }
        if (now() == u'-' || isDigit(now())) {
            return readNumber();
        }
        fail(at_ < text_.size() ? "expected a value" : "a value is missing");
    }

    Value word(std::u16string_view text, Value value) {
        if (text_.substr(at_, text.size()) != text) {
            fail("expected a value");
        }
        at_ += text.size();
        return value;
    }

    Value readNumber() {
        const std::size_t start = at_;
        const auto digits = [&] {
            if (!isDigit(now())) {
                fail("expected a digit");
            }
            while (isDigit(now())) {
                ++at_;
            }
        };
        const bool negative = now() == u'-';
        at_ += negative ? 1 : 0;
        if (now() == u'0') {
            ++at_;
        } else {
            digits();
        }
        if (now() == u'.') {
            ++at_;
            digits();
        }
        if (now() == u'e' || now() == u'E') {
            ++at_;
            if (now() == u'+' || now() == u'-') {
                ++at_;
            }
            digits();
        }
        const std::u16string_view units = text_.substr(start + (negative ? 1 : 0), at_ - start - (negative ? 1 : 0));
        const double value = readDecimal(std::string(units.begin(), units.end()));
        return Value::number(negative ? -value : value);
    }

    std::u16string readText() {
        std::u16string out;
        ++at_;
        for (;;) {
            if (at_ >= text_.size()) {
                fail("this text is never closed");
            }
            const char16_t unit = text_[at_];
            if (unit < 0x20) {
                fail("a control character has to be written as an escape");
            }
            ++at_;
            if (unit == u'"') {
                return out;
            }
            out += unit == u'\\' ? readEscape() : unit;
        }
    }

    char16_t readEscape() {
        const char16_t kind = now();
        ++at_;
        switch (kind) {
            case u'"':
            case u'\\':
            case u'/': return kind;
            case u'b': return u'\b';
            case u'f': return u'\f';
            case u'n': return u'\n';
            case u'r': return u'\r';
            case u't': return u'\t';
            case u'u': break;
            default: --at_; fail("this escape does not exist");
        }
        unsigned unit = 0;
        for (int i = 0; i < 4; ++i, ++at_) {
            if (digitValue(now()) >= 16) {
                fail("\\u needs four hexadecimal digits");
            }
            unit = unit * 16 + digitValue(now());
        }
        return static_cast<char16_t>(unit);
    }

    Value readArray() {
        const Runtime::Level level(runtime_);
        ArrayObject* array = runtime_.makeArray();
        ++at_;
        skipSpace();
        if (now() == u']') {
            ++at_;
            return Value::of(array);
        }
        for (;;) {
            array->append(runtime_.heap, read());
            skipSpace();
            const char16_t next = now();
            if (next != u',' && next != u']') {
                fail("expected ',' or ']'");
            }
            ++at_;
            if (next == u']') {
                return Value::of(array);
            }
        }
    }

    Value readObject() {
        const Runtime::Level level(runtime_);
        Object* object = runtime_.makeObject();
        ++at_;
        skipSpace();
        if (now() == u'}') {
            ++at_;
            return Value::of(object);
        }
        for (;;) {
            skipSpace();
            if (now() != u'"') {
                fail("expected a key between double quotes");
            }
            const Key key = toKey(runtime_, Value::of(makeString(runtime_.heap, readText())));
            skipSpace();
            if (now() != u':') {
                fail("expected ':'");
            }
            ++at_;
            defineProperty(runtime_, object, key, read());
            skipSpace();
            const char16_t next = now();
            if (next != u',' && next != u'}') {
                fail("expected ',' or '}'");
            }
            ++at_;
            if (next == u'}') {
                return Value::of(object);
            }
        }
    }

    Runtime& runtime_;
    std::u16string_view text_;
    std::size_t at_ = 0;
};

// Lets a function of the script replace every value, from the inside out.
Value revive(Runtime& runtime, Value reviver, Value holder, Key key) {
    const Runtime::Level level(runtime);
    const Value value = runtime.keep(getProperty(runtime, holder, key));
    const auto reviveMember = [&](Key member) {
        const KeepScope scope(runtime.heap);
        const Value changed = revive(runtime, reviver, value, member);
        if (changed.isUndefined()) {
            deleteProperty(runtime, value, member);
        } else {
            putProperty(runtime, value, member, changed);
        }
    };
    if (value.isObject() && value.object()->isArray()) {
        // The function may have put a list of any length here, so the indices are
        // counted and not collected.
        const double length = lengthOf(runtime, value.object());
        for (std::uint32_t i = 0; i < length; ++i) {
            reviveMember({nullptr, i});
        }
    } else if (value.isObject() && !isCallable(value)) {
        std::vector<Value> keys;
        listKeys(runtime, value.object(), keys);
        for (const Value listed : keys) {
            runtime.keep(listed);
        }
        for (const Value listed : keys) {
            reviveMember(keyOf(listed));
        }
    }
    return runtime.call(reviver, holder, {Value::of(keyText(runtime, key)), value});
}

Value stringify(Runtime& runtime, NativeCall& call) { return Writer(runtime, call[1], call[2]).run(call[0]); }

Value parse(Runtime& runtime, NativeCall& call) {
    const Value value = Reader(runtime, toUnits(runtime, call[0])).run();
    if (!isCallable(call[1])) {
        return value;
    }
    Object* holder = runtime.makeObject();
    defineProperty(runtime, holder, {runtime.names.empty}, value);
    return revive(runtime, call[1], Value::of(holder), {runtime.names.empty});
}

}  // namespace

void installJson(Runtime& runtime) {
    Object* json = runtime.makeObject();
    addFunctions(runtime, json, {{"parse", parse, 2}, {"stringify", stringify, 3}});
    addValue(runtime, runtime.globals, "JSON", Value::of(json));
}

}  // namespace jsteps
