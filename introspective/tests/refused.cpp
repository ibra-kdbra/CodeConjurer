// Mistakes that a compiler has to refuse with an understandable text. CASE selects one; with 0 the file is correct.
// The text that has to appear in the message stands behind "refused:"; CMakeLists.txt makes a test of each such line. A
// message has to be short, too, except for those with "refused (long):".
#include <introspective.h>
#if CASE >= 100
#include <introspective_lua.h>
#endif

#include <map>
#include <string>

struct Dog : introspective::Introspective<Dog> {
    MemDeclReadwrite(name, std::string);
    FnDecl(bark, (int times) -> int) { return times; }
};
struct Cat {
    int lives = 9;
    void meow() const {}
    void meow(int) const {}
};
INTROSPECT(Cat, lives, (meow, void(int) const));
struct Stone {};
struct Later;

struct Immovable {
    Immovable() = default;
    Immovable(Immovable&&) = delete;
};

using ScriptFn = int (*)(void*);
template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(void*) { return true; }
    template <bool isStatic, typename Arg>
    static auto FromEmbedded(void* p, std::size_t) -> std::remove_cvref_t<Arg>&
    {
        return *static_cast<std::remove_cvref_t<Arg>*>(p);
    }
    template <typename R>
    static int ToEmbedded(void*, R) { return 1; }
    static int ToEmbedded(void*) { return 0; }
    static int FailExtracted(void*) { return -1; }
};

static_assert(introspective::count<Dog> == 2 && introspective::count<Cat> == 2);
constexpr auto dog_functions = introspective::MarshalledFns<ScriptFn>(Dog::GetMembers());

