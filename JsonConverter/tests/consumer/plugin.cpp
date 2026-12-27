#include <jsonconverter/json.hpp>

extern "C" int is_json(const char* text) { return jsonconverter::try_read(text) ? 1 : 0; }
