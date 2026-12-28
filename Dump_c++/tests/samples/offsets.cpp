// Prints where the base classes of shapes.h lie in an object, as the compiler sees it: `CLASS BASE OFFSET`.
#include <cstdio>
#include <new>

#include "shapes.h"

namespace {

template <typename Derived, typename Base>
void print(const char *derived, const char *base) {
    alignas(Derived) unsigned char memory[sizeof(Derived)];
    Derived *object = new (memory) Derived;
    Base *part = (Base *)object;  // this form of cast also reaches base classes that are not public
    std::printf("%s %s %ld\n", derived, base, (long)((char *)part - (char *)object));
}

}  // namespace

int main() {
    using namespace shapes;
#define PRINT(derived, base) print<derived, base>("shapes::" #derived, "shapes::" #base)
    PRINT(Both, Middle);
    PRINT(Both, Front);
    PRINT(Left, Top);
    PRINT(Right, Top);
    PRINT(Bottom, Left);
    PRINT(Bottom, Right);
    PRINT(Bottom, Top);
    PRINT(TwiceLeft, Middle);
    PRINT(Twice, TwiceLeft);
    PRINT(Twice, TwiceRight);
    PRINT(Clone, Offset);
    PRINT(Clone, Cloneable);
    PRINT(Hides, Plain);
    PRINT(Hides, Offset);
    PRINT(Final, Plain);
}
