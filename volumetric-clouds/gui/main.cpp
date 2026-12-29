#include "start.hpp"

int main(int argc, char** argv) {
    const nimbus::GraphicsCard card = nimbus::graphicsCard();
    return nimbus::runProgram(argc, argv, &card);
}
