#include <fcntl.h>

#include <string>
#include <vector>

#include "app/app.hpp"

int main(int argc, char* argv[]) {
    // If one of the three standard files is closed, a file of the project must not take its place.
    for (int descriptor = open("/dev/null", O_RDWR); descriptor >= 0 && descriptor <= 2;) {
        descriptor = open("/dev/null", O_RDWR);
    }
    return cgen::run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
}
