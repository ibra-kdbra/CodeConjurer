// Functions with random parameters. Each one writes its arguments itself; the report has to say the same.
#include "support/traced.h"

#include <algorithm>
#include <cstdlib>
#include <random>
#include <sstream>

using namespace testing_support;

namespace {

constexpr int functionsPerProgram = 500;
constexpr int mostParameters = 14;

// Everything the functions need to describe their own arguments, independent of the code under test.
const char* const prelude = R"(
#include <cstdio>
#ifdef __clang__
#define KEEP __attribute__((noinline))
#else
#define KEEP __attribute__((noipa))
#endif
#define LOCAL __attribute__((noinline)) static
enum class Kind { food = 1, tool = 2, toy = -3 };
enum Plain { zero, one, two };
struct Tiny { char c; };
struct Ints { int a, b; };
struct Longs { long a; unsigned long b; };
struct Floats { float x, y, z; };
struct Mixed { double d; int i; };
struct Turned { int i; double d; };
struct Packed3 { float f; int i; char c; };
struct Large { int v[5]; };
struct Wide { long double w; };
struct Inner { Ints pair; float f; };
struct Bits { int a : 3; unsigned b : 7; long c : 40; };
struct Derived : Ints { short s; };
struct Quad { __int128 q; };
struct Empty {};
union Either { double d; long l; };
struct Owner { int id; Owner(int n) : id(n) {} Owner(const Owner& other) : id(other.id) {} ~Owner() { id = -1; } };
struct Moved { long id; Moved(long n) : id(n) {} Moved(Moved&& other) : id(other.id) { other.id = 0; } };

LOCAL void show(int v) { std::printf("%d", v); }
LOCAL void show(unsigned v) { std::printf("%u", v); }
LOCAL void show(long v) { std::printf("%ld", v); }
LOCAL void show(unsigned long v) { std::printf("%lu", v); }
LOCAL void show(long long v) { std::printf("%lld", v); }
LOCAL void show(unsigned long long v) { std::printf("%llu", v); }
LOCAL void show(short v) { std::printf("%d", v); }
LOCAL void show(unsigned short v) { std::printf("%u", v); }
LOCAL void show(char v) { if (v > 32) std::printf("%d '%c'", v, v); else std::printf("%d", v); }
LOCAL void show(signed char v) { show(char(v)); }
LOCAL void show(unsigned char v) { if (v < 127) show(char(v)); else std::printf("%d", v); }
LOCAL void show(bool v) { std::printf(v ? "true" : "false"); }
LOCAL void show(float v) { std::printf("%.17g", double(v)); }
LOCAL void show(double v) { std::printf("%.17g", v); }
LOCAL void show(long double v) { std::printf("%.20Lg", v); }
LOCAL void show(__int128 v) {
    char digits[64];
    int n = 0;
    unsigned __int128 rest = v < 0 ? -(unsigned __int128)v : v;
    do digits[n++] = char('0' + int(rest % 10)); while (rest /= 10);
    if (v < 0) std::putchar('-');
    while (n) std::putchar(digits[--n]);
}
LOCAL void show(Kind v) { std::printf("Kind::%s", v == Kind::food ? "food" : v == Kind::tool ? "tool" : "toy"); }
LOCAL void show(Plain v) { std::printf(v == zero ? "zero" : v == one ? "one" : "two"); }
LOCAL void show(const char* v) { std::printf("\"%s\"", v); }
LOCAL void show(int* v) { std::printf("%p -> %d", (void*)v, *v); }
LOCAL void show(Tiny v) { std::printf("{c = "); show(v.c); std::printf("}"); }
LOCAL void show(Ints v) { std::printf("{a = %d, b = %d}", v.a, v.b); }
LOCAL void show(Longs v) { std::printf("{a = %ld, b = %lu}", v.a, v.b); }
LOCAL void show(Floats v) { std::printf("{x = %.17g, y = %.17g, z = %.17g}", double(v.x), double(v.y), double(v.z)); }
LOCAL void show(Mixed v) { std::printf("{d = %.17g, i = %d}", v.d, v.i); }
LOCAL void show(Turned v) { std::printf("{i = %d, d = %.17g}", v.i, v.d); }
LOCAL void show(Packed3 v) { std::printf("{f = %.17g, i = %d, c = ", double(v.f), v.i); show(v.c); std::printf("}"); }
LOCAL void show(const Large& v) { std::printf("{v = [%d, %d, %d, %d, %d]}", v.v[0], v.v[1], v.v[2], v.v[3], v.v[4]); }
LOCAL void show(Wide v) { std::printf("{w = %.20Lg}", v.w); }
LOCAL void show(Inner v) { std::printf("{pair = "); show(v.pair); std::printf(", f = %.17g}", double(v.f)); }
LOCAL void show(Bits v) { std::printf("{a = %d, b = %u, c = %ld}", v.a, v.b, long(v.c)); }
LOCAL void show(Derived v) { std::printf("{Ints = "); show(Ints(v)); std::printf(", s = %d}", v.s); }
LOCAL void show(Quad v) { std::printf("{q = "); show(v.q); std::printf("}"); }
LOCAL void show(Empty) { std::printf("{}"); }
LOCAL void show(Either v) { std::printf("{d = %.17g | l = %ld}", v.d, v.l); }
LOCAL void show(const Owner& v) { std::printf("{id = %d}", v.id); }
LOCAL void show(const Moved& v) { std::printf("{id = %ld}", v.id); }
template <typename T> LOCAL T result(T value) { std::printf("= "); show(value); std::printf("\n"); return static_cast<T&&>(value); }
LOCAL void write(const char* text) { std::fputs(text, stdout); }
#define SHOW(text, value) (write(text " = "), show(value))
#define NEXT write(", ")
#define BEGIN(name) write(name "(")
#define END write(")\n")
static int someInts[] = {7, -8, 9};
)";

