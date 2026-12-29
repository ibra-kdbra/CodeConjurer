#include "core/turns.hpp"

namespace marble {

SineCosine onCircle(real turns) {
    const real whole = turns - std::floor(turns);          // 0 .. 1
    const int quarter = static_cast<int>(whole * 4.0 + 0.5);  // 0 .. 4, the nearest one
    const real angle = (whole - quarter * 0.25) * (2.0 * pi);  // within an eighth of a turn
    const real square = angle * angle;

    real sine = 1.0;
    real cosine = 1.0;
    for (int n = 18; n >= 2; n -= 2) {  // Taylor series from the smallest term
        cosine = 1.0 - cosine * square / ((n - 1) * n);
        sine = 1.0 - sine * square / (n * (n + 1));
    }
    sine *= angle;

    switch (quarter & 3) {
        case 0: return {sine, cosine};
        case 1: return {cosine, -sine};
        case 2: return {-sine, -cosine};
        default: return {-cosine, sine};
    }
}

}  // namespace marble
