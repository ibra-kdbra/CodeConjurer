#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace jsteps::testing {

// A small generator of random numbers whose results are the same everywhere,
// which the distributions of the standard library do not promise.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next();
    std::uint32_t below(std::uint32_t count) { return static_cast<std::uint32_t>(next() % count); }
    bool chance(std::uint32_t percent) { return below(100) < percent; }
    template <class T>
    const T& of(const std::vector<T>& list) {
        return list[below(static_cast<std::uint32_t>(list.size()))];
    }

private:
    std::uint64_t state_;
};

// Makes valid programs that always end and print many intermediate values. The
// same seed gives the same program. What the standard leaves open, and what
// node shows in another way (the text of functions, long values), is avoided.
class ProgramGenerator {
public:
    explicit ProgramGenerator(std::uint64_t seed) : random_(seed) {}

    std::string make();

private:
    enum class Kind { Value, Fixed, Object, List, Function, Maker };
    struct Variable {
        std::string name;
        Kind kind;
        bool ofFunction;  // declared with var, so no let of the function may hide it
        int function;     // number of the function it belongs to
    };
    // Text of an expression and how tightly it binds.
    struct Expression {
        std::string text;
        int level;
    };
    struct Jump {
        std::string label;
        bool isLoop;
        bool needsLabel;
        int function;
    };

    std::string name(char letter) { return letter + std::to_string(++names_); }
    void declare(const std::string& name, Kind kind, bool ofFunction = false);
    const Variable* pick(std::initializer_list<Kind> kinds);
    std::string visible(std::initializer_list<Kind> kinds, const std::string& otherwise);

    std::string number();
    std::string text();
    Expression literal();
    Expression expression(int depth);
    Expression operation(int depth);
    Expression call(int depth);
    Expression assignment(int depth);
    Expression collection(int depth);
    Expression methodOfList(int depth);
    Expression methodOfText(int depth);
    std::string at(int depth, int level);  // an expression that binds at least that tightly
    std::string base(int depth);           // for .name behind it
    std::string arguments(int depth);
    std::string callback(int depth);
    std::string target(int depth);
    std::string key(int depth);

    std::string statement(int depth);
    std::string body(int depth);
    std::string block(int depth);
    std::string statements(int depth, int count);
    std::string declaration(int depth);
    std::string function(const std::string& name, int depth);
    std::string functionBody(int depth);
    std::string loop(int depth);
    std::string choice(int depth);
    std::string trial(int depth);
    std::string jump(int depth);
    std::string rivalJumps(int depth);

    std::string line(const std::string& text) const { return std::string(indent_ * 2, ' ') + text + "\n"; }

    Random random_;
    std::vector<std::vector<Variable>> scopes_;
    std::vector<Jump> jumps_;
    int names_ = 0;
    int function_ = 0;  // number of the current one, 0 is the program
    int functions_ = 0;
    bool hasArguments_ = false;
    std::size_t indent_ = 0;
    int budget_ = 0;
};

}  // namespace jsteps::testing
