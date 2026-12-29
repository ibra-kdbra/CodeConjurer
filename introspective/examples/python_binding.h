// A binding for Python 3, written with the C interface of Python alone. Use it in a module:
//
//     PyMODINIT_FUNC PyInit_house()
//     {
//         static PyModuleDef definition = {PyModuleDef_HEAD_INIT, "house", nullptr, -1, nullptr, nullptr, nullptr, nullptr, nullptr};
//         PyObject* const module = PyModule_Create(&definition);
//         if (!module || !python::add_class<Thermostat, Thermostat(), Thermostat(double)>(module))
//             return nullptr;
//         return module;
//     }
//
// Types: bool, numbers, std::string, std::optional, std::vector, reflective classes by value and by reference, and as
// results also std::unique_ptr and std::shared_ptr. A class can be used in one interpreter, not in subinterpreters.
#ifndef EXAMPLES_PYTHON_BINDING_H
#define EXAMPLES_PYTHON_BINDING_H

#ifndef PY_SSIZE_T_CLEAN
#define PY_SSIZE_T_CLEAN
#endif
#include <Python.h>

#include <introspective.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace python {

// ----- objects of reflective classes

struct Object {
    PyObject_HEAD
    void* object;
    introspective::RuntimeClass const* type;
    std::shared_ptr<void> owner;  // empty for a reference
    PyObject* whole;              // the object on which a reference depends, or null
    bool is_constant;
};

inline void destroy(PyObject* self)
{
    auto* const object = reinterpret_cast<Object*>(self);
    PyTypeObject* const type = Py_TYPE(self);
    object->owner.~shared_ptr();
    Py_XDECREF(object->whole);
    type->tp_free(self);
    Py_DECREF(type);
}

template <class Class>
inline PyTypeObject* type_of = nullptr;  // set by add_class

// The C++ object in a value of Python, or null if it is of another class.
template <class Class>
Class* object_in(PyObject* value)
{
    if (Py_TYPE(value)->tp_dealloc != &destroy)  // only the classes of this file have this function
        return nullptr;
    auto* const object = reinterpret_cast<Object*>(value);
    if (object->is_constant && !std::is_const_v<Class>)
        return nullptr;
    return static_cast<Class*>(
        object->type->ToBase(object->object, &introspective::RuntimeClassOf<std::remove_const_t<Class>>));
}

template <class Class>
PyObject* new_object(Class* object, std::shared_ptr<void> owner, PyObject* whole)
{
    using Plain = std::remove_const_t<Class>;
    if (!object)
        Py_RETURN_NONE;
    PyTypeObject* const type = type_of<Plain>;
    if (!type)
        throw std::logic_error("the class " + std::string(introspective::ShortTypeName<Plain>()) +
                               " is not part of a module");
    auto* const result = reinterpret_cast<Object*>(type->tp_alloc(type, 0));
    if (!result)
        return nullptr;
    result->object = const_cast<Plain*>(object);
    result->type = &introspective::RuntimeClassOf<Plain>;
    ::new (static_cast<void*>(&result->owner)) std::shared_ptr<void>(std::move(owner));
    Py_XINCREF(whole);
    result->whole = whole;
    result->is_constant = std::is_const_v<Class>;
    return reinterpret_cast<PyObject*>(result);
}

// ----- values

template <class Type>
struct Value;  // for a type that is missing here

template <>
struct Value<bool> {
    static constexpr introspective::Text name = "bool";
    static bool fits(PyObject* value) { return PyBool_Check(value); }
    static bool read(PyObject* value) { return value == Py_True; }
    static PyObject* give(bool value) { return PyBool_FromLong(value); }
};
template <class Number>
    requires(std::is_integral_v<Number> && !std::is_same_v<Number, bool>)
struct Value<Number> {
    static constexpr introspective::Text name = "int";
    static bool fits(PyObject* value)
    {
        if (!PyLong_Check(value) || PyBool_Check(value))
            return false;
        bool fits_in = false;
        if constexpr (std::is_signed_v<Number>) {
            int overflow = 0;
            long long const number = PyLong_AsLongLongAndOverflow(value, &overflow);
            fits_in = overflow == 0 && static_cast<long long>(static_cast<Number>(number)) == number;
        } else {
            unsigned long long const number = PyLong_AsUnsignedLongLong(value);
            fits_in = !PyErr_Occurred() && static_cast<unsigned long long>(static_cast<Number>(number)) == number;
        }
        PyErr_Clear();
        return fits_in;
    }
    static Number read(PyObject* value)
    {
        if constexpr (std::is_signed_v<Number>)
            return static_cast<Number>(PyLong_AsLongLong(value));
        else
            return static_cast<Number>(PyLong_AsUnsignedLongLong(value));
    }
    static PyObject* give(Number value)
    {
        if constexpr (std::is_signed_v<Number>)
            return PyLong_FromLongLong(value);
        else
            return PyLong_FromUnsignedLongLong(value);
    }
};
template <class Number>
    requires std::is_floating_point_v<Number>
