// The module `house` for Python 3, see thermostat.py.
#include "python_binding.h"

#include <stdexcept>
#include <string>
#include <vector>

struct Sensor : introspective::Introspective<Sensor> {
    MemDeclReadwrite(offset, float) = 0;
    MemDeclReadonly(name, std::string);
    explicit Sensor(std::string n) : name(std::move(n)) {}
};

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double);
    MemDeclReadonly(current, double) = 18;
    MemDeclReadwrite(sensor, Sensor) = Sensor("window");
    MemDeclWriteonly(code, int) = 0;
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(step, () -> double) { return target += 0.5; }
    FnDecl(static clamp, (double v, double low, double high) -> double) { return v < low ? low : v > high ? high : v; }
    FnDeclGetter(heating, () const -> bool) { return current < target; }
    FnDecl(unlock, (int c) -> void)
    {
        if (c != code)
            throw std::invalid_argument("wrong code");
    }
    FnDecl(static mean, (std::vector<double> const& values) -> std::optional<double>)
    {
        double sum = 0;
        for (double const value : values)
            sum += value;
        return values.empty() ? std::nullopt : std::optional(sum / double(values.size()));
    }
    explicit Thermostat(double t = 20) : target(t) {}
};

PyMODINIT_FUNC PyInit_house()
{
    static PyModuleDef definition = {PyModuleDef_HEAD_INIT, "house", nullptr, -1, nullptr, nullptr, nullptr, nullptr, nullptr};
    PyObject* const module = PyModule_Create(&definition);
    if (!module || !python::add_class<Sensor, Sensor(std::string)>(module) ||
        !python::add_class<Thermostat, Thermostat(), Thermostat(double)>(module)) {
        Py_XDECREF(module);
        return nullptr;
    }
    return module;
}