struct Kind {
    std::string type;
    std::string (*literal)(std::mt19937&);
    bool canBeReference = false;
};

std::string whole(std::mt19937& random, long low, long high) {
    return std::to_string(std::uniform_int_distribution<long>(low, high)(random));
}

// Eighths have a short and exact decimal form.
std::string fraction(std::mt19937& random) {
    std::ostringstream text;
    text.precision(17);
    text << std::uniform_int_distribution<int>(-80000, 80000)(random) / 8.0;
    return text.str().find('.') == std::string::npos ? text.str() + ".0" : text.str();
}

std::string character(std::mt19937& random) { return whole(random, 48, 57); }

const std::vector<Kind>& kinds() {
    using R = std::mt19937&;
    static const std::vector<Kind> all = {
        {"int", [](R r) { return "int(" + whole(r, -2147483648L, 2147483647L) + ")"; }, true},
        {"unsigned int", [](R r) { return whole(r, 0, 4294967295L) + "u"; }},
        {"long", [](R r) { return "long(" + whole(r, -4000000000000000000L, 4000000000000000000L) + ")"; }, true},
        {"unsigned long", [](R r) { return "9" + whole(r, 0, 999999999999999999L) + "ul"; }},
        {"long long", [](R r) { return whole(r, -99, 4000000000000000000L) + "ll"; }},
        {"unsigned long long", [](R r) { return whole(r, 0, 4000000000000000000L) + "ull"; }},
        {"short", [](R r) { return "short(" + whole(r, -32768, 32767) + ")"; }},
        {"unsigned short", [](R r) { return "(unsigned short)" + whole(r, 0, 65535); }},
        {"char", [](R r) { return "char(" + character(r) + ")"; }, true},
        {"signed char", [](R r) { return "(signed char)(" + whole(r, -128, -1) + ")"; }},
        {"unsigned char", [](R r) { return "(unsigned char)" + whole(r, 127, 255); }},
        {"bool", [](R r) { return std::string(whole(r, 0, 1) == "1" ? "true" : "false"); }},
        {"float", [](R r) { return fraction(r) + "f"; }, true},
        {"double", [](R r) { return fraction(r); }, true},
        {"long double", [](R r) { return fraction(r) + "l"; }},
        {"__int128", [](R r) { return "(__int128(" + whole(r, -9000000, 9000000) + ") << 70)"; }},
        {"Kind", [](R r) { return "Kind(" + std::string(whole(r, 0, 1) == "1" ? "2" : "-3") + ")"; }, true},
        {"Plain", [](R r) { return "Plain(" + whole(r, 0, 2) + ")"; }},
        {"const char*", [](R r) { return "\"text " + whole(r, 0, 99999) + "\""; }},
        {"int*", [](R r) { return "someInts + " + whole(r, 0, 2); }},
        {"Tiny", [](R r) { return "Tiny{char(" + character(r) + ")}"; }, true},
        {"Ints", [](R r) { return "Ints{" + whole(r, -99, 99) + ", " + whole(r, -99, 99) + "}"; }, true},
        {"Longs", [](R r) { return "Longs{" + whole(r, -99, 99) + ", " + whole(r, 0, 99) + "}"; }, true},
        {"Floats", [](R r) { return "Floats{" + fraction(r) + "f, " + fraction(r) + "f, " + fraction(r) + "f}"; }, true},
        {"Mixed", [](R r) { return "Mixed{" + fraction(r) + ", " + whole(r, -99, 99) + "}"; }, true},
        {"Turned", [](R r) { return "Turned{" + whole(r, -99, 99) + ", " + fraction(r) + "}"; }},
        {"Packed3", [](R r) { return "Packed3{" + fraction(r) + "f, " + whole(r, -99, 99) + ", char(" + character(r) + ")}"; }},
        {"Large", [](R r) { return "Large{{" + whole(r, -9, 9) + ", 2, " + whole(r, -9, 9) + ", 4, 5}}"; }, true},
        {"Wide", [](R r) { return "Wide{" + fraction(r) + "l}"; }},
        {"Inner", [](R r) { return "Inner{{" + whole(r, -99, 99) + ", 3}, " + fraction(r) + "f}"; }},
        {"Bits", [](R r) { return "Bits{" + whole(r, -4, 3) + ", " + whole(r, 0, 127) + ", " + whole(r, -500000000000L, 500000000000L) + "}"; }},
        {"Derived", [](R r) { return "Derived{{" + whole(r, -99, 99) + ", 4}, short(" + whole(r, -99, 99) + ")}"; }, true},
        {"Quad", [](R r) { return "Quad{" + whole(r, -99, 99) + "}"; }},
        {"Empty", [](R) { return std::string("Empty{}"); }},
        {"Either", [](R r) { return "Either{" + fraction(r) + "}"; }},
        {"Owner", [](R r) { return "Owner(" + whole(r, 0, 9999) + ")"; }, true},
        {"Moved", [](R r) { return "Moved(" + whole(r, 1, 9999) + ")"; }},
    };
    return all;
}

