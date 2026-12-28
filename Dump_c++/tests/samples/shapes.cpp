#include "shapes.h"

// Every function does something different, so that no compiler or linker can fold two of them.
volatile int shapes_counter;
#define BODY { shapes_counter = shapes_counter + __LINE__; }

namespace shapes {

void Plain::first() BODY
int Plain::second(int x) const { return x + 1; }
void Plain::third() volatile BODY
int Child::second(int x) const { return x + 2; }
struct ChildUser : Child { ChildUser(); void last() override; };
ChildUser::ChildUser() BODY
void ChildUser::last() BODY

void Middle::a() BODY
void Middle::c() BODY
void Front::close() BODY
void Both::b() BODY
void Both::open() BODY
void Both::extra() BODY

Top::~Top() BODY
void Top::top() BODY
void Left::top() BODY
void Left::left() BODY
void Right::right() BODY
Bottom::~Bottom() BODY
void Bottom::right() BODY
void Bottom::bottom() BODY

void TwiceLeft::b() BODY
void TwiceRight::b() BODY
void TwiceRight::only() BODY
void Twice::c() BODY

Cloneable *Cloneable::clone() { return this; }
Cloneable::~Cloneable() BODY
void Offset::offset() BODY
Clone *Clone::clone() { shapes_counter = 5; return this; }

void Hides::first() BODY

void Gone::here() BODY
void Gone::there() BODY

void Final::first() BODY
void Final::more() BODY

bool Operators::operator==(const Operators &other) const { return this == &other; }
Operators::operator bool() const { return shapes_counter != 0; }
Operators &Operators::operator+=(int x) { shapes_counter = x; return *this; }
int Operators::operator()(int x, ...) { return x + 3; }
void *Operators::operator[](const char *) { return this; }

Tagged::~Tagged() BODY
void Tagged::act() BODY
void Outer::Inner::act() BODY

#define ONE(name, number) void Large::name() { shapes_counter = shapes_counter * 3 + number; }
#define EIGHT_BODIES(name, base) \
    ONE(name##0, base) ONE(name##1, base + 1) ONE(name##2, base + 2) ONE(name##3, base + 3) \
    ONE(name##4, base + 4) ONE(name##5, base + 5) ONE(name##6, base + 6) ONE(name##7, base + 7)
EIGHT_BODIES(a0, 100) EIGHT_BODIES(a1, 110) EIGHT_BODIES(a2, 120) EIGHT_BODIES(a3, 130) EIGHT_BODIES(a4, 140)
EIGHT_BODIES(a5, 150) EIGHT_BODIES(a6, 160) EIGHT_BODIES(a7, 170) EIGHT_BODIES(a8, 180)
EIGHT_BODIES(b0, 200) EIGHT_BODIES(b1, 210) EIGHT_BODIES(b2, 220) EIGHT_BODIES(b3, 230) EIGHT_BODIES(b4, 240)
EIGHT_BODIES(b5, 250) EIGHT_BODIES(b6, 260) EIGHT_BODIES(b7, 270) EIGHT_BODIES(b8, 280)

namespace {
struct Hidden {
    virtual int act() { return shapes_counter; }
    virtual ~Hidden() BODY
};
struct Hidden2 : Hidden {
    int act() override { return shapes_counter + 1; }
};
}  // namespace

void *make_hidden(int which) {
    struct Local {
        virtual void go() BODY
    };
    if (which == 1) return new Hidden;
    if (which == 2) return new Hidden2;
    return new Local;
}

}  // namespace shapes

#ifdef WITH_MAIN
int main(int argc, char **) { return shapes::make_hidden(argc) == nullptr; }
#endif
