#include <hailstone/decimal_value.hpp>
#include <hailstone/error.hpp>
#include <hailstone/natural.hpp>
#include <hailstone/number_text.hpp>
#include <hailstone/random_start.hpp>
#include <hailstone/scan.hpp>
#include <hailstone/trajectory.hpp>
#include <hailstone/version.hpp>

int main() {
    const bool summary = hailstone::summarize(hailstone::parse_start("3^3")).steps == 111;
    const bool scan = hailstone::scan(1, 1000).steps_records.back().n == 871;
    return summary && scan ? 0 : 1;
}
