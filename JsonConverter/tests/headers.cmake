# Compiles the public headers alone, twice, in any order and with strict warnings.
#   cmake -D COMPILER=<path> -D INCLUDE=<directory> -D STANDARD=17|20|23 -D FLAGS=<flags> -D WORK=<directory> -P headers.cmake
file(GLOB_RECURSE headers RELATIVE ${INCLUDE} ${INCLUDE}/*.hpp)
list(LENGTH headers count)
if(count LESS 10)
  message(FATAL_ERROR "only ${count} headers were found in ${INCLUDE}")
endif()
file(MAKE_DIRECTORY ${WORK})
if(STANDARD EQUAL 23)
  set(STANDARD 2b)  # the name that older compilers know as well
endif()
separate_arguments(flags UNIX_COMMAND "${FLAGS}")

# Further arguments are what the compiler has to do with the file.
function(compile name content)
  file(WRITE ${WORK}/${name}.cpp "${content}")
  execute_process(COMMAND ${COMPILER} ${flags} -std=c++${STANDARD} -Wall -Wextra -Wconversion -Wsign-conversion -Wshadow
                          -Wpedantic -Wnon-virtual-dtor -Wold-style-cast -Werror -I${INCLUDE} -DJSONCONVERTER_STATIC
                          ${ARGN} ${WORK}/${name}.cpp
                  RESULT_VARIABLE status ERROR_VARIABLE errors)
  if(NOT status EQUAL 0)
    message(SEND_ERROR "${name}:\n${errors}")
  endif()
endfunction()

set(all "")
set(reversed "")
foreach(header IN LISTS headers)
  string(MAKE_C_IDENTIFIER ${header} name)
  compile(${name} "#include <${header}>\n#include <${header}>\n" -fsyntax-only)
  string(APPEND all "#include <${header}>\n")
  string(PREPEND reversed "#include <${header}>\n")
endforeach()

# Templates only show their warnings when they are used.
set(use "
namespace json = jsonconverter;
json::Value FUNCTION() {
  json::Value value = json::object({{\"a\", json::array({1, 2.5F, true, nullptr, \"x\", std::string(\"y\")})}});
  value[\"b\"] = static_cast<short>(1);
  value[\"c\"] = static_cast<unsigned long long>(1);
  value[\"d\"] = std::vector<unsigned char>{1, 2};
  value[\"e\"] = std::map<std::string, float>{{\"f\", 1.0F}};
  value[\"a\"][0] = value.at(\"b\").as<signed char>() + value[\"c\"].as<unsigned short>();
  value[\"g\"] = value.get_or(\"/a/1\", 0.5F) > value.at_path(\"/a/0\").as<double>();
  value[\"h\"] = value.get_or(\"/a/4\", \"z\") == value.try_get<std::string>(\"/a/5\").value_or(\"\");
  for (auto& [name, member] : value.as_object()) {
    if (member == 1 || name == \"zz\") {
      member = member.as_or(static_cast<std::int16_t>(2));
    }
  }
  value.as_object().erase_if([](const json::Member& member) { return member.value().is_null(); });
  value.as_array().insert(static_cast<unsigned short>(0), 1);
  return value.find(\"a\")->find(0L) != nullptr ? value : json::Value();
}
")
set(standard_headers "#include <cstdint>\n#include <map>\n#include <string>\n#include <vector>\n")
string(REPLACE FUNCTION first use_first "${use}")
string(REPLACE FUNCTION second use_second "${use}")
compile(all "${all}${standard_headers}${use_first}" -c -o ${WORK}/all.o)
compile(reversed "${reversed}${standard_headers}${use_second}" -c -o ${WORK}/reversed.o)

# Both files in one program: nothing may be defined twice.
execute_process(COMMAND ${COMPILER} ${flags} -r -nostdlib ${WORK}/all.o ${WORK}/reversed.o -o ${WORK}/both.o
                RESULT_VARIABLE status ERROR_VARIABLE errors)
if(NOT status EQUAL 0 OR errors MATCHES "multiple definition")
  message(SEND_ERROR "linking:\n${errors}")
endif()