#if CASE == 1  // refused: the class has no member with this name
auto member = introspective::member_named<Dog, "nmae">();
#elif CASE == 2  // refused: Dog
auto member = Dog::GetMemberByName<"nmae">();
#elif CASE == 3  // refused: the class has no member with this name
auto member = introspective::member_named<Dog, "bark", int(double)>();
#elif CASE == 4  // refused: the class has no member with this index
auto member = Dog::GetMemberByIndex<2>();
#elif CASE == 5  // refused: a script cannot write 'const number'
struct Mistake : introspective::Introspective<Mistake> {
    MemDeclReadwrite(const number, int) = 1;
};
#elif CASE == 6  // refused: a script cannot write 'number'
struct Mistake : introspective::Introspective<Mistake> {
    MemDeclWriteonly(number, int const) = 1;
};
#elif CASE == 7  // refused: a script cannot write 'static constexpr number'
struct Mistake : introspective::Introspective<Mistake> {
    MemDeclReadwrite(static constexpr number, int) = 1;
};
#elif CASE == 8  // refused: a script cannot write this variable
struct Mistake : introspective::Introspective<Mistake> {
    MemDeclReadwrite(fixed, Immovable);
};
auto functions = introspective::MarshalledFns<ScriptFn>(Mistake::GetMembers());
#elif CASE == 9  // refused: a class that is named as a base class is none
struct Mistake : Dog {
    INTROSPECTIVE_CLASS(Mistake, Dog, Cat);
};
auto number = introspective::count<Mistake>;
#elif CASE == 10  // refused: a class that is named as a base class is none
INTROSPECT((Stone, Dog));
#elif CASE == 11  // refused: this class is not reflective
auto number = introspective::count<Stone>;
#elif CASE == 12  // refused: this class is not reflective
struct Puppy : Dog {};
auto number = introspective::count<Puppy>;
#elif CASE == 13  // refused: the class is not complete here
auto number = introspective::count<Later>;
#elif CASE == 14  // refused: the class is not complete here
struct Mistake : introspective::Introspective<Mistake> {
    MemDecl(first, int);
    static constexpr auto number = GetReflectiveMemberCount();
    MemDecl(second, int);
};
#elif CASE == 15  // refused: livse
INTROSPECT(Stone, livse);
#elif CASE == 16  // refused: declares its members itself
INTROSPECT(Dog, name);
#elif CASE == 17  // refused: FnDeclGetter needs a function without parameters that returns a value
struct Mistake : introspective::Introspective<Mistake> {
    FnDeclGetter(number, (int a) -> int) { return a; }
};
auto functions = introspective::MarshalledFns<ScriptFn>(Mistake::GetMembers());
#elif CASE == 18  // refused: FnDeclSetter needs a function with one parameter
struct Mistake : introspective::Introspective<Mistake> {
    FnDeclSetter(number, () -> void) {}
};
auto functions = introspective::MarshalledFns<ScriptFn>(Mistake::GetMembers());
#elif CASE == 19  // refused (long): introspective_slot
struct Bird : introspective::Introspective<Bird> {
    MemDecl(wings, int);
};
struct Mistake : introspective::Introspective<Mistake, Dog>, Bird {
    MemDecl(both, int);
};
#elif CASE == 20  // refused: the class has no constructor with these parameters
auto function = introspective::MarshallConstructors<ScriptFn, Dog, Dog(int, int, int)>();
#elif CASE == 21  // refused: the choice of members is introspective::PublicOnly or introspective::All
auto number = introspective::count<Dog, Cat>;
#elif CASE == 22  // refused: has to be a pointer to a function
auto functions = introspective::MarshalledFns<int(void*)>(Dog::GetMembers());
#elif CASE == 23  // refused: a function with ... cannot be called by a script
int print(char const*, ...);
auto function = introspective::MarshallFn<ScriptFn, &print>();
#elif CASE == 24  // refused (long): INTROSPECTIVE_A_LIST_HAS_AT_MOST_2048_ENTRIES
#define FOUR_TIMES(...) __VA_ARGS__, __VA_ARGS__, __VA_ARGS__, __VA_ARGS__
#define LIST_OF_1024 FOUR_TIMES(FOUR_TIMES(FOUR_TIMES(FOUR_TIMES(FOUR_TIMES(7)))))
#define ONLY_ENTRY(context, entry) entry
constexpr int list[] = {INTROSPECTIVE_EACH(ONLY_ENTRY, ~, LIST_OF_1024, LIST_OF_1024, 7)};
#elif CASE == 100  // refused: Lua cannot handle this C++ type yet
struct Mistake : introspective::Introspective<Mistake> {
    FnDecl(give, () -> Stone) { return {}; }
};
void mistake(lua_State* L) { introspective::lua::Register<Mistake>(L); }
#elif CASE == 101  // refused: Stone
struct Mistake : introspective::Introspective<Mistake> {
    FnDecl(take, (Stone const&) -> void) {}
};
void mistake(lua_State* L) { introspective::lua::Register<Mistake>(L); }
#elif CASE == 102  // refused: a script has no variable for a parameter like `int&`
struct Mistake : introspective::Introspective<Mistake> {
    FnDecl(change, (int& a) -> void) { ++a; }
};
void mistake(lua_State* L) { introspective::lua::Register<Mistake>(L); }
#elif CASE == 103  // refused: this class is not reflective
void mistake(lua_State* L) { introspective::lua::Register<Stone>(L); }
#elif CASE == 104  // refused: a parameter of this class would need a copy, but it cannot be copied
struct Mistake : introspective::Introspective<Mistake> {
    MemDecl(fixed, Immovable);
    FnDecl(static take, (Mistake) -> void) {}
};
void mistake(lua_State* L) { introspective::lua::Register<Mistake>(L); }
#elif CASE == 105  // refused: cannot be copied or moved to Lua
struct Mistake : introspective::Introspective<Mistake> {
    MemDecl(fixed, Immovable);
    FnDecl(static give, () -> Mistake) { return Mistake(); }
};
void mistake(lua_State* L) { introspective::lua::Register<Mistake>(L); }
#elif CASE == 106  // refused: NoTypeFor<Stone>
void mistake(lua_State* L) { introspective::lua::Push(L, std::map<std::string, std::vector<Stone>>()); }
#endif
