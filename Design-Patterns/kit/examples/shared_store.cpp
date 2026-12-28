#include <patternkit/shared_store.hpp>

#include <iostream>
#include <string>

int main() {
    patternkit::SharedStore<std::string> names;
    const auto a = names.get("a name that is too long to be stored without extra memory");
    {
        const auto b = names.get("a name that is too long to be stored without extra memory");
        const auto c = names.get("another name");
        std::cout << (a == b ? "same object" : "two objects") << ", " << names.size() << " in use\n";
    }
    std::cout << names.size() << " in use, " << names.created() << " created for " << names.requests()
              << " requests\n";
}
