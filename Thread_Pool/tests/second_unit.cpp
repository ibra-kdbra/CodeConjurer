// The header stands at the top, without any other: it has to compile alone. This file is linked together with others
// that include it as well.
#include "crew/pool.hpp"

int answer_in_second_unit(crew::Pool& pool) {
    return pool.submit([] { return 42; }).get();
}
