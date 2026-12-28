// Global objects in two files that use the settings in their constructors. Nothing says which file comes first;
// see singleton_test.cpp.

#include "creational/singleton.hpp"

extern const patterns::singleton::Settings* const settings_seen_by_a;
const patterns::singleton::Settings* const settings_seen_by_a = &patterns::singleton::Settings::instance();

extern const std::string greeting_seen_by_a;
const std::string greeting_seen_by_a = patterns::singleton::greeting();
