// Types and memory built by hand, for tests without a program.
#pragma once

#include "values/memory.h"
#include "values/type.h"
#include "values/value_reader.h"

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace testing_support {

// Separate areas of readable memory; everything else cannot be read.
class FakeMemory : public calltrace::Memory {
public:
    std::size_t read(std::uint64_t address, void* out, std::size_t size) const override {
        std::size_t done = 0;
        while (done < size) {
            auto area = areas_.upper_bound(address + done);
            if (area == areas_.begin()) break;
            --area;
            const std::uint64_t offset = address + done - area->first;
            if (offset >= area->second.size()) break;
            const std::size_t part = std::min<std::size_t>(size - done, area->second.size() - offset);
            std::memcpy(static_cast<char*>(out) + done, area->second.data() + offset, part);
            done += part;
        }
        return done;
    }
    void put(std::uint64_t address, std::string bytes) { areas_[address] = std::move(bytes); }
    template <typename T>
    void putValue(std::uint64_t address, const T& value) {
        put(address, std::string(reinterpret_cast<const char*>(&value), sizeof value));
    }

private:
    std::map<std::uint64_t, std::string> areas_;
};

// Owns the types it makes.
class Types {
public:
    calltrace::Type& make(calltrace::TypeKind kind, std::string name, std::optional<std::uint64_t> size = {}) {
        all_.push_back(std::make_unique<calltrace::Type>());
        calltrace::Type& type = *all_.back();
        type.kind = kind;
        type.name = std::move(name);
        type.size = size;
        return type;
    }
    calltrace::TypePtr number(std::string name, std::uint64_t size, bool isSigned) {
        calltrace::Type& type = make(calltrace::TypeKind::Integer, std::move(name), size);
        type.isSigned = isSigned;
        return &type;
    }
    calltrace::TypePtr character(std::string name, std::uint64_t size = 1, bool isSigned = true) {
        calltrace::Type& type = make(calltrace::TypeKind::Character, std::move(name), size);
        type.isSigned = isSigned;
        return &type;
    }
    calltrace::TypePtr floating(std::string name, std::uint64_t size) {
        return &make(calltrace::TypeKind::Float, std::move(name), size);
    }
    // Pointers, references, const, arrays, ...
    calltrace::TypePtr to(calltrace::TypeKind kind, calltrace::TypePtr target) {
        calltrace::Type& type = make(kind, "");
        type.loaded.target = target;
        if (kind == calltrace::TypeKind::Pointer || calltrace::isReference(type)) type.size = 8;
        return &type;
    }
    calltrace::TypePtr pointer(calltrace::TypePtr target) { return to(calltrace::TypeKind::Pointer, target); }
    calltrace::TypePtr constant(calltrace::TypePtr target) { return to(calltrace::TypeKind::Const, target); }
    calltrace::TypePtr alias(std::string name, calltrace::TypePtr target) {
        calltrace::Type& type = make(calltrace::TypeKind::Alias, std::move(name));
        type.loaded.target = target;
        return &type;
    }
    calltrace::TypePtr array(calltrace::TypePtr element, std::optional<std::uint64_t> count) {
        calltrace::Type& type = make(calltrace::TypeKind::Array, "");
        type.loaded.target = element;
        type.loaded.count = count;
        return &type;
    }
    calltrace::TypePtr function(calltrace::TypePtr result, std::vector<calltrace::TypePtr> parameters,
                                bool variadic = false) {
        calltrace::Type& type = make(calltrace::TypeKind::Function, "");
        type.loaded.target = result;
        type.loaded.parameters = std::move(parameters);
        type.loaded.variadic = variadic;
        return &type;
    }
    calltrace::TypePtr record(std::string name, std::uint64_t size, std::vector<calltrace::Member> members,
                              calltrace::TypeKind kind = calltrace::TypeKind::Structure) {
        calltrace::Type& type = make(kind, std::move(name), size);
        type.loaded.members = std::move(members);
        type.passing = calltrace::Passing::ByValue;
        return &type;
    }
    static calltrace::Member member(std::string name, calltrace::TypePtr type, std::uint64_t offset) {
        calltrace::Member result;
        result.name = std::move(name);
        result.type = type;
        result.offset = offset;
        return result;
    }
    static calltrace::Member bits(std::string name, calltrace::TypePtr type, std::uint64_t offset, std::uint32_t size) {
        calltrace::Member result;
        result.name = std::move(name);
        result.type = type;
        result.bitOffset = offset;
        result.bitSize = size;
        return result;
    }

private:
    std::vector<std::unique_ptr<calltrace::Type>> all_;
};

}  // namespace testing_support
