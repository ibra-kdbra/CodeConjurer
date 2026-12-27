#include <jsonconverter/value.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace jsonconverter {

namespace {

using Parts = std::vector<std::string>;

Error invalid_path(std::string_view path, const std::string& reason) {
    return Error({ErrorCode::invalid_path, "\"" + printable(path, 40) + "\" is not a path: " + reason});
}

Parts split(std::string_view path) {
    Parts parts;
    if (path.empty()) {
        return parts;
    }
    if (path.front() != '/') {
        throw invalid_path(path, "it must be empty or begin with '/'");
    }
    std::string part;
    for (std::size_t place = 1; place < path.size(); ++place) {
        const char character = path[place];
        if (character == '/') {
            parts.push_back(std::move(part));
            part.clear();
        } else if (character != '~') {
            part += character;
        } else if (place + 1 < path.size() && (path[place + 1] == '0' || path[place + 1] == '1')) {
            ++place;
            part += path[place] == '0' ? '~' : '/';
        } else {
            throw invalid_path(path, "'~' must be followed by 0 or 1");
        }
    }
    parts.push_back(std::move(part));
    return parts;
}

std::string join(const Parts& parts, std::size_t count) {
    std::string path;
    for (std::size_t index = 0; index < count; ++index) {
        path += path_part(parts[index]);
    }
    return path;
}

bool is_index(std::string_view part) {
    return !part.empty() && (part == "0" || part.front() != '0') &&
           std::all_of(part.begin(), part.end(), [](char character) { return character >= '0' && character <= '9'; });
}

// The item for a part that is_index(). Too many digits for a number mean that there is no such item.
const Value* item_at(const Array& array, std::string_view part) {
    std::size_t index = 0;
    for (const char digit : part) {
        if (index > array.size()) {
            return nullptr;
        }
        index = index * 10 + static_cast<std::size_t>(digit - '0');
    }
    return array.find(index);
}

const Value* child(const Value& value, const std::string& part) {
    if (value.is_array()) {
        return is_index(part) ? item_at(value.as_array(), part) : nullptr;
    }
    return value.find(part);
}

// Why there is no child(value, parts[index]).
Error missing(const Value& value, const Parts& parts, std::size_t index) {
    Error::Details details;
    details.path = join(parts, index + 1);
    if (value.is_object()) {
        details.code = ErrorCode::no_such_member;
        details.message = "no such member";
    } else if (value.is_array()) {
        details.code = ErrorCode::no_such_item;
        if (is_index(parts[index])) {
            details.message = "no such item in an array of " + std::to_string(value.size());
        } else if (parts[index] == "-") {
            details.message = "\"-\" is the place after the last item, where there is none";
        } else {
            details.message = "\"" + printable(parts[index], 40) + "\" is not an index of an array";
        }
    } else {
        details.path = join(parts, index);
        details.code = ErrorCode::wrong_kind;
        details.message = "expected array or object, found " + std::string(to_string(value.kind()));
    }
    return Error(std::move(details));
}

// Follows the first `count` parts.
const Value& follow(const Value& root, const Parts& parts, std::size_t count) {
    const Value* value = &root;
    for (std::size_t index = 0; index < count; ++index) {
        const Value* const next = child(*value, parts[index]);
        if (next == nullptr) {
            throw missing(*value, parts, index);
        }
        value = next;
    }
    return *value;
}

}  // namespace

std::string path_part(TextView name) {
    std::string part = "/";
    for (const char character : name.view()) {
        if (character == '~') {
            part += "~0";
        } else if (character == '/') {
            part += "~1";
        } else {
            part += character;
        }
    }
    return part;
}

const Value& Value::at_path(TextView path) const& {
    const Parts parts = split(path.view());
    return follow(*this, parts, parts.size());
}

Value& Value::at_path(TextView path) & { return const_cast<Value&>(std::as_const(*this).at_path(path)); }
Value Value::at_path(TextView path) && { return std::move(at_path(path)); }

const Value* Value::find_path(TextView path) const& {
    const Value* value = this;
    for (const std::string& part : split(path.view())) {
        value = child(*value, part);
        if (value == nullptr) {
            return nullptr;
        }
    }
    return value;
}

Value* Value::find_path(TextView path) & { return const_cast<Value*>(std::as_const(*this).find_path(path)); }

Value& Value::set_path(TextView path, Value value) {
    const Parts parts = split(path.view());
    if (parts.empty()) {
        return *this = std::move(value);
    }
    const std::size_t last = parts.size() - 1;
    Value& parent = const_cast<Value&>(follow(*this, parts, last));
    if (parent.is_object()) {
        return parent.set(parts[last], std::move(value));
    }
    if (parent.is_array() && parts[last] == "-") {
        return parent.append(std::move(value));
    }
    Value* const place = const_cast<Value*>(child(parent, parts[last]));
    if (place == nullptr) {
        throw missing(parent, parts, last);
    }
    return *place = std::move(value);
}

Value Value::remove_path(TextView path) {
    const Parts parts = split(path.view());
    if (parts.empty()) {
        return std::exchange(*this, Value());
    }
    const std::size_t last = parts.size() - 1;
    Value& parent = const_cast<Value&>(follow(*this, parts, last));
    Value* const place = const_cast<Value*>(child(parent, parts[last]));
    if (place == nullptr) {
        throw missing(parent, parts, last);
    }
    Value removed = std::move(*place);
    if (parent.is_object()) {
        parent.erase(parts[last]);
    } else {
        parent.erase(place - parent.as_array().begin());
    }
    return removed;
}

}  // namespace jsonconverter
