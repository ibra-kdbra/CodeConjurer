#include "values/value.h"

#include "values/text.h"

#include <cstdio>
#include <set>

namespace calltrace {

namespace {

std::string joinFields(const Value& value, const char* separator) {
    std::string out = "{";
    for (const auto& [name, field] : value.fields) {
        if (out.size() > 1) out += separator;
        if (!name.empty()) out += harmless(name) + " = ";
        out += toText(field);
    }
    if (value.truncated) out += out.size() > 1 ? std::string(separator) + "..." : "...";
    return out + "}";
}

std::string joinElements(const Value& value) {
    std::string out = "[";
    for (const Value& element : value.elements) {
        if (out.size() > 1) out += ", ";
        out += toText(element);
    }
    if (value.truncated) out += out.size() > 1 ? ", ..." : "...";
    return out + "]";
}

std::string hexBytes(std::string_view bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (const char c : bytes) {
        out += digits[static_cast<unsigned char>(c) >> 4];
        out += digits[static_cast<unsigned char>(c) & 15];
    }
    return out;
}

}  // namespace

std::string hexAddress(std::uint64_t address) {
    char buffer[24];
    std::snprintf(buffer, sizeof buffer, "0x%llx", static_cast<unsigned long long>(address));
    return buffer;
}

std::string toText(const Value& value) {
    switch (value.kind) {
        case Value::Kind::Number:
        case Value::Kind::Boolean: return value.text;
        case Value::Kind::Word: return harmless(value.text);
        case Value::Kind::Character: return value.quoted.empty() ? value.text : value.text + " " + value.quoted;
        case Value::Kind::Text: {
            std::string out = value.prefix + "\"" + escaped(value.text, '"') + "\"";
            if (value.truncated || value.endUnreadable) out += "...";
            if (value.endUnreadable) out += " (not readable)";
            return out;
        }
        case Value::Kind::Pointer: {
            if (value.target == Value::Target::Null) return "nullptr";
            std::string out = hexAddress(value.address);
            if (!value.symbol.empty()) out += " <" + harmless(value.symbol) + ">";
            if (value.target == Value::Target::Unreadable) out += " (not readable)";
            if (value.target == Value::Target::Cut) out += " -> ...";
            if (value.target == Value::Target::Shown && !value.elements.empty())
                out += " -> " + toText(value.elements.front());
            return out;
        }
        case Value::Kind::Record: return joinFields(value, ", ");
        case Value::Kind::Union: return joinFields(value, " | ");
        case Value::Kind::List:
            if (value.total) return "{size = " + std::to_string(*value.total) + ", " + joinElements(value) + "}";
            return joinElements(value);
        case Value::Kind::OptimizedOut: return "(optimized out)";
        case Value::Kind::Unreadable: return "(not readable)";
        case Value::Kind::Cut: return "{...}";
        case Value::Kind::Unknown: break;
    }
    return "(no description)";
}

std::string toJson(const Value& value) {
    switch (value.kind) {
        case Value::Kind::Number: return value.exactInJson ? value.text : jsonString(value.text);
        case Value::Kind::Character:
        case Value::Kind::Boolean: return value.text;
        case Value::Kind::Word: return jsonString(value.text);
        case Value::Kind::Text: {
            const bool valid = isValidUtf8(value.text);
            const bool complete = !value.truncated && !value.endUnreadable;
            if (valid && complete) return jsonString(value.text);
            std::string out = valid ? "{\"text\":" + jsonString(value.text) : "{\"hex\":\"" + hexBytes(value.text) + "\"";
            if (value.truncated) out += ",\"truncated\":true";
            if (value.endUnreadable) out += ",\"readable\":false";
            return out + "}";
        }
        case Value::Kind::Pointer: {
            if (value.target == Value::Target::Null) return "null";
            std::string out = "{\"address\":\"" + hexAddress(value.address) + "\"";
            if (!value.symbol.empty()) out += ",\"function\":" + jsonString(value.symbol);
            if (value.target == Value::Target::Unreadable) out += ",\"readable\":false";
            if (value.target == Value::Target::Shown && !value.elements.empty())
                out += ",\"value\":" + toJson(value.elements.front());
            return out + "}";
        }
        case Value::Kind::Record:
        case Value::Kind::Union: {
            std::string out = "{";
            std::set<std::string> used;
            for (const auto& [name, field] : value.fields) {
                // Every key once: base classes can hide members, and several members can have no name.
                const std::string wanted = name.empty() ? "(anonymous)" : name;
                std::string key = wanted;
                for (int number = 2; !used.insert(key).second; ++number) key = wanted + "#" + std::to_string(number);
                if (out.size() > 1) out += ',';
                out += jsonString(key) + ":" + toJson(field);
            }
            if (value.truncated) out += std::string(out.size() > 1 ? "," : "") + "\"...\":\"...\"";
            return out + "}";
        }
        case Value::Kind::List: {
            std::string list = "[";
            for (const Value& element : value.elements) {
                if (list.size() > 1) list += ',';
                list += toJson(element);
            }
            list += "]";
            if (value.total) return "{\"size\":" + std::to_string(*value.total) + ",\"elements\":" + list + "}";
            if (value.truncated) return "{\"elements\":" + list + ",\"truncated\":true}";
            return list;
        }
        case Value::Kind::OptimizedOut: return "{\"optimized_out\":true}";
        case Value::Kind::Unreadable: return "{\"readable\":false}";
        case Value::Kind::Cut: return "\"...\"";
        case Value::Kind::Unknown: break;
    }
    return "{\"unknown\":true}";
}

}  // namespace calltrace
