// Classes for which a careless binding would make the compiler warn. This file is compiled with -Werror.
#include <introspective_lua.h>

#include <memory>
#include <string>

// Virtual functions, but no virtual destructor: the script never destroys an object as one of its base class.
struct Shape : introspective::Introspective<Shape> {
    FnDecl(virtual corners, () const -> int) = 0;
    FnDecl(self, () -> Shape&) { return *this; }
};
struct Square : introspective::Introspective<Square, Shape> {
    MemDeclReadwrite(length, double) = 1;
    FnDecl(corners, () const -> int) override { return 4; }
};
class Lonely : public introspective::Introspective<Lonely> {
public:
    FnDecl(static instance, () -> Lonely&)
    {
        static Lonely* const only = new Lonely;
        return *only;
    }
    FnDecl(name, () const noexcept -> std::string) { return "lonely"; }

private:
    ~Lonely() = default;
};

void register_classes(lua_State* L)
{
    introspective::lua::Register<Shape>(L);
    introspective::lua::Register<Square>(L);
    introspective::lua::Register<Lonely>(L);
}
