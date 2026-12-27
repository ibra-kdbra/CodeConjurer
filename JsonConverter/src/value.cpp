#include <jsonconverter/value.hpp>

#include <cmath>

namespace jsonconverter {

using detail::Fit;
using detail::Index;

std::string_view to_string(Kind kind) noexcept {
    switch (kind) {
        case Kind::null: return "null";
        case Kind::boolean: return "boolean";
        case Kind::integer: return "integer";
        case Kind::floating: return "floating point number";
        case Kind::string: return "string";
        case Kind::array: return "array";
        case Kind::object: return "object";
    }
    return "unknown";
}

// ---- Array

namespace {

Error no_such_item(Index index, std::size_t size) {
    return Error({ErrorCode::no_such_item, "no item " + std::string(index.negative ? "-" : "") +
                                               std::to_string(index.magnitude) + " in an array of " +
                                               std::to_string(size)});
}

}  // namespace

const Value* Array::find_item(Index index) const noexcept {
    return !index.negative && index.magnitude < items_.size() ? &items_[static_cast<std::size_t>(index.magnitude)]
                                                              : nullptr;
}

const Value& Array::item(Index index) const {
    const Value* const found = find_item(index);
    if (found == nullptr) {
        throw no_such_item(index, items_.size());
    }
    return *found;
}

Value& Array::insert_item(Index index, Value item) {
    if (index.negative || index.magnitude > items_.size()) {
        throw no_such_item(index, items_.size());
    }
    return *items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(index.magnitude), std::move(item));
}

void Array::erase_item(Index index) {
    if (find_item(index) == nullptr) {
        throw no_such_item(index, items_.size());
    }
    items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(index.magnitude));
}

Value array(std::initializer_list<Value> items) {
    Array result;
    result.reserve(items.size());
    for (const Value& item : items) {
        result.append(item);
    }
    return result;
}

// ---- Value: making, copying and destroying

void Value::hold(std::string text) {
    data_.string = new std::string(std::move(text));
    tag_ = Tag::string;
}

void Value::hold(Array items) {
    data_.array = new Array(std::move(items));
    tag_ = Tag::array;
}

void Value::hold(Object members) {
    data_.object = new Object(std::move(members));
    tag_ = Tag::object;
}

// Copies level by level with a list of open containers instead of recursion. If memory runs out,
// the destructor of this value, whose delegated constructor has finished, frees what exists.
Value::Value(const Value& other) : Value() {
    struct Open {
        const Value* source;
        Value* target;
        std::size_t next;
    };
    std::vector<Open> open;

    const auto copy = [&open](const Value& source, Value& target) {
        switch (source.tag_) {
            case Tag::string: target.hold(*source.data_.string); break;
            case Tag::array:
                target.hold(Array());
                target.data_.array->reserve(source.data_.array->size());
                open.push_back({&source, &target, 0});
                break;
            case Tag::object:
                target.hold(Object());
                target.data_.object->reserve(source.data_.object->size());
                open.push_back({&source, &target, 0});
                break;
            default:
                target.data_ = source.data_;
                target.tag_ = source.tag_;
                break;
        }
    };

    copy(other, *this);
    while (!open.empty()) {
        Open& last = open.back();
        if (last.next == last.source->size()) {
            open.pop_back();
            continue;
        }
        // `target` does not move: the space for all items was reserved.
        const std::size_t place = last.next++;
        if (last.source->tag_ == Tag::array) {
            Value& target = last.target->data_.array->append(Value());
            copy(last.source->data_.array->items_[place], target);
        } else {
            const Member& member = *last.source->data_.object->members_[place];
            Value& target = last.target->data_.object->add_member(std::string(member.name())).value();
            copy(member.value(), target);
        }
    }
}

Value& Value::operator=(const Value& other) {
    Value copy(other);
    swap(*this, copy);
    return *this;
}

Value& Value::operator=(Value&& other) noexcept {
    // By way of a third value, because `other` may be a part of this one.
    Value taken(std::move(other));
    swap(*this, taken);
    return *this;
}

// Frees everything below this value without recursion and without asking for memory. The way back
// up is kept in the tree itself: while a container is being emptied, the place that held it in the
// container above refers to the container above that one.
void Value::release() noexcept {
    if (tag_ == Tag::string) {
        delete data_.string;
        return;
    }

    struct Reference {
        Tag tag;
        Data data;
    };
    const auto last_place = [](const Reference& container) -> Value* {
        if (container.tag == Tag::array) {
            std::vector<Value>& items = container.data.array->items_;
            return items.empty() ? nullptr : &items.back();
        }
        std::vector<std::unique_ptr<Member>>& members = container.data.object->members_;
        return members.empty() ? nullptr : &members.back()->value();
    };
    const auto drop_last = [](const Reference& container) {
        if (container.tag == Tag::array) {
            container.data.array->items_.pop_back();
        } else {
            container.data.object->members_.pop_back();
        }
    };

    Reference current{tag_, data_};
    Reference above{Tag::null, {}};
    for (;;) {
        Value* const place = last_place(current);
        if (place == nullptr) {
            if (current.tag == Tag::array) {
                delete current.data.array;
            } else {
                delete current.data.object;
            }
            if (above.tag == Tag::null) {
                return;
            }
            current = above;
            Value* const link = last_place(current);
            above = {link->tag_, link->data_};
            link->tag_ = Tag::null;
            drop_last(current);
        } else if (place->tag_ == Tag::array || place->tag_ == Tag::object) {
            const Reference below{place->tag_, place->data_};
            place->tag_ = above.tag;
            place->data_ = above.data;
            above = current;
            current = below;
        } else {
            drop_last(current);
        }
    }
}

