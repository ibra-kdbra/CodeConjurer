// Reflective classes for Lua 5.4.
//
//     lua_State* L = luaL_newstate();
//     introspective::lua::Register<Thermostat, Thermostat(), Thermostat(double)>(L);
//     introspective::lua::SetGlobal(L, "kitchen", std::ref(thermostat));
//
// A script can then write Thermostat.new(21), t:step(2.5), Thermostat.clamp(30, 5, 25), t.target = 22 and
// print(t.heating). Every argument is checked; each mistake is an error of Lua with a text that names the function, the
// position and the expected type.

#ifndef INTROSPECTIVE_LUA_H
#define INTROSPECTIVE_LUA_H

#include "introspective.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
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

#include <lua.hpp>

#if LUA_VERSION_NUM < 504
#error "introspective_lua.h needs Lua 5.4"
#endif

namespace introspective::lua {

// How values of a C++ type travel. For an own type write a specialisation:
//
//     template <>
//     struct introspective::lua::Type<Colour> {
//         static constexpr Text Name = "colour";                       // for error messages
//         static bool Check(lua_State* L, int index);                  // is this value good?
//         static Colour Read(lua_State* L, int index);                 // is only called if it is
//         static void Push(lua_State* L, Colour const& value);
//     };
//
// Check and Read leave the stack as it was and raise no error of Lua, they can throw exceptions instead. If Check has no
// better text, the message is "colour expected, got string". If Push only calls functions that need no memory, like
// lua_pushinteger, `static constexpr bool NeedsMemory = false;` makes the calls faster.
// A type with parts, like std::vector<Colour>, names the type of its parts `Inner`.
template <class Value>
struct Type {
    using Unknown = Value;
    static constexpr Text Name = "unknown type";
    static bool Check(lua_State*, int) { return false; }
    static Value& Read(lua_State*, int);
    static void Push(lua_State*, Value const&) {}
};

namespace detail {

using namespace introspective::detail;

// The type for which a specialisation of Type is missing: for std::vector<Colour> it is Colour.
template <class Value>
consteval auto find_unknown() noexcept
{
    if constexpr (requires { typename Type<Value>::Unknown; })
        return std::type_identity<Value>();
    else if constexpr (requires { typename Type<Value>::Inner; })
        return find_unknown<typename Type<Value>::Inner>();
    else
        return std::type_identity<void>();
}
template <class Unknown>
struct NoTypeFor {
    static_assert(std::is_void_v<Unknown>,
                  "introspective: Lua cannot handle this C++ type yet. Write a specialisation of "
                  "introspective::lua::Type for it, as the README shows, or mark the member as NotOffered");
};
template <class Value>
constexpr bool is_checked = sizeof(NoTypeFor<typename decltype(find_unknown<Value>())::type>) > 0;

// ---------------------------------------------------------------------------------------------------------------------
// Why an argument does not fit. The checks only note the reason; the text is written when it is certain that no other
// form of the function fits. Nothing here owns memory, so a jump of Lua over it does no harm.

struct Reason {
    enum Kind {
        Other,
        Count,
        NoObject,
        NotWhole,
        OutOfRange,
        ZeroByte,
        Constant,
        GivenAway,
        LostOwner,
        NotOwned,
        NotVirtual,
        NotAList,
        Stack
    };
    struct Step {  // where in a table: an index, or 0 and a name, which is a copy because the table can change
        lua_Integer index;
        char name[44];
    };
    Kind kind;
    int position;           // of the argument, counted from 1
    int fewest, most, got;  // for Count
    Text expected;
    Text found;
    lua_Number number;
    lua_Integer low, high;
    int depth;
    Step path[4];

