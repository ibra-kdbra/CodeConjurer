# The target for libFuzzer, which is part of Clang.
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "KIT_FUZZ needs Clang: cmake -DCMAKE_CXX_COMPILER=clang++ -DKIT_FUZZ=ON ...")
endif()
add_executable(fuzz_reading reading.cpp)
target_link_libraries(fuzz_reading PRIVATE kit::kit)
target_include_directories(fuzz_reading PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_compile_options(fuzz_reading PRIVATE -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all)
target_link_options(fuzz_reading PRIVATE -fsanitize=fuzzer,address,undefined)
