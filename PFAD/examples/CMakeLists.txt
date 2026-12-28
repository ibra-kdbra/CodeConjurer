# Programs to try the tool with. They are compiled as the README recommends, whatever the build type is.
find_package(Threads REQUIRED)
foreach(name shop values callback threads)
    add_executable(${name} ${name}.cpp)
    target_compile_options(${name} PRIVATE -g -Og -Wall -Wextra)
    target_link_libraries(${name} PRIVATE Threads::Threads)
endforeach()
