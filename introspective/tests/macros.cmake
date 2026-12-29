# Compares the list of macros before and after the header:
#     cmake -D COMPILER=... -D FLAGS=... -D HEADER=.../introspective.h -D WORK=... -P macros.cmake

cmake_policy(VERSION 3.16)

set(short FnDecl FnDeclGetter FnDeclSetter MemDecl MemDeclReadonly MemDeclWriteonly MemDeclReadwrite INTROSPECT)

function(list_macros variable text)
    file(WRITE "${WORK}/macros.cpp" "${text}")
    execute_process(
        COMMAND "${COMPILER}" ${FLAGS} -dM -E "${WORK}/macros.cpp"
        RESULT_VARIABLE status OUTPUT_VARIABLE macros ERROR_VARIABLE problem)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "The list of macros could not be made: ${problem}")
    endif()
    string(REGEX MATCHALL "#define [A-Za-z0-9_]+" macros "${macros}")
    string(REPLACE "#define " "" macros "${macros}")
    list(SORT macros)
    set(${variable} "${macros}" PARENT_SCOPE)
endfunction()

# The headers of the standard library that the header includes itself.
file(STRINGS "${HEADER}" includes REGEX "^#include <")
string(REPLACE ";" "\n" includes "${includes}")

list_macros(before "${includes}\n")
list_macros(after "#include <introspective.h>\n")
list_macros(without_short "#define INTROSPECTIVE_NO_SHORT_NAMES\n#include <introspective.h>\n")

foreach(case IN ITEMS after without_short)
    set(new ${${case}})
    list(REMOVE_ITEM new ${before})
    set(own ${new})
    list(FILTER own INCLUDE REGEX "^INTROSPECTIVE_")
    list(REMOVE_ITEM new ${own})
    list(LENGTH own count)
    if(count LESS 30)
        message(FATAL_ERROR "Only ${count} macros of the header were found, so this test does not work")
    endif()
    set(expected "")
    if(case STREQUAL "after")
        set(expected ${short})
        list(SORT expected)
    endif()
    if(NOT "${new}" STREQUAL "${expected}")
        message(FATAL_ERROR "${case}: macros without the prefix are: ${new}\nexpected: ${expected}")
    endif()
endforeach()

set(lost ${before})
list(REMOVE_ITEM lost ${after})
if(lost)
    message(FATAL_ERROR "The header removes these macros: ${lost}")
endif()
file(REMOVE "${WORK}/macros.cpp")