struct Generated {
    std::string source;
    std::vector<bool> isLocal;
};

Generated generate(unsigned seed) {
    std::mt19937 random(seed);
    const auto chance = [&](int percent) { return std::uniform_int_distribution<int>(1, 100)(random) <= percent; };
    const auto any = [&]() -> const Kind& {
        return kinds()[std::uniform_int_distribution<std::size_t>(0, kinds().size() - 1)(random)];
    };
    std::ostringstream functions;
    std::ostringstream calls;
    Generated out;
    for (int number = 0; number < functionsPerProgram; ++number) {
        const std::string name = "f" + std::to_string(number);
        const bool isMember = chance(15);
        const bool isLocal = !isMember && chance(12);
        const bool isVariadic = chance(10);
        const bool isVoid = chance(20);
        const Kind& returned = any();
        const int count = std::uniform_int_distribution<int>(isVariadic ? 1 : 0, mostParameters)(random);
        std::string parameters;
        std::string shows;
        std::string arguments;
        for (int i = 0; i < count; ++i) {
            const Kind& kind = any();
            std::string type = kind.type;
            if (kind.canBeReference && chance(25)) type = "const " + type + "&";
            const std::string own = "a" + std::to_string(i);
            if (i > 0) {
                parameters += ", ";
                arguments += ", ";
                shows += " NEXT;";
            }
            parameters += type + " " + own;
            arguments += kind.literal(random);
            shows += " SHOW(\"" + type + " " + own + "\", " + own + ");";
        }
        if (isVariadic) {
            parameters += ", ...";
            arguments += ", 5, 2.5, \"more\"";
            shows += " std::printf(\", ...\");";
        }
        const std::string shownName = (isMember ? "Host" + std::to_string(number) + "::" : "") + name;
        if (isMember) {
            functions << "struct Host" << number << " { int id; KEEP " << (isVoid ? "void" : returned.type) << " " << name << "("
                      << parameters << ") { BEGIN(\"" << shownName << "\"); std::printf(\"Host" << number
                      << "* this = %p -> {id = %d}\", (void*)this, id);" << (count ? " NEXT;" : "");
            calls << "    { Host" << number << " host{" << whole(random, 0, 999) << "}; host." << name << "(" << arguments << "); }\n";
        } else {
            functions << (isLocal ? "static " : "") << "KEEP " << (isVoid ? "void" : returned.type) << " " << name << "("
                      << parameters << ") { BEGIN(\"" << name << "\");";
            calls << "    " << name << "(" << arguments << ");\n";
        }
        functions << shows << " END;";
        if (!isVoid) functions << " return result<" << returned.type << ">(" << returned.literal(random) << ");";
        functions << (isMember ? " } };\n" : " }\n");
        out.isLocal.push_back(isLocal);
    }
    out.source = prelude + functions.str() + "int main() {\n" + calls.str() + "}\n";
    return out;
}

