// The counterpart of singleton_globals_a.cpp.

#include "creational/singleton.hpp"

extern const patterns::singleton::Settings* const settings_seen_by_b;
const patterns::singleton::Settings* const settings_seen_by_b = &patterns::singleton::Settings::instance();

extern const std::string greeting_seen_by_b;
const std::string greeting_seen_by_b = patterns::singleton::greeting();
