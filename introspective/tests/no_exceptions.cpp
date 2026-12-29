// A binding that handles exceptions, in a program that is compiled with -fno-exceptions. The exit status is 0 if the
// function was called.
#include <introspective.h>

struct Machine {
    int value = 0;
};
using ScriptFn = int (*)(Machine&);
template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Machine&) { return true; }
    template <bool isStatic, typename Arg>
    static int FromEmbedded(Machine& machine, std::size_t) { return machine.value; }
    template <typename R>
    static int ToEmbedded(Machine&, R value) { return value; }
    static int ToEmbedded(Machine&) { return 0; }
    static int FailExtracted(Machine&) { return -1; }
    static int HandleException(Machine&, std::exception_ptr) { return -2; }
};
struct Number : introspective::Introspective<Number> {
    FnDecl(static twice, (int a) -> int) { return 2 * a; }
};

int main()
{
    Machine machine{21};
    return introspective::MarshalledFns<ScriptFn>(Number::GetMembers())[0].Fn(machine) == 42 ? 0 : 1;
}
