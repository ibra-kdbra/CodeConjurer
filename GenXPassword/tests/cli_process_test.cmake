# Runs the real program: cmake "-DGENXPASS=[emulator;]program" [-DPRELOAD=...] -P cli_process_test.cmake
cmake_minimum_required(VERSION 3.16)

set(run_in "${CMAKE_CURRENT_BINARY_DIR}")

function(run expected_status)
    execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${run_in}" RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT status STREQUAL expected_status)
        message(SEND_ERROR "${ARGN}\nexit status ${status} instead of ${expected_status}\n${out}\n${err}")
    endif()
    set(out "${out}" PARENT_SCOPE)
    set(err "${err}" PARENT_SCOPE)
endfunction()

function(expect_match what text pattern)
    if(NOT text MATCHES "${pattern}")
        message(SEND_ERROR "${what}: \"${text}\" does not match ${pattern}")
    endif()
endfunction()

run(0 ${GENXPASS} --digits --length 6)
expect_match("one password" "${out}" "^[0-9][0-9][0-9][0-9][0-9][0-9]\n$")
expect_match("no messages" "${err}" "^$")

# Two runs use different randomness.
run(0 ${GENXPASS} --digits --lower --length 40)
set(first "${out}")
run(0 ${GENXPASS} --digits --lower --length 40)
if(first STREQUAL out)
    message(SEND_ERROR "the same password twice: ${out}")
endif()

run(0 ${GENXPASS} --words 3 --entropy --count 2)
expect_match("passphrases" "${out}" "^[a-z-]+\n[a-z-]+\n$")
expect_match("entropy goes to standard error" "${err}" "^entropy: 33\\.0 bits \\(weak\\), 3 words out of 2048\n$")

run(2 ${GENXPASS} --length 0)
expect_match("no password on wrong usage" "${out}" "^$")

# The sum was calculated from the list with another program. This also shows that nothing translates line ends.
set(list "${CMAKE_CURRENT_BINARY_DIR}/genx_word_list.txt")
execute_process(COMMAND ${GENXPASS} --list-words OUTPUT_FILE "${list}")
file(SHA256 "${list}" sum)
file(REMOVE "${list}")
expect_match("word list" "${sum}" "^aca16cf100bfbd14859b37dc387e5987fffdb4436526fb21eed92d91ae73326c$")

if(EXISTS /dev/full)
    run(1 sh -c "\"$@\" >/dev/full" sh ${GENXPASS})
    expect_match("full disk" "${err}" "cannot write")
endif()

if(PRELOAD)
    # LD_PRELOAD is a list separated by spaces and colons, so the folder must not be part of it.
    get_filename_component(run_in "${PRELOAD}" DIRECTORY)
    get_filename_component(name "${PRELOAD}" NAME)
    # The sanitizer runtime does not like to come second.
    set(preloaded ${CMAKE_COMMAND} -E env LD_PRELOAD=./${name} ASAN_OPTIONS=verify_asan_link_order=0)
    run(0 ${preloaded} GENX_GETRANDOM=short ${GENXPASS} --digits --lower --length 200)
    string(LENGTH "${out}" length)
    if(NOT length EQUAL 201)
        message(SEND_ERROR "short reads: ${length} characters")
    endif()
    # No randomness, no password. There must not be a weaker fallback.
    run(1 ${preloaded} GENX_GETRANDOM=fail ${GENXPASS})
    expect_match("no password without randomness" "${out}" "^$")
    expect_match("reason" "${err}" "the system random generator failed")
endif()
