#include "commands.h"

int main(int count, char** words)
{
    return ai2048::run(std::vector<std::string>(words + (count > 0 ? 1 : 0), words + count));
}