struct Value<Number> {
    static constexpr introspective::Text name = "float";
    static bool fits(PyObject* value)
    {
        if (!PyFloat_Check(value) && (!PyLong_Check(value) || PyBool_Check(value)))
            return false;
        double const number = PyFloat_AsDouble(value);  // fails for whole numbers above 1e308
        bool const has_failed = PyErr_Occurred() != nullptr;
        PyErr_Clear();
        return !has_failed && (!std::isfinite(number) ||
                               std::fabs(number) <= static_cast<long double>(std::numeric_limits<Number>::max()));
    }
    static Number read(PyObject* value) { return static_cast<Number>(PyFloat_AsDouble(value)); }
    static PyObject* give(Number value) { return PyFloat_FromDouble(static_cast<double>(value)); }
};
template <>
struct Value<std::string> {
    static constexpr introspective::Text name = "str";
    static bool fits(PyObject* value)
    {
        bool const is_good = PyUnicode_Check(value) && PyUnicode_AsUTF8AndSize(value, nullptr);
        PyErr_Clear();
        return is_good;
    }
    static std::string read(PyObject* value)
    {
        Py_ssize_t length = 0;
        char const* const text = PyUnicode_AsUTF8AndSize(value, &length);
        return std::string(text, static_cast<std::size_t>(length));
    }
    static PyObject* give(std::string const& value)
    {
        return PyUnicode_DecodeUTF8(value.data(), static_cast<Py_ssize_t>(value.size()), nullptr);
    }
};
template <class Inner>
struct Value<std::optional<Inner>> {
    static constexpr introspective::Text name = Value<Inner>::name;
    static bool fits(PyObject* value) { return value == Py_None || Value<Inner>::fits(value); }
    static std::optional<Inner> read(PyObject* value)
    {
        return value == Py_None ? std::nullopt : std::optional<Inner>(Value<Inner>::read(value));
    }
    static PyObject* give(std::optional<Inner> const& value)
    {
        if (!value)
            Py_RETURN_NONE;
        return Value<Inner>::give(*value);
    }
};
template <class Inner>
struct Value<std::vector<Inner>> {
    static constexpr auto characters = [] {  // list of float
        std::string_view const start = "list of ", inner = Value<Inner>::name;
        std::array<char, 8 + Value<Inner>::name.size() + 1> text{};
        std::copy(inner.begin(), inner.end(), std::copy(start.begin(), start.end(), text.begin()));
        return text;
    }();
    static constexpr introspective::Text name{characters.data(), characters.size() - 1};
    static bool fits(PyObject* value)
    {
        if (!PyList_Check(value))
            return false;
        for (Py_ssize_t i = 0; i < PyList_GET_SIZE(value); ++i)
            if (!Value<Inner>::fits(PyList_GET_ITEM(value, i)))
                return false;
        return true;
    }
    static std::vector<Inner> read(PyObject* value)
    {
        std::vector<Inner> result;
        for (Py_ssize_t i = 0; i < PyList_GET_SIZE(value); ++i)
            result.push_back(Value<Inner>::read(PyList_GET_ITEM(value, i)));
        return result;
    }
    static PyObject* give(std::vector<Inner> const& value)
    {
        PyObject* const list = PyList_New(static_cast<Py_ssize_t>(value.size()));
        for (std::size_t i = 0; list && i < value.size(); ++i) {
            PyObject* const element = Value<Inner>::give(value[i]);
            if (!element) {
                Py_DECREF(list);
                return nullptr;
            }
            PyList_SET_ITEM(list, static_cast<Py_ssize_t>(i), element);
        }
        return list;
    }
};
template <class Class>
    requires introspective::Introspected<Class>
struct Value<Class> {
    static constexpr introspective::Text name = introspective::ShortTypeName<Class>();
    static bool fits(PyObject* value) { return object_in<Class const>(value) != nullptr; }
    static Class const& read(PyObject* value) { return *object_in<Class const>(value); }
    static PyObject* give(Class value)
    {
        auto owner = std::make_shared<Class>(std::move(value));
        return new_object(owner.get(), owner, nullptr);
    }
};
template <class Class>
struct Value<std::unique_ptr<Class>> {
    static PyObject* give(std::unique_ptr<Class> value) { return Value<std::shared_ptr<Class>>::give(std::move(value)); }
};
template <class Class>
struct Value<std::shared_ptr<Class>> {
    static PyObject* give(std::shared_ptr<Class> value)
    {
        return new_object(value.get(), std::const_pointer_cast<std::remove_const_t<Class>>(value), nullptr);
    }
};

