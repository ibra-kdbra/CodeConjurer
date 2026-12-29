// The members of a class, listed by the compiler.
#include <introspective.h>

#include <iostream>

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double) = 20;
    MemDeclReadonly(current, double) = 18;
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(heating, () const -> bool) { return current < target; }
};

static_assert(introspective::count<Thermostat> == 4);
static_assert(introspective::has_member<Thermostat, "step">);

int main()
{
    Thermostat kitchen;
    introspective::for_each<Thermostat>([&](auto member) {
        std::cout << member.Name;
        if constexpr (member.Kind == introspective::MemberKind::Data)
            std::cout << " = " << member.get(kitchen) << '\n';
        else
            std::cout << ": function with " << member.Arity << " parameter(s)\n";
    });
}
