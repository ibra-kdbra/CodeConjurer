#include "fleet.h"

Vehicle::~Vehicle() {}
const char *Vehicle::name() const { return "vehicle"; }
Radio::~Radio() {}
void Radio::tune(double frequency) { value = frequency; }
Car::~Car() { id = -1; }
int Car::wheels() const { return 4; }
void Car::tune(double frequency) { value = 2 * frequency; }
void Car::open(int door, bool wide) { id = door + wide; }

#ifdef WITH_MAIN
int main() {
    Car car;
    car.open(1, true);
    return car.wheels() - 4;
}
#endif