inline std::string& problem()  // what the last check found
{
    static thread_local std::string text;
    return text;
}

}  // namespace python

template <>
struct introspective::ArgsMarshalling<PyCFunction> {
    template <class Arg>
    static constexpr bool is_object = introspective::Introspected<std::remove_cvref_t<Arg>>;

    template <bool isStatic, typename... Args>
    static bool PrepareExtraction([[maybe_unused]] PyObject* self, PyObject* arguments)
    {
        auto const wanted = static_cast<Py_ssize_t>(sizeof...(Args)) - (isStatic ? 0 : 1);
        if (PyTuple_GET_SIZE(arguments) != wanted) {
            python::problem() = std::to_string(wanted) + (wanted == 1 ? " argument" : " arguments") +
                                " expected, got " + std::to_string(PyTuple_GET_SIZE(arguments));
            return false;
        }
        [[maybe_unused]] std::size_t where = 0;
        return (true && ... && check<isStatic, Args>(self, arguments, where++));
    }

    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded([[maybe_unused]] PyObject* self, PyObject* arguments, std::size_t where)
    {
        using Type = std::remove_cvref_t<Arg>;
        PyObject* const value = value_at<isStatic>(self, arguments, where);
        if constexpr (is_object<Arg> && std::is_lvalue_reference_v<Arg>)
            return static_cast<Arg>(*python::object_in<std::remove_reference_t<Arg>>(value));
        else if constexpr (is_object<Arg>)
            return Type(python::Value<Type>::read(value));
        else
            return python::Value<Type>::read(value);
    }

    template <typename R>
    static PyObject* ToEmbedded([[maybe_unused]] PyObject* self, [[maybe_unused]] PyObject* arguments, R value)
    {
        if constexpr (is_object<R> && std::is_lvalue_reference_v<R>) {
            // A reference keeps alive what it depends on: the object, or the arguments of a static function.
            PyObject* whole = self ? self : arguments;
            if (self && python::object_in<std::remove_cvref_t<R> const>(self) == &value) {
                Py_INCREF(self);  // return *this
                return self;
            }
            return python::new_object(&value, nullptr, whole);
        } else {
            return python::Value<std::remove_cvref_t<R>>::give(std::forward<R>(value));
        }
    }
    static PyObject* ToEmbedded(PyObject*, PyObject*) { Py_RETURN_NONE; }

    static PyObject* FailExtracted(PyObject*, PyObject*, introspective::Refusal const& refusal)
    {
        std::string text(refusal.Name);
        if (refusal.FormCount > 1) {
            text += ": no form fits these arguments, possible are ";
            for (std::size_t i = 0; i < refusal.FormCount; ++i)
                text += (i > 0 ? ", " : "") + std::string(refusal.Forms[i]);
        } else {
            text += ": " + python::problem();
        }
        PyErr_SetString(PyExc_TypeError, text.c_str());
        return nullptr;
    }
    static PyObject* HandleException(PyObject*, PyObject*, std::exception_ptr exception)
    {
        try {
            std::rethrow_exception(exception);
        } catch (std::invalid_argument const& error) {
            PyErr_SetString(PyExc_ValueError, error.what());
        } catch (std::exception const& error) {
            PyErr_SetString(PyExc_RuntimeError, error.what());
        } catch (...) {
            PyErr_SetString(PyExc_RuntimeError, "a C++ function failed");
        }
        return nullptr;
    }
    template <typename Arg>
    static constexpr introspective::Text NameOfType()
    {
        return python::Value<std::remove_cvref_t<Arg>>::name;
    }

private:
    template <bool isStatic>
    static PyObject* value_at([[maybe_unused]] PyObject* self, PyObject* arguments, std::size_t where)
    {
        if (!isStatic && where == 0)
            return self;
        return PyTuple_GET_ITEM(arguments, static_cast<Py_ssize_t>(where) - (isStatic ? 0 : 1));
    }
    template <bool isStatic, typename Arg>
    static bool check([[maybe_unused]] PyObject* self, PyObject* arguments, std::size_t where)
    {
        using Type = std::remove_cvref_t<Arg>;
        PyObject* const value = value_at<isStatic>(self, arguments, where);
        bool fits = false;
        if constexpr (is_object<Arg> && std::is_lvalue_reference_v<Arg>)
            fits = value && python::object_in<std::remove_reference_t<Arg>>(value);
        else
            fits = value && python::Value<Type>::fits(value);
        if (!fits) {
            std::size_t const position = where + (isStatic ? 1 : 0);
            bool const is_constant = is_object<Arg> && value && python::Value<Type>::fits(value);
            python::problem() = (position == 0 ? "" : "argument " + std::to_string(position) + ": ") +
                                (is_constant ? "this object is constant"
                                             : std::string(python::Value<Type>::name) + " expected, got " +
                                                   (value ? Py_TYPE(value)->tp_name : "nothing"));
        }
        return fits;
    }
};

