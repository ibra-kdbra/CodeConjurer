// Runs a Lua script that uses C++ classes:
//
//     lua_example thermostat.lua
#include <introspective_lua.h>

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct Sensor : introspective::Introspective<Sensor> {
    MemDeclReadwrite(offset, double) = 0;
    MemDeclReadonly(name, std::string);
    explicit Sensor(std::string n) : name(std::move(n)) {}
};

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double);
    MemDeclReadonly(current, double) = 18;
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(step, () -> double) { return target += 0.5; }
    FnDecl(static clamp, (double v, double low, double high) -> double) { return v < low ? low : v > high ? high : v; }
    FnDeclGetter(heating, () const -> bool) { return current < target; }
    FnDecl(add, (std::unique_ptr<Sensor> sensor) -> Sensor&)
    {
        if (!sensor)
            throw std::invalid_argument("a sensor is needed");
        sensors.push_back(std::move(sensor));
        return *sensors.back();
    }
    FnDecl(names, () const -> std::vector<std::string>)
    {
        std::vector<std::string> result;
        for (auto const& sensor : sensors)
            result.push_back(sensor->name);
        return result;
    }
    explicit Thermostat(double t = 20) : target(t) {}

private:
    std::vector<std::unique_ptr<Sensor>> sensors;
};

int main(int argument_count, char** arguments)
{
    if (argument_count != 2) {
        std::cerr << "usage: lua_example FILE\n";
        return 2;
    }
    Thermostat kitchen;  // declared before the state, so it lives longer than all scripts
    std::unique_ptr<lua_State, void (*)(lua_State*)> const state(luaL_newstate(), &lua_close);
    lua_State* const L = state.get();
    luaL_openlibs(L);

    introspective::lua::Register<Sensor, Sensor(std::string)>(L);
    introspective::lua::Register<Thermostat, Thermostat(), Thermostat(double)>(L);
    introspective::lua::SetGlobal(L, "kitchen", std::ref(kitchen));

    if (luaL_dofile(L, arguments[1])) {
        std::cerr << luaL_tolstring(L, -1, nullptr) << '\n';  // the error can be a value of any type
        return 1;
    }
    std::cout << "C++: the target of the kitchen is " << kitchen.target << '\n';
}