// ---- Value: reading

Kind Value::kind() const noexcept {
    switch (tag_) {
        case Tag::null: return Kind::null;
        case Tag::boolean: return Kind::boolean;
        case Tag::integer:
        case Tag::large_integer: return Kind::integer;
        case Tag::floating: return Kind::floating;
        case Tag::string: return Kind::string;
        case Tag::array: return Kind::array;
        case Tag::object: return Kind::object;
    }
    return Kind::null;
}

Fit Value::fit(std::int64_t& out) const noexcept {
    switch (tag_) {
        case Tag::integer: out = data_.integer; return Fit::yes;
        case Tag::large_integer: return Fit::does_not_fit;
        case Tag::floating:
            if (!std::isfinite(data_.floating)) {
                return Fit::does_not_fit;
            }
            if (data_.floating != std::trunc(data_.floating)) {
                return Fit::not_an_integer;
            }
            // Both limits are powers of two and therefore exact.
            if (data_.floating < -0x1p63 || data_.floating >= 0x1p63) {
                return Fit::does_not_fit;
            }
            out = static_cast<std::int64_t>(data_.floating);
            return Fit::yes;
        default: return Fit::wrong_kind;
    }
}

Fit Value::fit(std::uint64_t& out) const noexcept {
    if (tag_ == Tag::large_integer) {
        out = data_.large_integer;
        return Fit::yes;
    }
    if (tag_ == Tag::floating && data_.floating >= 0x1p63 && data_.floating < 0x1p64) {
        out = static_cast<std::uint64_t>(data_.floating);  // numbers of this size have no fraction
        return Fit::yes;
    }
    std::int64_t number = 0;
    const Fit result = fit(number);
    if (result == Fit::yes && number < 0) {
        return Fit::does_not_fit;
    }
    out = static_cast<std::uint64_t>(number);
    return result;
}

void Value::refuse_kind(std::string_view wanted) const { refuse(Fit::wrong_kind, wanted, nullptr); }

void Value::refuse(Fit fit, std::string_view wanted, const TextView* path) const {
    Error::Details details;
    if (fit == Fit::wrong_kind) {
        details.code = ErrorCode::wrong_kind;
        details.message = "expected " + std::string(wanted) + ", found " + std::string(to_string(kind()));
    } else if (fit == Fit::not_an_integer) {
        details.code = ErrorCode::not_an_integer;
        details.message = "expected integer, found a number with a fraction";
    } else {
        details.code = ErrorCode::does_not_fit;
        details.message = "the number does not fit into the type asked for";
    }
    if (path != nullptr) {
        details.path = std::string(path->view());
    }
    throw Error(std::move(details));
}

const std::string& Value::as_string() const& {
    if (!is_string()) {
        refuse_kind("string");
    }
    return *data_.string;
}

const Array& Value::as_array() const& {
    if (!is_array()) {
        refuse_kind("array");
    }
    return *data_.array;
}

const Object& Value::as_object() const& {
    if (!is_object()) {
        refuse_kind("object");
    }
    return *data_.object;
}

std::string& Value::as_string() & { return const_cast<std::string&>(std::as_const(*this).as_string()); }
Array& Value::as_array() & { return const_cast<Array&>(std::as_const(*this).as_array()); }
Object& Value::as_object() & { return const_cast<Object&>(std::as_const(*this).as_object()); }

std::string Value::as_string() && { return std::move(as_string()); }
Array Value::as_array() && { return std::move(as_array()); }
Object Value::as_object() && { return std::move(as_object()); }

// ---- Value: members and items

std::size_t Value::size() const {
    if (is_array()) {
        return data_.array->size();
    }
    if (is_object()) {
        return data_.object->size();
    }
    refuse_kind("array or object");
}

const Value* Value::find(TextView name) const& noexcept { return is_object() ? data_.object->find(name) : nullptr; }
Value* Value::find(TextView name) & noexcept { return const_cast<Value*>(std::as_const(*this).find(name)); }
const Value& Value::at(TextView name) const& { return as_object().at(name); }
Value& Value::at(TextView name) & { return as_object().at(name); }
Value Value::at(TextView name) && { return std::move(as_object().at(name)); }

const Value* Value::find_item(Index index) const noexcept {
    return is_array() ? data_.array->find_item(index) : nullptr;
}
const Value& Value::item(Index index) const { return as_array().item(index); }

Value& Value::operator[](TextView name) & {
    if (is_null()) {
        hold(Object());
    }
    return as_object()[name];
}

Value& Value::append(Value item) {
    if (is_null()) {
        hold(Array());
    }
    return as_array().append(std::move(item));
}

Value& Value::insert_item(Index index, Value item) { return as_array().insert_item(index, std::move(item)); }

Value& Value::set(TextView name, Value value) {
    if (is_null()) {
        hold(Object());
    }
    return as_object().set(name, std::move(value));
}

bool Value::erase(TextView name) { return as_object().erase(name); }
void Value::erase_item(Index index) { as_array().erase_item(index); }

void Value::clear() {
    if (is_array()) {
        data_.array->clear();
    } else if (is_object()) {
        data_.object->clear();
    } else {
        refuse_kind("array or object");
    }
}

}  // namespace jsonconverter