namespace python {

template <class Class>
struct Members {
    static constexpr auto functions =
        introspective::DispatchedFns<PyCFunction>(introspective::members<Class, introspective::All>());

    static PyObject* get(PyObject* self, void* function)
    {
        PyObject* const nothing = PyTuple_New(0);
        PyObject* const result =
            nothing ? static_cast<introspective::DispatchedFn<PyCFunction> const*>(function)->Fn(self, nothing) : nullptr;
        Py_XDECREF(nothing);
        return result;
    }
    static int set(PyObject* self, PyObject* value, void* function)
    {
        // Python knows one pointer for reading and writing, so the name leads to the function that writes.
        std::string const name(static_cast<introspective::DispatchedFn<PyCFunction> const*>(function)->Name);
        std::string const wanted = name.ends_with("=") ? name : name + "=";
        PyObject* const arguments = value ? PyTuple_Pack(1, value) : nullptr;
        if (!value)
            PyErr_SetString(PyExc_AttributeError, "a member of a C++ class cannot be deleted");
        PyObject* result = nullptr;
        for (auto const& one : functions)
            if (arguments && one.Name == wanted)
                result = one.Fn(self, arguments);
        Py_XDECREF(arguments);
        Py_XDECREF(result);
        return result ? 0 : -1;
    }

    static std::vector<PyMethodDef>& methods()
    {
        static std::vector<PyMethodDef> list = [] {
            std::vector<PyMethodDef> result;
            for (auto const& function : functions)
                if (!function.IsProperty)
                    result.push_back({function.Name, function.Fn, METH_VARARGS | (function.IsStatic ? METH_STATIC : 0), nullptr});
            result.push_back({nullptr, nullptr, 0, nullptr});
            return result;
        }();
        return list;
    }
    static std::vector<PyGetSetDef>& properties()
    {
        static std::vector<std::string> names;  // of variables that can only be written
        static std::vector<PyGetSetDef> list = [] {
            std::vector<PyGetSetDef> result;
            names.reserve(functions.size());
            for (auto const& function : functions) {
                if (!function.IsProperty)
                    continue;
                void* const pointer = const_cast<introspective::DispatchedFn<PyCFunction>*>(&function);
                if (!function.Name.ends_with("=")) {
                    result.push_back({function.Name, &get, nullptr, nullptr, pointer});
                    continue;
                }
                std::string const name(function.Name.substr(0, function.Name.size() - 1));
                bool has_reader = false;
                for (PyGetSetDef& reader : result)
                    if (name == reader.name)
                        reader.set = &set, has_reader = true;
                if (!has_reader)
                    result.push_back({names.emplace_back(name).c_str(), nullptr, &set, nullptr, pointer});
            }
            result.push_back({nullptr, nullptr, nullptr, nullptr, nullptr});
            return result;
        }();
        return list;
    }
};

template <class Class, class... Constructors>
PyObject* create(PyTypeObject*, PyObject* arguments, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords) > 0) {
        PyErr_SetString(PyExc_TypeError, "a C++ constructor has no arguments with names");
        return nullptr;
    }
    return introspective::MarshallConstructors<PyCFunction, Class, Constructors...>()(nullptr, arguments);
}

// Adds the class to a module. The result is false, with an exception of Python set, if that was not possible.
template <class Class, class... Constructors>
bool add_class(PyObject* module, char const* name = introspective::ShortTypeName<Class>())
{
    static std::string const full_name = std::string(PyModule_GetName(module)) + "." + name;
    std::vector<PyType_Slot> slots{{Py_tp_dealloc, reinterpret_cast<void*>(&destroy)},
                                   {Py_tp_methods, Members<Class>::methods().data()},
                                   {Py_tp_getset, Members<Class>::properties().data()}};
    unsigned int flags = Py_TPFLAGS_DEFAULT;
    if constexpr (sizeof...(Constructors) > 0)
        slots.push_back({Py_tp_new, reinterpret_cast<void*>(&create<Class, Constructors...>)});
    else
        flags |= Py_TPFLAGS_DISALLOW_INSTANTIATION;
    slots.push_back({0, nullptr});
    PyType_Spec specification{full_name.c_str(), static_cast<int>(sizeof(Object)), 0, flags, slots.data()};
    PyObject* const type = PyType_FromSpec(&specification);
    if (!type)
        return false;
    type_of<Class> = reinterpret_cast<PyTypeObject*>(type);  // keeps the class for the rest of the program
    return PyModule_AddObjectRef(module, name, type) == 0;
}

}  // namespace python

#endif  // EXAMPLES_PYTHON_BINDING_H
