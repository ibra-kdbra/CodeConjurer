#include "core/level.hpp"
#include "embedded.hpp"

namespace marble {

const std::vector<Level>& allLevels() {
    static const std::vector<Level> all = [] {
        std::vector<Level> levels;
        for (int i = 0; i < levelTextsCount; ++i) {
            levels.push_back(readLevel(levelTexts[i]));
        }
        return levels;
    }();
    return all;
}

}  // namespace marble