// Whether a line of the report says nothing wrong. Where the compiler gives no information, the report has a note.
bool agrees(const std::string& reported, const std::string& written, bool mayHaveNotes, int& removed) {
    static const std::string note = "(optimized out)";
    if (!mayHaveNotes) return reported == written;
    std::size_t w = 0;
    std::size_t r = 0;
    while (r < reported.size()) {
        if (reported.compare(r, note.size(), note) == 0) {
            r += note.size();
            ++removed;
            // What follows in the report has to be found again.
            const std::string next = reported.substr(r, 6);
            const std::size_t found = next.empty() ? written.size() : written.find(next, w);
            if (found == std::string::npos) return false;
            w = found;
        } else if (w < written.size() && reported[r] == written[w]) {
            ++r;
            ++w;
        } else {
            return false;
        }
    }
    return w == written.size();
}

using Case = std::tuple<std::size_t, std::string>;

class RandomSignatures : public ::testing::TestWithParam<Case> {
protected:
    void SetUp() override { REQUIRE_TRACING(); }
};

INSTANTIATE_TEST_SUITE_P(Compilers, RandomSignatures,
                         ::testing::Combine(::testing::Range(std::size_t{0}, compilers().size()),
                                            ::testing::Values("O0", "O2", "O3")),
                         [](const ::testing::TestParamInfo<Case>& info) {
                             return compilers().at(std::get<0>(info.param)).name + std::get<1>(info.param);
                         });

TEST_P(RandomSignatures, ReportSaysWhatTheFunctionsSay) {
    const Compiler& compiler = compilers().at(std::get<0>(GetParam()));
    const std::string level = std::get<1>(GetParam());
    // Other functions can be tried with CALLTRACE_TEST_SEED=NUMBER.
    const char* const seed = std::getenv("CALLTRACE_TEST_SEED");
    const Generated program = generate((level == "O0" ? 1u : 2u) + 2 * (seed ? unsigned(std::atoi(seed)) : 0u));
    Workspace workspace;
    workspace.write("random.cpp", program.source);
    ASSERT_TRUE(compile(workspace, "random.cpp", "program", {"-g", "-" + level, "-w"}, compiler));
    const RunResult result = calltrace(workspace, {"-r", "-f", "f*", "-f", "Host*", "./program"});
    expectClean(result);
    ASSERT_EQ(result.status, 0);
    const auto written = lines(result.out);
    auto reported = lines(result.err);
    ASSERT_EQ(reported.size(), written.size());
    int failures = 0;
    int removed = 0;
    int number = -1;
    for (std::size_t i = 0; i < written.size() && failures < 5; ++i) {
        std::string line = reported[i];
        if (written[i][0] != '=') {
            ++number;
            const std::size_t place = line.rfind("   random.cpp:");
            ASSERT_NE(place, std::string::npos) << line;
            line.resize(place);
        }
        // GCC changes only functions that nobody else can call. Clang loses the description of some used parameters.
        const bool isLocal = program.isLocal[static_cast<std::size_t>(number)];
        int notes = 0;
        const bool agree = agrees(line, written[i], level != "O0" && (compiler.name == "Clang" || isLocal), notes);
        if (!isLocal) removed += notes;
        if (agree) continue;
        ++failures;
        ADD_FAILURE() << "reported: " << line << "\nwritten:  " << written[i];
    }
    EXPECT_EQ(number, functionsPerProgram - 1);
    if (level == "O0") {
        EXPECT_EQ(removed, 0);
    }
    // Of about 3000 arguments.
    EXPECT_LT(removed, 100);
    RecordProperty("notes", removed);
}

}  // namespace