    void add_step(lua_Integer index, char const* name) noexcept
    {
        if (depth < 4) {
            Step& step = path[depth];
            step.index = index;
            if (name && std::snprintf(step.name, sizeof step.name, "%s", name) >= int(sizeof step.name))
                std::snprintf(step.name + sizeof step.name - 4, 4, "...");
        }
        ++depth;
    }
};
inline thread_local constinit Reason reason{};

inline bool fail(Reason::Kind kind) noexcept
{
    reason.kind = kind;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Objects of reflective classes. All that Lua holds is a Handle in the memory of a userdata. Its metatable belongs to
// the class and contains a pointer to its RuntimeClass; scripts have no way to make such a table.

enum class Owner { Other, Script, Shared };

struct Handle {
    void* object;  // an object of the class `type`; null after it was given to C++
    RuntimeClass const* type;
    Owner owner = Owner::Other;
    bool is_constant;
    std::uint64_t used_in = 0;     // the last call that had this object, or a part of it, as an argument
    std::shared_ptr<void> shared;  // for Owner::Shared

    Handle(void* object_, RuntimeClass const* type_, bool is_constant_) noexcept
        : object(object_), type(type_), is_constant(is_constant_)
    {
    }
    Handle(Handle const&) = delete;
    void release() noexcept
    {
        void* const old = std::exchange(object, nullptr);
        if (old && owner == Owner::Script)
            type->Destroy(old);
        owner = Owner::Other;
        shared.reset();
    }
};

inline char const metatable_marker = 0;

inline Handle* handle_at(lua_State* L, int index) noexcept
{
    if (lua_type(L, index) != LUA_TUSERDATA || !lua_getmetatable(L, index))
        return nullptr;
    bool const is_ours = lua_rawgetp(L, -1, &metatable_marker) == LUA_TLIGHTUSERDATA;
    lua_pop(L, 2);
    return is_ours ? static_cast<Handle*>(lua_touserdata(L, index)) : nullptr;
}

inline Text name_of_value(lua_State* L, int index) noexcept
{
    if (Handle const* const handle = handle_at(L, index))
        return handle->type->Name;
    return lua_type(L, index) == LUA_TNONE ? Text("nothing") : Text(luaL_typename(L, index));
}

constexpr int stack_space = 12;  // enough for the functions here that look at one value or push one

// The objects on which a reference depends that a C++ function returned: `car:engine()` must keep the car alive. The user
// value of a handle that does not own its object is the owner, or a table with several owners as keys.
template <class Function>
void for_each_owner(lua_State* L, int index, Function function)
{
    int const kind = lua_getiuservalue(L, index, 1);
    if (kind == LUA_TUSERDATA) {
        function(*static_cast<Handle*>(lua_touserdata(L, -1)));
    } else if (kind == LUA_TTABLE) {
        for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
            function(*static_cast<Handle*>(lua_touserdata(L, -2)));
    }
    lua_pop(L, 1);
}

// Finds the object of the wanted class in the value at `index`, or notes why there is none.
template <class Class>
Class* object_at(lua_State* L, int index, bool may_be_constant) noexcept
{
    Handle const* const handle = handle_at(L, index);
    if (!handle)
        return fail(Reason::Other), nullptr;
    if (!handle->object)
        return fail(Reason::GivenAway), nullptr;
    void* const object = handle->type->ToBase(handle->object, &RuntimeClassOf<std::remove_const_t<Class>>);
    if (!object)
        return fail(Reason::Other), nullptr;
    if (handle->is_constant && !may_be_constant)
        return fail(Reason::Constant), nullptr;
    if (handle->owner == Owner::Other) {
        // If C++ got an owner with a std::unique_ptr, the object may be destroyed.
        bool is_lost = false;
        for_each_owner(L, index, [&](Handle const& owner) { is_lost |= !owner.object; });
        if (is_lost)
            return fail(Reason::LostOwner), nullptr;
    }
    return static_cast<Class*>(object);
}

// Each call has a number, to find out whether an object that is given to C++ is used in the same call, in whatever
// way: the function could destroy what it works with. The numbers of different threads are different.
inline constinit std::atomic<std::uint64_t> threads_with_calls{0};
inline thread_local constinit std::uint64_t call_number = 0;

inline void begin_call() noexcept
{
    if (call_number++ == 0)
        call_number = ++threads_with_calls << 40;
}

// The object for an argument that was checked. It is only missing if another argument of this call took it away.
template <class Class>
Class* use_object(lua_State* L, int index)
{
    Class* const object = object_at<Class>(L, index, std::is_const_v<Class>);
    if (!object)
        throw std::invalid_argument("an object cannot be given away and used in the same call");
    Handle* const handle = handle_at(L, index);
    handle->used_in = call_number;
    if (handle->owner == Owner::Other)
        for_each_owner(L, index, [](Handle& owner) { owner.used_in = call_number; });
    return object;
}

// While a result is pushed: the arguments of the function are the values 1 to argument_count of the stack.
inline thread_local constinit int argument_count = 0;

inline void push_owner_of(lua_State* L, int index)
{
    Handle const* const handle = handle_at(L, index);
    if (!handle)
        lua_pushnil(L);
    else if (handle->owner == Owner::Other)
        lua_getiuservalue(L, index, 1);
    else
        lua_pushvalue(L, index);
}

inline void add_owner(lua_State* L, int table)  // takes an owner or a table of owners from the top
{
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            lua_pop(L, 1);
            lua_pushvalue(L, -1);
            lua_pushboolean(L, 1);
            lua_rawset(L, table);
        }
        lua_pop(L, 1);
    } else {
        lua_pushboolean(L, 1);
        lua_rawset(L, table);
    }
}

// Adds the owner of the handle at `index` to `owners`, which is nil, one owner, or a table with several.
inline void add_owner_of(lua_State* L, int owners, int index)
{
    push_owner_of(L, index);
    if (lua_isnil(L, -1) || lua_rawequal(L, -1, owners)) {
        lua_pop(L, 1);
    } else if (lua_isnil(L, owners)) {
        lua_replace(L, owners);
    } else {
        lua_createtable(L, 0, 2);
        int const together = lua_gettop(L);
        lua_pushvalue(L, owners);
        add_owner(L, together);
        lua_replace(L, owners);  // now `owners` is a table with the owners until now
        add_owner(L, owners);
    }
}

// The same for all handles in a table and in the tables in it.
inline void add_owners_in(lua_State* L, int owners, int table)
{
    // All tables that were found are in `found`: as a list, and as keys, because the type of a user can allow tables
    // that contain each other.
    lua_createtable(L, 1, 1);
    int const found = lua_gettop(L);
    lua_Integer count = 0;
    auto const add_table = [&](int index) {
        lua_pushvalue(L, index);
        bool const is_new = lua_rawget(L, found) == LUA_TNIL;
        lua_pop(L, 1);
        if (is_new) {
            lua_pushvalue(L, index);
            lua_rawseti(L, found, ++count);
            lua_pushvalue(L, index);
            lua_pushboolean(L, 1);
            lua_rawset(L, found);
        }
    };
    add_table(table);
    for (lua_Integer i = 1; i <= count; ++i) {
        lua_rawgeti(L, found, i);
        int const current = lua_gettop(L);
        for (lua_pushnil(L); lua_next(L, current); lua_pop(L, 1)) {
            if (lua_istable(L, -1))
                add_table(lua_gettop(L));
            else
                add_owner_of(L, owners, lua_gettop(L));
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

inline void keep_arguments_alive(lua_State* L)  // the new handle is at the top
{
    int const handle = lua_gettop(L);
    int const count = argument_count < handle ? argument_count : handle - 1;
    if (!lua_checkstack(L, 2 * stack_space))
        throw std::length_error("the stack of Lua is full");
    lua_pushnil(L);
    int const owners = lua_gettop(L);
    for (int i = 1; i <= count; ++i) {
        if (lua_istable(L, i))
            add_owners_in(L, owners, i);
        else
            add_owner_of(L, owners, i);
    }
    lua_setiuservalue(L, handle, 1);
}

// Pushes a handle that does not own the object. This function can leave with a jump if Lua has no memory left, so its
// callers must not have C++ objects of their own.
template <class Class>
Handle* new_handle(lua_State* L, Class* object)
{
    using Plain = std::remove_const_t<Class>;
    if (!lua_checkstack(L, stack_space))
        throw std::length_error("the stack of Lua is full");
    // The metatable comes first: if the class is unknown, nothing has happened yet.
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &RuntimeClassOf<Plain>) != LUA_TTABLE) {
        lua_pop(L, 1);
        throw std::logic_error("the class " + std::string(ShortTypeName<Plain>()) + " is not registered in Lua");
    }
    void* const memory = lua_newuserdatauv(L, sizeof(Handle), 1);
    static_assert(alignof(Handle) <= alignof(lua_Number) || alignof(Handle) <= alignof(void*));
    Handle* const handle =
        ::new (memory) Handle(const_cast<Plain*>(object), &RuntimeClassOf<Plain>, std::is_const_v<Class>);
    lua_insert(L, -2);
    lua_setmetatable(L, -2);
    return handle;
}

template <class Class>
void push_reference(lua_State* L, Class* object)
{
    if (!object) {
        lua_pushnil(L);
        return;
    }
    // A function that returns *this gives the same value back, not a new one.
    int const top = lua_gettop(L);
    for (int i = 1; i <= argument_count && i <= top; ++i) {
        Handle const* const handle = handle_at(L, i);
        if (handle && handle->object == object && handle->type == &RuntimeClassOf<std::remove_const_t<Class>> &&
            handle->is_constant == std::is_const_v<Class>) {
            lua_pushvalue(L, i);
            return;
        }
    }
    new_handle(L, object);
    keep_arguments_alive(L);
}

// Gives the object to the script. The handle is created first: if there is no memory for it, the object still has an
// owner in C++.
template <class Class>
void push_unique(lua_State* L, std::unique_ptr<Class>& object)
{
    if (!object) {
        lua_pushnil(L);
        return;
    }
    static_assert(RuntimeClassMaker<std::remove_const_t<Class>>::can_destroy,
                  "introspective: Lua could not destroy an object of this class");
    new_handle(L, object.get())->owner = Owner::Script;
    object.release();
}

template <class Class>
void push_shared(lua_State* L, std::shared_ptr<Class> const& object)
{
    if (!object) {
        lua_pushnil(L);
        return;
    }
    Handle* const handle = new_handle(L, object.get());
    handle->shared = std::const_pointer_cast<std::remove_const_t<Class>>(object);
    handle->owner = Owner::Shared;
}

// ---------------------------------------------------------------------------------------------------------------------
// Texts for types: "list of number", "Lamp or nil"

template <class Inner>
struct ListName {
    static constexpr void write(auto& output)
    {
        output.add(std::string_view("list of "));
        output.add(std::string_view(Type<Inner>::Name));
    }
};
template <class Inner>
struct TableName {
    static constexpr void write(auto& output)
    {
        output.add(std::string_view("table of "));
        output.add(std::string_view(Type<Inner>::Name));
    }
};
template <class Inner>
struct OptionalName {
    static constexpr void write(auto& output)
    {
        output.add(std::string_view(Type<Inner>::Name));
        output.add(std::string_view(" or nil"));
    }
};
template <class Class>
struct ClassOrNil {
    static constexpr void write(auto& output)
    {
        output.add(std::string_view(ShortTypeName<Class>()));
        output.add(std::string_view(" or nil"));
    }
};

// Checks the value at the top, which is a part of a table. If it does not fit, notes what it is and where it was.
template <class Inner>
bool check_part(lua_State* L, lua_Integer index, char const* name)
{
    int const depth_before = reason.depth;
    reason.depth = 0;
    reason.kind = Reason::Other;
    if (Type<Inner>::Check(L, lua_gettop(L))) {
        reason.depth = depth_before;
        return true;
    }
    if (reason.depth == 0) {
        reason.expected = Type<Inner>::Name;
        reason.found = name_of_value(L, -1);
        if (lua_type(L, -1) == LUA_TNUMBER)
            reason.number = lua_tonumber(L, -1);
    }
    reason.add_step(index, name);
    return false;
}

template <class Value>
concept TextMap = requires(Value& map, std::string key) {
    typename Value::mapped_type;
    requires std::is_same_v<typename Value::key_type, std::string>;
    map.emplace(std::move(key), std::declval<typename Value::mapped_type>());
    map.size();
};

template <class Value>
concept Number = std::is_arithmetic_v<Value> && !std::is_same_v<Value, bool>;

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// The types that are known

template <>
struct Type<bool> {
    static constexpr Text Name = "boolean";
    static constexpr bool NeedsMemory = false;
    static bool Check(lua_State* L, int index) { return lua_isboolean(L, index) || detail::fail(detail::Reason::Other); }
    static bool Read(lua_State* L, int index) { return lua_toboolean(L, index) != 0; }
    static void Push(lua_State* L, bool value) { lua_pushboolean(L, value); }
};

template <class Value>
    requires(detail::Number<Value> && std::is_floating_point_v<Value>)
struct Type<Value> {
    static constexpr Text Name = "number";
    static constexpr bool NeedsMemory = false;
    static bool Check(lua_State* L, int index)
    {
        if (lua_type(L, index) != LUA_TNUMBER)
            return detail::fail(detail::Reason::Other);
        lua_Number const number = lua_tonumber(L, index);
        if (std::isfinite(number) && std::fabs(number) > static_cast<long double>(std::numeric_limits<Value>::max())) {
            detail::reason.low = detail::reason.high = 0;
            return detail::fail(detail::Reason::OutOfRange);
        }
        return true;
    }
    static Value Read(lua_State* L, int index) { return static_cast<Value>(lua_tonumber(L, index)); }
    static void Push(lua_State* L, Value value) { lua_pushnumber(L, static_cast<lua_Number>(value)); }
};

template <class Value>
    requires(detail::Number<Value> && std::is_integral_v<Value> && sizeof(Value) <= sizeof(lua_Integer))
struct Type<Value> {
    static constexpr Text Name = "number";
    static constexpr bool NeedsMemory = false;
    static constexpr lua_Integer lowest = static_cast<lua_Integer>(std::numeric_limits<Value>::min());
    static constexpr lua_Integer highest =
        std::cmp_less(std::numeric_limits<lua_Integer>::max(), +std::numeric_limits<Value>::max())
            ? std::numeric_limits<lua_Integer>::max()
            : static_cast<lua_Integer>(std::numeric_limits<Value>::max());

    static bool Check(lua_State* L, int index)
    {
        if (lua_type(L, index) != LUA_TNUMBER)
            return detail::fail(detail::Reason::Other);
        int is_whole = 0;
        lua_Integer const number = lua_tointegerx(L, index, &is_whole);
        lua_Number const with_fraction = lua_tonumber(L, index);
        if (!is_whole && (std::isnan(with_fraction) || std::isinf(with_fraction) || std::floor(with_fraction) != with_fraction))
            return detail::fail(detail::Reason::NotWhole);
        if (!is_whole || number < lowest || number > highest) {
            detail::reason.low = lowest;
            detail::reason.high = highest;
            return detail::fail(detail::Reason::OutOfRange);
        }
        return true;
    }
    static Value Read(lua_State* L, int index) { return static_cast<Value>(lua_tointeger(L, index)); }
    static void Push(lua_State* L, Value value)
    {
        if (std::cmp_greater(+value, std::numeric_limits<lua_Integer>::max()))
            throw std::range_error("the number " + std::to_string(+value) + " is too large for Lua");
        lua_pushinteger(L, static_cast<lua_Integer>(value));
    }
};

template <class Value>
    requires std::is_enum_v<Value>
struct Type<Value> {
    using Number = std::underlying_type_t<Value>;
    using AsNumber = Type<std::conditional_t<std::is_same_v<Number, bool>, unsigned char, Number>>;
    static constexpr Text Name = "number";
    static constexpr bool NeedsMemory = false;
    static bool Check(lua_State* L, int index) { return AsNumber::Check(L, index); }
    static Value Read(lua_State* L, int index) { return static_cast<Value>(AsNumber::Read(L, index)); }
    static void Push(lua_State* L, Value value) { Type<decltype(+static_cast<Number>(value))>::Push(L, +static_cast<Number>(value)); }
};

// Texts. A std::string_view or a char const* points into the memory of Lua and is good until the function returns.
template <>
struct Type<std::string_view> {
    static constexpr Text Name = "string";
    static bool Check(lua_State* L, int index)
    {
        return lua_type(L, index) == LUA_TSTRING || detail::fail(detail::Reason::Other);
    }
    static std::string_view Read(lua_State* L, int index)
    {
        std::size_t length = 0;
        char const* const text = lua_tolstring(L, index, &length);
        return {text, length};
    }
    static void Push(lua_State* L, std::string_view value) { lua_pushlstring(L, value.data(), value.size()); }
};
template <>
struct Type<std::string> : Type<std::string_view> {
    static std::string Read(lua_State* L, int index) { return std::string(Type<std::string_view>::Read(L, index)); }
};
template <>
struct Type<char const*> {
    static constexpr Text Name = "string";
    static bool Check(lua_State* L, int index)
    {
        if (!Type<std::string_view>::Check(L, index))
            return false;
        return Type<std::string_view>::Read(L, index).find('\0') == std::string_view::npos ||
               detail::fail(detail::Reason::ZeroByte);
    }
    static char const* Read(lua_State* L, int index) { return lua_tostring(L, index); }
    static void Push(lua_State* L, char const* value) { lua_pushstring(L, value); }  // a null pointer becomes nil
};

template <class Value>
struct Type<std::optional<Value>> {
    using Inner = Value;
    static constexpr Text Name = detail::Written<detail::OptionalName<Inner>>::text;
    static bool Check(lua_State* L, int index) { return lua_isnoneornil(L, index) || Type<Inner>::Check(L, index); }
    static std::optional<Inner> Read(lua_State* L, int index)
    {
        if (lua_isnoneornil(L, index))
            return std::nullopt;
        return std::optional<Inner>(Type<Inner>::Read(L, index));
    }
    template <class Source>
        requires std::is_same_v<std::remove_cvref_t<Source>, std::optional<Inner>>
    static void Push(lua_State* L, Source&& value)
    {
        if (value)
            Type<Inner>::Push(L, *std::forward<Source>(value));
        else
            lua_pushnil(L);
    }
};

// A table with the keys 1 to n.
template <class Element, class Allocator>
struct Type<std::vector<Element, Allocator>> {
    using Inner = Element;
    static constexpr Text Name = detail::Written<detail::ListName<Inner>>::text;
    static bool Check(lua_State* L, int index)
    {
        if (!lua_istable(L, index))
            return detail::fail(detail::Reason::Other);
        if (!lua_checkstack(L, detail::stack_space))
            return detail::fail(detail::Reason::Stack);
        int const table = lua_absindex(L, index);
        lua_Integer const length = static_cast<lua_Integer>(lua_rawlen(L, table));
        lua_Integer unseen_keys = 0;
        for (lua_pushnil(L); lua_next(L, table); lua_pop(L, 1))
            ++unseen_keys;
        for (lua_Integer i = 1; i <= length; ++i) {
            if (lua_rawgeti(L, table, i) != LUA_TNIL)
                --unseen_keys;
            bool const fits = detail::check_part<Inner>(L, i, nullptr);
            lua_pop(L, 1);
            if (!fits)
                return false;
        }
        return unseen_keys == 0 || detail::fail(detail::Reason::NotAList);
    }
    static std::vector<Inner, Allocator> Read(lua_State* L, int index)
    {
        int const table = lua_absindex(L, index);
        lua_Integer const length = static_cast<lua_Integer>(lua_rawlen(L, table));
        std::vector<Inner, Allocator> result;
        result.reserve(static_cast<std::size_t>(length));
        for (lua_Integer i = 1; i <= length; ++i) {
            lua_rawgeti(L, table, i);
            result.push_back(Type<Inner>::Read(L, lua_gettop(L)));
            lua_pop(L, 1);
        }
        return result;
    }
    template <class Value>
        requires std::is_same_v<std::remove_cvref_t<Value>, std::vector<Inner, Allocator>>
    static void Push(lua_State* L, Value&& value)
    {
        if (!lua_checkstack(L, detail::stack_space))
            throw std::length_error("the stack of Lua is full");
        lua_createtable(L, value.size() < 1000000 ? static_cast<int>(value.size()) : 1000000, 0);
        for (std::size_t i = 0; i < value.size(); ++i) {
            if constexpr (std::is_lvalue_reference_v<Value> || std::is_same_v<Inner, bool>)
                Type<Inner>::Push(L, value[i]);
            else
                Type<Inner>::Push(L, std::move(value[i]));
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
    }
};

// std::map<std::string, T> and other containers with these functions: a table whose keys are texts.
template <class Value>
    requires detail::TextMap<Value>
struct Type<Value> {
    using Inner = typename Value::mapped_type;
    static constexpr Text Name = detail::Written<detail::TableName<Inner>>::text;
    static bool Check(lua_State* L, int index)
    {
        if (!lua_istable(L, index))
            return detail::fail(detail::Reason::Other);
        if (!lua_checkstack(L, detail::stack_space))
            return detail::fail(detail::Reason::Stack);
        int const table = lua_absindex(L, index);
        for (lua_pushnil(L); lua_next(L, table); lua_pop(L, 1)) {
            if (lua_type(L, -2) != LUA_TSTRING) {
                lua_pop(L, 2);
                return detail::fail(detail::Reason::NotAList);
            }
            if (!detail::check_part<Inner>(L, 0, lua_tostring(L, -2))) {
                lua_pop(L, 2);
                return false;
            }
        }
        return true;
    }
    static Value Read(lua_State* L, int index)
    {
        int const table = lua_absindex(L, index);
        Value result;
        for (lua_pushnil(L); lua_next(L, table); lua_pop(L, 1))
            result.emplace(Type<std::string>::Read(L, -2), Type<Inner>::Read(L, lua_gettop(L)));
        return result;
    }
    template <class Source>
        requires std::is_same_v<std::remove_cvref_t<Source>, Value>
    static void Push(lua_State* L, Source&& value)
    {
        if (!lua_checkstack(L, detail::stack_space))
            throw std::length_error("the stack of Lua is full");
        lua_createtable(L, 0, value.size() < 1000000 ? static_cast<int>(value.size()) : 1000000);
        for (auto& [key, inner] : value) {
            lua_pushlstring(L, key.data(), key.size());
            if constexpr (std::is_lvalue_reference_v<Source>)
                Type<Inner>::Push(L, inner);
            else
                Type<Inner>::Push(L, std::move(inner));
            lua_rawset(L, -3);
        }
    }
};

// Reflective classes. By value: the script gets an object of its own.
template <class Class>
    requires Introspected<Class>
struct Type<Class> {
    static constexpr Text Name = ShortTypeName<Class>();
    static bool Check(lua_State* L, int index) { return detail::object_at<Class const>(L, index, true) != nullptr; }
    static Class const& Read(lua_State* L, int index) { return *detail::use_object<Class const>(L, index); }
    template <class Value>
        requires std::is_same_v<std::remove_cvref_t<Value>, Class>
    static void Push(lua_State* L, Value&& value)
    {
        static_assert(std::is_constructible_v<Class, Value&&>,
                      "introspective: an object of this class cannot be copied or moved to Lua; return a reference, a "
                      "std::unique_ptr or a std::shared_ptr");
        static_assert(detail::RuntimeClassMaker<Class>::can_destroy,
                      "introspective: Lua could not destroy an object of this class");
        if constexpr (std::is_constructible_v<Class, Value&&>) {
            detail::Handle* const handle = detail::new_handle<Class>(L, nullptr);
            handle->object = new Class(std::forward<Value>(value));
            handle->owner = detail::Owner::Script;
        }
    }
};

// std::ref(object): the script uses the object of C++, which has to live longer than the script needs it.
template <class Class>
    requires Introspected<std::remove_const_t<Class>>
struct Type<std::reference_wrapper<Class>> {
    static constexpr Text Name = ShortTypeName<std::remove_const_t<Class>>();
    static bool Check(lua_State* L, int index) { return detail::object_at<Class>(L, index, std::is_const_v<Class>); }
    static std::reference_wrapper<Class> Read(lua_State* L, int index)
    {
        return *detail::use_object<Class>(L, index);
    }
    static void Push(lua_State* L, std::reference_wrapper<Class> object) { detail::push_reference(L, &object.get()); }
};

// A pointer is like a reference, but may be null, which is nil in Lua.
template <class Class>
    requires Introspected<std::remove_const_t<Class>>
struct Type<Class*> {
    static constexpr Text Name = detail::Written<detail::ClassOrNil<std::remove_const_t<Class>>>::text;
    static bool Check(lua_State* L, int index)
    {
        return lua_isnil(L, index) || detail::object_at<Class>(L, index, std::is_const_v<Class>);
    }
    static Class* Read(lua_State* L, int index)
    {
        return lua_isnil(L, index) ? nullptr : detail::use_object<Class>(L, index);
    }
    static void Push(lua_State* L, Class* object) { detail::push_reference(L, object); }
};

// std::unique_ptr: the object changes its owner. A script can give away what it owns itself.
template <class Class>
    requires Introspected<std::remove_const_t<Class>>
struct Type<std::unique_ptr<Class>> {
    static constexpr Text Name = detail::Written<detail::ClassOrNil<std::remove_const_t<Class>>>::text;
    static bool Check(lua_State* L, int index)
    {
        if (lua_isnil(L, index))
            return true;
        if (!detail::object_at<Class>(L, index, std::is_const_v<Class>))
            return false;
        detail::Handle const* const handle = detail::handle_at(L, index);
        bool const can_destroy = handle->type == &RuntimeClassOf<std::remove_const_t<Class>> ||
                                 std::has_virtual_destructor_v<Class>;
        if (handle->owner != detail::Owner::Script)
            return detail::fail(detail::Reason::NotOwned);
        return can_destroy || detail::fail(detail::Reason::NotVirtual);
    }
    static std::unique_ptr<Class> Read(lua_State* L, int index)
    {
        if (lua_isnil(L, index))
            return nullptr;
        // The same object can be given twice in one call, so it is looked at again.
        Class* const object = detail::object_at<Class>(L, index, std::is_const_v<Class>);
        if (!object)
            throw std::invalid_argument("the same object was given away twice");
        // In s:eat(s), s:eat(s.part) or eat({s}, s) the function could destroy the object that it works with. Direct
        // arguments are compared here, so that the script keeps the object if there is such a mistake.
        detail::Handle* const handle = detail::handle_at(L, index);
        bool is_used = handle->used_in == detail::call_number;
        int const position = lua_absindex(L, index);
        for (int i = lua_gettop(L); i > 0; --i)
            is_used |= i != position && lua_rawequal(L, i, position);
        if (is_used)
            throw std::invalid_argument("an object cannot be given away and used in the same call");
        handle->object = nullptr;
        handle->owner = detail::Owner::Other;
        return std::unique_ptr<Class>(object);
    }
    static void Push(lua_State* L, std::unique_ptr<Class>&& object) { detail::push_unique(L, object); }
    static void Push(lua_State* L, std::unique_ptr<Class> const& object) { detail::push_reference(L, object.get()); }
    static void Push(lua_State* L, std::unique_ptr<Class> const&& object) = delete;  // would destroy the object at once
};

// std::shared_ptr: script and C++ own the object together.
template <class Class>
    requires Introspected<std::remove_const_t<Class>>
struct Type<std::shared_ptr<Class>> {
    static constexpr Text Name = detail::Written<detail::ClassOrNil<std::remove_const_t<Class>>>::text;
    static bool Check(lua_State* L, int index)
    {
        if (lua_isnil(L, index))
            return true;
        if (!detail::object_at<Class>(L, index, std::is_const_v<Class>))
            return false;
        return detail::handle_at(L, index)->owner != detail::Owner::Other || detail::fail(detail::Reason::NotOwned);
    }
    static std::shared_ptr<Class> Read(lua_State* L, int index)
    {
        if (lua_isnil(L, index))
            return nullptr;
        Class* const object = detail::use_object<Class>(L, index);
        detail::Handle* const handle = detail::handle_at(L, index);
        if (handle->owner == detail::Owner::Script) {
            void* const owned = std::exchange(handle->object, nullptr);
            handle->owner = detail::Owner::Other;
            handle->shared = handle->type->Share(owned);  // destroys the object if there is no memory
            handle->owner = detail::Owner::Shared;
            handle->object = owned;
        }
        return std::shared_ptr<Class>(handle->shared, object);
    }
    static void Push(lua_State* L, std::shared_ptr<Class> const& object) { detail::push_shared(L, object); }
};

namespace detail {

// ---------------------------------------------------------------------------------------------------------------------
// Parameters and results of functions

template <class Argument>
constexpr bool is_object = Introspected<std::remove_cvref_t<Argument>>;

template <class Argument>
constexpr bool is_changeable_reference =
    std::is_lvalue_reference_v<Argument> && !std::is_const_v<std::remove_reference_t<Argument>>;

template <class Argument>
struct ParameterType {
    using Plain = std::remove_cvref_t<Argument>;
    static_assert(is_checked<Plain>);
    static_assert(is_object<Argument> || !is_changeable_reference<Argument>,
                  "introspective: a script has no variable for a parameter like `int&`. Return the value instead, or "
                  "mark the function as NotOffered");
    static_assert(!is_object<Argument> || std::is_lvalue_reference_v<Argument> || std::is_copy_constructible_v<Plain>,
                  "introspective: a parameter of this class would need a copy, but it cannot be copied. Use a "
                  "reference or a std::unique_ptr");

    static bool check(lua_State* L, int index)
    {
        if constexpr (is_object<Argument>)
            return object_at<Plain>(L, index, !is_changeable_reference<Argument>) != nullptr;
        else
            return Type<Plain>::Check(L, index);
    }
    static decltype(auto) read(lua_State* L, int index)
    {
        if constexpr (is_object<Argument> && std::is_lvalue_reference_v<Argument>)
            return static_cast<Argument>(
                *use_object<std::conditional_t<is_changeable_reference<Argument>, Plain, Plain const>>(L, index));
        else if constexpr (is_object<Argument> && std::is_rvalue_reference_v<Argument>)
            return Plain(Type<Plain>::Read(L, index));
        else
            return Type<Plain>::Read(L, index);
    }
};

template <class Argument>
constexpr bool may_be_missing = false;
template <class Inner>
constexpr bool may_be_missing<std::optional<Inner>> = true;

// How many arguments have to be there at least: optional ones at the end can be left out.
template <class... Arguments>
constexpr int fewest_arguments = [] {
    int fewest = 0, position = 0;
    for (bool const can_be_missing : std::initializer_list<bool>{true, may_be_missing<std::remove_cvref_t<Arguments>>...}) {
        if (!can_be_missing)
            fewest = position;
        ++position;
    }
    return fewest;
}();

template <class Argument>
bool check_argument(lua_State* L, int index, bool is_method)
{
    reason.kind = Reason::Other;  // the Check of a user need not say more
    if (ParameterType<Argument>::check(L, index))
        return true;
    reason.position = is_method ? index - 1 : index;
    if (reason.depth == 0) {
        reason.expected = Type<std::remove_cvref_t<Argument>>::Name;
        reason.found = name_of_value(L, index);
        if (lua_type(L, index) == LUA_TNUMBER)
            reason.number = lua_tonumber(L, index);
    }
    if (is_method && index == 1 && !handle_at(L, 1))
        reason.kind = Reason::NoObject;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Error messages. They are built on the stack of Lua.

inline void add_number(luaL_Buffer& buffer, lua_Number number)
{
    char text[40];
    std::snprintf(text, sizeof text, "%.14g", static_cast<double>(number));
    luaL_addstring(&buffer, text);
}
inline void add_integer(luaL_Buffer& buffer, lua_Integer number)
{
    char text[40];
    std::snprintf(text, sizeof text, LUA_INTEGER_FMT, static_cast<LUAI_UACINT>(number));
    luaL_addstring(&buffer, text);
}
inline void add_text(luaL_Buffer& buffer, std::string_view text) { luaL_addlstring(&buffer, text.data(), text.size()); }

inline void add_count(luaL_Buffer& buffer, Reason const& reason, bool is_static, bool first_is_object)
{
    if (reason.fewest != reason.most) {
        add_integer(buffer, reason.fewest);
        add_text(buffer, " to ");
    }
    add_integer(buffer, reason.most);
    add_text(buffer, reason.most == 1 ? " argument expected, got " : " arguments expected, got ");
    add_integer(buffer, reason.got);
    if (is_static && first_is_object && reason.got == reason.most + 1)
        add_text(buffer, " (this function needs no object, so it is called with '.', not with ':')");
}

inline void add_reason(luaL_Buffer& buffer, Reason const& reason)
{
    switch (reason.kind) {
    case Reason::NotWhole:
        add_text(buffer, "whole number expected, got ");
        add_number(buffer, reason.number);
        break;
    case Reason::OutOfRange:
        if (reason.low == reason.high) {
            add_text(buffer, "smaller number expected, got ");
        } else {
            add_text(buffer, "number from ");
            add_integer(buffer, reason.low);
            add_text(buffer, " to ");
            add_integer(buffer, reason.high);
            add_text(buffer, " expected, got ");
        }
        add_number(buffer, reason.number);
        break;
    case Reason::ZeroByte: add_text(buffer, "string without zero bytes expected"); break;
    case Reason::Constant:
        add_text(buffer, "this ");
        add_text(buffer, reason.found);
        add_text(buffer, " is constant and cannot be changed");
        break;
    case Reason::GivenAway:
        add_text(buffer, "this ");
        add_text(buffer, reason.found);
        add_text(buffer, " does not belong to the script any more, it was given away");
        break;
    case Reason::NotOwned:
        add_text(buffer, "a ");
        add_text(buffer, reason.found);
        add_text(buffer, " that belongs to the script is expected, this one belongs to C++");
        break;
    case Reason::LostOwner:
        add_text(buffer, "this ");
        add_text(buffer, reason.found);
        add_text(buffer, " depends on an object that was given away");
        break;
    case Reason::NotVirtual:
        add_text(buffer, "this ");
        add_text(buffer, reason.found);
        add_text(buffer, " cannot be given away as an object of its base class, which has no virtual destructor");
        break;
    case Reason::NotAList:
        add_text(buffer, reason.expected);
        add_text(buffer, " expected, but the table has other keys");
        break;
    case Reason::Stack: add_text(buffer, "the stack of Lua is full"); break;
    default:
        add_text(buffer, reason.expected);
        add_text(buffer, " expected, got ");
        add_text(buffer, reason.found);
    }
}

inline int push_refusal(lua_State* L, Refusal const& refusal)
{
    // A copy: while the text is written, Lua can collect garbage, and then finalizers of the script call functions.
    Reason const reason = detail::reason;
    int const arguments = lua_gettop(L);
    bool const is_property = refusal.Name.ends_with("=");
    std::string_view name = refusal.Name;
    if (is_property)
        name.remove_suffix(1);
    // Everything that is asked of the stack comes before the buffer, which lies on the stack itself.
    bool const first_is_object = handle_at(L, 1) != nullptr;
    // An object of another class, or one that was given away, fits no form at all.
    bool const is_about_object =
        reason.position == 0 && (reason.kind == Reason::Other || reason.kind == Reason::GivenAway ||
                                 reason.kind == Reason::LostOwner);
    luaL_checkstack(L, LUA_MINSTACK + 10, nullptr);
    luaL_Buffer buffer;
    luaL_where(L, 1);
    luaL_buffinit(L, &buffer);
    luaL_addstring(&buffer, lua_tostring(L, arguments + 1));
    add_text(buffer, name);
    add_text(buffer, ": ");
    if (reason.kind == Reason::NoObject) {
        add_text(buffer, "the object is missing, write object:");
        add_text(buffer, name);
        add_text(buffer, "(...)");
    } else if (refusal.FormCount > 1 && !is_about_object) {
        constexpr int longest_list = 8;
        int const start = refusal.IsStatic || !first_is_object ? 1 : 2;
        add_text(buffer, "no form of the function fits (");
        for (int i = start; i <= arguments && i < start + longest_list; ++i) {
            if (i > start)
                add_text(buffer, ", ");
            add_text(buffer, name_of_value(L, i));
        }
        if (arguments >= start + longest_list)
            add_text(buffer, ", ...");
        add_text(buffer, "); possible: ");
        for (std::size_t i = 0; i < refusal.FormCount; ++i) {
            if (i > 0)
                add_text(buffer, ", ");
            add_text(buffer, refusal.Forms[i]);
        }
        if (reason.position == 0 && reason.kind == Reason::Constant) {
            add_text(buffer, "; ");
            add_reason(buffer, reason);
        }
    } else if (reason.kind == Reason::Count) {
        add_count(buffer, reason, refusal.IsStatic, first_is_object);
    } else {
        if (!is_property && reason.position > 0) {
            add_text(buffer, "argument ");
            add_integer(buffer, reason.position);
            add_text(buffer, ": ");
        }
        for (int i = reason.depth < 4 ? reason.depth - 1 : 3; i >= 0; --i) {
            if (reason.path[i].index == 0) {
                add_text(buffer, "key '");
                add_text(buffer, reason.path[i].name);
                add_text(buffer, "': ");
            } else {
                add_text(buffer, "element ");
                add_integer(buffer, reason.path[i].index);
                add_text(buffer, ": ");
            }
        }
        add_reason(buffer, reason);
    }
    luaL_pushresult(&buffer);
    return -1;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pushing without a jump over C++ objects. Lua leaves a function with longjmp if it has no memory left. While a result is
// pushed, this result and the converted arguments exist, so everything that needs memory takes place in a protected call.

// Pushes the position in the script and the text, or the error of Lua if that was not possible.
inline void push_message(lua_State* L, char const* text)
{
    lua_pushcfunction(L, [](lua_State* L) {
        luaL_where(L, 2);  // 0 is this function, 1 the function that was called by the script
        lua_pushstring(L, static_cast<char const*>(lua_touserdata(L, 1)));
        lua_concat(L, 2);
        return 1;
    });
    lua_pushlightuserdata(L, const_cast<char*>(text));
    lua_pcall(L, 1, 1, 0);
}

template <class R>
struct Result {
    std::remove_reference_t<R>& value;
    int arguments;
    std::exception_ptr exception;

    static int push(lua_State* L)  // on the stack are the arguments of the function and the address of the Result
    {
        Result& result = *static_cast<Result*>(lua_touserdata(L, -1));
        lua_pop(L, 1);
        argument_count = result.arguments;
        try {
            if constexpr (is_object<R> && std::is_lvalue_reference_v<R>)
                push_reference(L, &result.value);
            else
                Type<std::remove_cvref_t<R>>::Push(L, std::forward<R>(result.value));
            return 1;
        } catch (...) {
            result.exception = std::current_exception();
            return 0;
        }
    }

    // The result is negative if an error of Lua is at the top of the stack.
    static int push(lua_State* L, std::remove_reference_t<R>& value)
    {
        // A finalizer of the script can call another function in the meantime.
        struct Restore {
            int before = argument_count;
            ~Restore() { argument_count = before; }
        } const restore;
        Result result{value, lua_gettop(L), nullptr};
        if (!lua_checkstack(L, result.arguments + 2))
            throw std::length_error("the stack of Lua is full");
        lua_pushcfunction(L, &push);
        for (int i = 1; i <= result.arguments; ++i)
            lua_pushvalue(L, i);
        lua_pushlightuserdata(L, &result);
        if (lua_pcall(L, result.arguments + 1, 1, 0) != LUA_OK)
            return -1;
        if (result.exception)
            std::rethrow_exception(std::move(result.exception));
        return 1;
    }
};

template <class Class>
struct NewWriter {
    static constexpr void write(auto& output)
    {
        output.add(std::string_view(ShortTypeName<Class>()));
        output.add(std::string_view(".new"));
    }
};

}  // namespace detail
}  // namespace introspective::lua

template <>
struct introspective::ArgsMarshalling<lua_CFunction> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(lua_State* L)
    {
        using namespace lua::detail;
        int const count = lua_gettop(L);
        int const objects = isStatic ? 0 : 1;
        begin_call();
        reason.depth = 0;
        if constexpr (!isStatic) {
            using Object = lua::detail::element_of<0, TypeList<Args...>>;
            if (!check_argument<Object>(L, 1, true))
                return false;
        }
        if (count < fewest_arguments<Args...> || count > int(sizeof...(Args))) {
            reason.fewest = fewest_arguments<Args...> - objects;
            reason.most = int(sizeof...(Args)) - objects;
            reason.got = count - objects;
            return fail(Reason::Count);
        }
        [[maybe_unused]] int index = 0;
        return (true && ... && check_argument<Args>(L, ++index, !isStatic));
    }

    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(lua_State* L, std::size_t where)
    {
        return lua::detail::ParameterType<Arg>::read(L, int(where) + 1);
    }

    template <typename R>
    static int ToEmbedded(lua_State* L, R value)
    {
        using Plain = std::remove_cvref_t<R>;
        static_assert(lua::detail::is_checked<Plain>);
        if constexpr (requires { requires !lua::Type<Plain>::NeedsMemory; }) {
            lua::Type<Plain>::Push(L, value);
            return 1;
        } else {
            return lua::detail::Result<R>::push(L, value);
        }
    }
    static int ToEmbedded(lua_State*) { return 0; }

    static int FailExtracted(lua_State* L, Refusal const& refusal) { return lua::detail::push_refusal(L, refusal); }

    static int HandleException(lua_State* L, std::exception_ptr exception)
    {
        lua_settop(L, 0);
        try {
            std::rethrow_exception(std::move(exception));
        } catch (std::exception const& error) {
            lua::detail::push_message(L, error.what());
        } catch (...) {
            lua::detail::push_message(L, "a C++ function failed with an unknown exception");
        }
        return -1;
    }

    // All C++ objects of the call are gone, so lua_error may jump.
    static int Finish(lua_State* L, int result) { return result < 0 ? lua_error(L) : result; }

    template <typename Arg>
    static constexpr Text NameOfType()
    {
        return lua::Type<std::remove_cvref_t<Arg>>::Name;
    }
    template <typename Class>
    static constexpr Text NameOfConstructor()
    {
        return lua::detail::Written<lua::detail::NewWriter<Class>>::text;
    }
};

namespace introspective::lua {
namespace detail {

template <class Class>
inline constexpr auto functions_of = DispatchedFns<lua_CFunction>(members<Class, All>());

// The metatable of the objects has a table with everything that can be read, a table with everything that can be
// written, and so has the metatable of the class table. In both, a function is itself, and a property is a pointer to its
// description.
inline int unknown_member(lua_State* L, char const* class_name, int key, char const* problem)
{
    luaL_where(L, 1);
    if (lua_type(L, key) == LUA_TSTRING)
        lua_pushfstring(L, "%s.%s: %s", class_name, lua_tostring(L, key), problem);
    else
        lua_pushfstring(L, "%s: a member has a name, but a %s was given", class_name, luaL_typename(L, key));
    lua_concat(L, 2);
    return lua_error(L);
}

// Upvalues: name of the class, readable members, writable members.
template <bool OfClass>
int read_member(lua_State* L)
{
    lua_settop(L, 2);
    lua_pushvalue(L, 2);
    int const kind = lua_rawget(L, lua_upvalueindex(2));
    if (kind == LUA_TFUNCTION)
        return 1;
    char const* const class_name = lua_tostring(L, lua_upvalueindex(1));
    if (kind != LUA_TLIGHTUSERDATA) {
        lua_pushvalue(L, 2);
        bool const can_be_written = lua_rawget(L, lua_upvalueindex(3)) != LUA_TNIL;
        return unknown_member(L, class_name, 2,
                              can_be_written ? "a script can only write this member" : "there is no such member");
    }
    auto const* const property = static_cast<DispatchedFn<lua_CFunction> const*>(lua_touserdata(L, -1));
    if (OfClass && !property->IsStatic)
        return unknown_member(L, class_name, 2, "only an object has this member");
    lua_settop(L, property->IsStatic ? 0 : 1);
    return property->Fn(L);
}
template <bool OfClass>
int write_member(lua_State* L)
{
    lua_settop(L, 3);
    lua_pushvalue(L, 2);
    char const* const class_name = lua_tostring(L, lua_upvalueindex(1));
    if (lua_rawget(L, lua_upvalueindex(3)) != LUA_TLIGHTUSERDATA) {
        lua_pushvalue(L, 2);
        bool const can_be_read = lua_rawget(L, lua_upvalueindex(2)) != LUA_TNIL;
        return unknown_member(L, class_name, 2, can_be_read ? "read only" : "there is no such member");
    }
    auto const* const property = static_cast<DispatchedFn<lua_CFunction> const*>(lua_touserdata(L, -1));
    if (OfClass && !property->IsStatic)
        return unknown_member(L, class_name, 2, "only an object has this member");
    lua_settop(L, 3);
    lua_remove(L, 2);
    if (property->IsStatic)
        lua_remove(L, 1);
    property->Fn(L);
    return 0;
}

inline int destroy_object(lua_State* L)
{
    if (Handle* const handle = handle_at(L, 1))
        handle->release();
    return 0;
}

inline int same_object(lua_State* L)
{
    Handle const* const left = handle_at(L, 1);
    Handle const* const right = handle_at(L, 2);
    lua_pushboolean(L, left && right && left->object && left->object == right->object && left->type == right->type);
    return 1;
}

inline int describe_object(lua_State* L)
{
    Handle const* const handle = handle_at(L, 1);
    if (!handle)
        lua_pushstring(L, "no object");
    else if (handle->object)
        lua_pushfstring(L, "%s: %p", handle->type->Name.data(), handle->object);
    else
        lua_pushfstring(L, "%s: given away", handle->type->Name.data());
    return 1;
}

inline void set_field(lua_State* L, char const* name)  // table and value are at the top; metamethods do not count
{
    lua_pushstring(L, name);
    lua_insert(L, -2);
    lua_rawset(L, -3);
}

// Expects the readable and the writable members at the top of the stack and leaves them there, below a metatable.
template <bool OfClass>
void push_metatable(lua_State* L, Text class_name)
{
    int const readable = lua_absindex(L, -2);
    lua_createtable(L, 0, 8);
    lua_pushlstring(L, class_name.data(), class_name.size());
    lua_pushvalue(L, readable);
    lua_pushvalue(L, readable + 1);
    lua_pushcclosure(L, &read_member<OfClass>, 3);
    set_field(L, "__index");
    lua_pushlstring(L, class_name.data(), class_name.size());
    lua_pushvalue(L, readable);
    lua_pushvalue(L, readable + 1);
    lua_pushcclosure(L, &write_member<OfClass>, 3);
    set_field(L, "__newindex");
    lua_pushlstring(L, class_name.data(), class_name.size());
    set_field(L, "__name");
    lua_pushlstring(L, class_name.data(), class_name.size());
    set_field(L, "__metatable");  // hides this table from scripts
}

}  // namespace detail

// Makes the class known and leaves a table for scripts on the stack: `new`, if constructors are listed, and all
// functions. Constructors are written as function types: PushClass<Thermostat, Thermostat(), Thermostat(double)>(L).
template <class Class, class... Constructors>
void PushClass(lua_State* L)
{
    constexpr Text name = ShortTypeName<Class>();
    luaL_checkstack(L, 16, "no space for a class");
    lua_createtable(L, 0, 0);  // the table for scripts; it stays empty, its metatable does the work
    lua_createtable(L, 0, static_cast<int>(detail::functions_of<Class>.size()));  // readable
    lua_createtable(L, 0, 0);                                                     // writable
    for (DispatchedFn<lua_CFunction> const& function : detail::functions_of<Class>) {
        bool const is_setter = function.IsProperty && function.Name.ends_with("=");
        lua_pushlstring(L, function.Name.data(), function.Name.size() - (is_setter ? 1 : 0));
        if (function.IsProperty)
            lua_pushlightuserdata(L, const_cast<DispatchedFn<lua_CFunction>*>(&function));
        else
            lua_pushcfunction(L, function.Fn);
        lua_rawset(L, is_setter ? -3 : -4);
    }

    detail::push_metatable<false>(L, name);
    lua_pushcfunction(L, &detail::destroy_object);
    detail::set_field(L, "__gc");
    lua_pushcfunction(L, &detail::same_object);
    detail::set_field(L, "__eq");
    lua_pushcfunction(L, &detail::describe_object);
    detail::set_field(L, "__tostring");
    lua_pushlightuserdata(L, const_cast<RuntimeClass*>(&RuntimeClassOf<Class>));
    lua_rawsetp(L, -2, &detail::metatable_marker);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &RuntimeClassOf<Class>);

    // Scripts find `new` in the table of the class, not in an object.
    lua_createtable(L, 0, static_cast<int>(detail::functions_of<Class>.size()) + 1);
    for (lua_pushnil(L); lua_next(L, -4);) {
        lua_pushvalue(L, -2);
        lua_insert(L, -2);
        lua_rawset(L, -4);
    }
    if constexpr (sizeof...(Constructors) > 0) {
        lua_pushcfunction(L, (MarshallConstructors<lua_CFunction, Class, Constructors...>()));
        detail::set_field(L, "new");
    }
    lua_replace(L, -3);
    detail::push_metatable<true>(L, name);
    lua_setmetatable(L, -4);
    lua_pop(L, 2);
}

// The same, and the table becomes the global variable `name`.
template <class Class, class... Constructors>
void Register(lua_State* L, char const* name = ShortTypeName<Class>())
{
    PushClass<Class, Constructors...>(L);
    lua_setglobal(L, name);
}

// Gives a value to Lua. An object is copied or moved, std::ref(object) is a reference to it, and std::unique_ptr and
// std::shared_ptr keep their meaning. If there is an exception, the stack is as before.
template <class Value>
void Push(lua_State* L, Value&& value)
{
    struct Restore {
        lua_State* state;
        int top = lua_gettop(state);
        int exceptions = std::uncaught_exceptions();
        ~Restore()
        {
            if (std::uncaught_exceptions() > exceptions)
                lua_settop(state, top);
        }
    } const restore{L};
    if (!lua_checkstack(L, detail::stack_space))
        throw std::length_error("the stack of Lua is full");
    if constexpr (std::is_convertible_v<Value&&, char const*>) {
        Type<char const*>::Push(L, value);
    } else {
        static_assert(detail::is_checked<std::remove_cvref_t<Value>>);
        Type<std::remove_cvref_t<Value>>::Push(L, std::forward<Value>(value));
    }
}
template <class Value>
void SetGlobal(lua_State* L, char const* name, Value&& value)
{
    Push(L, std::forward<Value>(value));
    lua_setglobal(L, name);
}

// Reads a value of Lua. If it has another type, the result is empty.
template <class Value>
std::optional<Value> Read(lua_State* L, int index)
{
    static_assert(detail::is_checked<Value>);
    index = lua_absindex(L, index);
    if (!lua_checkstack(L, detail::stack_space))
        throw std::length_error("the stack of Lua is full");
    detail::begin_call();
    detail::reason.depth = 0;
    if (!Type<Value>::Check(L, index))
        return std::nullopt;
    return std::optional<Value>(Type<Value>::Read(L, index));
}

// A single C++ function, or several for one name, as a function for lua_register and the like.
template <auto Function, auto... More>
constexpr lua_CFunction Wrap() noexcept
{
    return MarshallFn<lua_CFunction, Function, More...>();
}

}  // namespace introspective::lua

#endif  // INTROSPECTIVE_LUA_H
