#pragma once

#include "runtime/runtime.h"

#include <cstdint>
#include <initializer_list>
#include <string_view>

// Shared by the files that make up the built-in library.

namespace jsteps {

struct LibraryFunction {
    std::string_view name;
    NativeCode code;
    std::uint32_t length;  // as seen by the script
};

NativeFunction* makeFunction(Runtime& runtime, std::string_view name, NativeCode code, std::uint32_t length,
                             bool isConstructor = false);
void addFunctions(Runtime& runtime, Object* target, std::initializer_list<LibraryFunction> functions);
// Adds a hidden property, and with kReadOnly and kPermanent a constant.
void addValue(Runtime& runtime, Object* target, std::string_view name, Value value, unsigned limits = kHidden);
// Makes a global function with a property `prototype`.
NativeFunction* addConstructor(Runtime& runtime, std::string_view name, NativeCode code, std::uint32_t length,
                               Object* prototype);

// The value has to be a function, otherwise a TypeError is raised.
Value needFunction(Runtime& runtime, Value value);

// Fills a new runtime with the built-in objects.
void installLibrary(Runtime& runtime);
// The parts of it.
void installObjects(Runtime& runtime);
void installErrors(Runtime& runtime);
void installNumbers(Runtime& runtime);
void installStrings(Runtime& runtime);
void installArrays(Runtime& runtime);
void installJson(Runtime& runtime);

}  // namespace jsteps
