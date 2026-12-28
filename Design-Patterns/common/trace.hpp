#pragma once

#include <iosfwd>
#include <locale>
#include <sstream>
#include <string>

/// What `patterns run NAME --trace` prints: who is created, called and destroyed.
/// The examples only say what happens; nothing is written unless a Recording exists
/// in the same thread.
namespace patterns::trace {

bool active();
void write(const std::string& line);
void indent();
void outdent();

/// One line, put together from anything that has <<.
template <class... Parts>
void say(const Parts&... parts) {
    if (!active()) return;
    std::ostringstream line;
    line.imbue(std::locale::classic());
    (line << ... << parts);
    write(line.str());
}

/// One line; what is said during the life of this object stands further to the right.
class Step {
public:
    template <class... Parts>
    explicit Step(const Parts&... parts) {
        say(parts...);
        indent();
    }
    ~Step() { outdent(); }
    Step(const Step&) = delete;
    Step& operator=(const Step&) = delete;
};

/// A member that reports the beginning and the end of the object that contains it.
class Life {
public:
    explicit Life(const std::string& name);
    Life(const Life& other);
    Life(Life&& other) noexcept;
    Life& operator=(const Life&) { return *this; }
    Life& operator=(Life&&) noexcept { return *this; }
    ~Life();

private:
    std::string name_;  // empty: nobody was listening when the object was created
};

/// Switches the trace on for this thread until the end of its life.
class Recording {
public:
    explicit Recording(std::ostream& out);
    ~Recording();
    Recording(const Recording&) = delete;
    Recording& operator=(const Recording&) = delete;

private:
    std::ostream* previous_out_;
    int previous_depth_;
};

}  // namespace patterns::trace
