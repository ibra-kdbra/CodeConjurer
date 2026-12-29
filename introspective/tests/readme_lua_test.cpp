// The parts of the README about Lua that do not come from an example.
#include <introspective_lua.h>

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

enum class Colour { Red, Green };

template <>
struct introspective::lua::Type<Colour> {
    static constexpr introspective::Text Name = "colour";  // for the error messages
    static bool Check(lua_State* L, int index)
    {
        if (lua_type(L, index) != LUA_TSTRING)
            return false;
        std::string_view const text = lua_tostring(L, index);
        return text == "red" || text == "green";
    }
    static Colour Read(lua_State* L, int index)
    {
        return lua_tostring(L, index) == std::string_view("red") ? Colour::Red : Colour::Green;
    }
    static void Push(lua_State* L, Colour value) { lua_pushstring(L, value == Colour::Red ? "red" : "green"); }
};

namespace {

struct Lamp : introspective::Introspective<Lamp> {
    MemDeclReadwrite(colour, Colour) = Colour::Red;
    FnDecl(blink, (std::vector<Colour> const& colours) -> int) { return int(colours.size()); }
};

int twice(int number) { return 2 * number; }
std::string twice(std::string const& text) { return text + text; }

std::string run(lua_State* L, char const* script)
{
    luaL_dostring(L, script);
    std::string const result = lua_tostring(L, -1) ? lua_tostring(L, -1) : "nothing";
    lua_settop(L, 0);
    return result;
}

TEST(ReadmeLua, OwnTypesFunctionsAndSharedObjects)
{
    std::unique_ptr<lua_State, void (*)(lua_State*)> const state(luaL_newstate(), &lua_close);
    lua_State* const L = state.get();
    luaL_openlibs(L);

    introspective::lua::Register<Lamp, Lamp()>(L);

    auto const lamp = std::make_shared<Lamp>();
    introspective::lua::SetGlobal(L, "lamp", lamp);  // the script and the program share it

    constexpr auto number_or_text = introspective::lua::Wrap<static_cast<int (*)(int)>(&twice),
                                                             static_cast<std::string (*)(std::string const&)>(&twice)>();
    lua_register(L, "twice", number_or_text);

    EXPECT_EQ(run(L, "lamp.colour = 'green' return lamp:blink{'red', lamp.colour}"), "2");
    EXPECT_EQ(lamp->colour, Colour::Green);
    EXPECT_EQ(run(L, "lamp.colour = 'blue'"), "[string \"lamp.colour = 'blue'\"]:1: colour: colour expected, got string");
    EXPECT_EQ(run(L, "return twice(21) .. twice('ab')"), "42abab");
    EXPECT_EQ(introspective::lua::Read<int>(L, 1), std::nullopt);
}

}  // namespace
