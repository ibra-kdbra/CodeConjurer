// A binding for a very small script language, to show what a binding consists of. The language knows only numbers: a call
// has a list of numbers as arguments and one number as its result.
#include <introspective.h>

#include <iostream>
#include <vector>

struct Call {
    void* object;  // for functions that are not static
    std::vector<double> arguments;
    double result = 0;
};
using ScriptFn = int (*)(Call&);  // the type of function that the language calls: 1 result, 0 results, -1 refused

template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <class Arg>
    static constexpr bool is_object = std::is_class_v<std::remove_cvref_t<Arg>>;

    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Call& call)
    {
        return call.arguments.size() == sizeof...(Args) - (isStatic ? 0 : 1);
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Call& call, std::size_t where)
    {
        if constexpr (is_object<Arg>)
            return static_cast<Arg>(*static_cast<std::remove_reference_t<Arg>*>(call.object));
        else
            return static_cast<std::remove_cvref_t<Arg>>(call.arguments[where - (isStatic ? 0 : 1)]);
    }
    template <typename R>
    static int ToEmbedded(Call& call, R value)
    {
        call.result = double(value);
        return 1;
    }
    static int ToEmbedded(Call&) { return 0; }
    static int FailExtracted(Call&) { return -1; }
};

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double);
    MemDeclReadonly(current, double);
    MemDecl(serial, int);
    MemDeclReadwrite(static units, int);
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(step, () -> double) { return target += 0.5; }
    FnDecl(static clamp, (double v, double low, double high) -> double) { return v < low ? low : v > high ? high : v; }
    FnDecl(heating, () const -> bool) { return current < target; }
    FnDecl(reset, () -> void) { target = 20; }
    Thermostat() : target(20), current(18), serial(7) {}
};
int Thermostat::units = 1;

constexpr auto functions = introspective::MarshalledFns<ScriptFn>(Thermostat::GetMembers());

int main()
{
    for (auto const& function : functions)
        std::cout << function.ErasedSig << (function.IsStatic ? "  static\n" : "\n");

    Thermostat kitchen;
    Call call{&kitchen, {2.5}};
    for (auto const& function : functions)
        if (function.ErasedSig == "step(_)")
            std::cout << "step(2.5) returned " << function.Fn(call) << " result: " << call.result << '\n';
}
