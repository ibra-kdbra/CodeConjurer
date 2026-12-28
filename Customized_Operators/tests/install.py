"""Installs the library into an empty directory and builds programs against the installed files only.

usage: install.py cmake|meson SOURCE_DIRECTORY COMPILER CMAKE_OR_MESON

Checked are the list of the installed headers, every header alone, find_package or pkg-config, the installed program
and, for CMake, the use as a subdirectory with the same target name.
"""
import os
import shutil
import subprocess
import sys
import tempfile

PROGRAM = """
#include <iostream>
#include <opword/opword.hpp>
int main() { std::cout << 17 /opword::mod/ 5 << ' ' << OPWORD_VERSION << '\\n'; }
"""

USER_PROJECT = """
cmake_minimum_required(VERSION 3.16)
project(user LANGUAGES CXX)
{find}
add_executable(user main.cpp)
target_link_libraries(user PRIVATE opword::opword)
"""


def run(*command, **options):
    result = subprocess.run(command, capture_output=True, text=True, **options)
    if result.returncode != 0:
        sys.exit(f"error: {' '.join(command)}\n{result.stdout}{result.stderr}")
    return result.stdout


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="ascii") as file:
        file.write(text)


def files_below(directory):
    return sorted(os.path.relpath(os.path.join(parent, name), directory)
                  for parent, _, names in os.walk(directory) for name in names)


def check_output(program):
    output = run(program)
    if output != "2 1.0.0\n":
        sys.exit(f"error: the program printed {output!r}")


def build_with_cmake(cmake, compiler, directory, find, *options):
    write(os.path.join(directory, "CMakeLists.txt"), USER_PROJECT.format(find=find))
    write(os.path.join(directory, "main.cpp"), PROGRAM)
    build = os.path.join(directory, "build")
    run(cmake, "-S", directory, "-B", build, f"-DCMAKE_CXX_COMPILER={compiler}", *options)
    run(cmake, "--build", build)
    check_output(os.path.join(build, "user"))


def main():
    system, source, compiler, tool = sys.argv[1:]
    source = os.path.abspath(source)
    with tempfile.TemporaryDirectory() as directory:
        build, prefix = os.path.join(directory, "build"), os.path.join(directory, "prefix")
        environment = dict(os.environ, CXX=compiler)
        if system == "cmake":
            run(tool, "-S", source, "-B", build, "-DOPWORD_BUILD_TESTS=OFF", f"-DCMAKE_CXX_COMPILER={compiler}")
            run(tool, "--build", build)
            run(tool, "--install", build, "--prefix", prefix)  # the prefix is known only now
        else:
            run(tool, "setup", build, source, "--prefix", prefix, "-Dtests=false", env=environment)
            run(tool, "compile", "-C", build)
            run(tool, "install", "-C", build)

        include = os.path.join(prefix, "include")
        headers = files_below(include)
        expected = files_below(os.path.join(source, "include"))
        if headers != expected:
            sys.exit(f"error: installed are {headers}, the source has {expected}")
        flags = ["-std=c++17", "-Wall", "-Wextra", "-pedantic-errors", "-Werror", "-I" + include]
        for header in headers:
            path = os.path.join(directory, "alone.cpp")
            write(path, f"#include <{header}>\n#include <{header}>\nint main() {{}}\n")
            run(compiler, *flags, "-fsyntax-only", path)
        if "17 /mod/ 5" not in run(os.path.join(prefix, "bin", "opword-demo"), "mod"):
            sys.exit("error: the installed demo program does not work")

        pkg_config = shutil.which("pkg-config")
        if pkg_config:
            environment["PKG_CONFIG_PATH"] = os.path.join(prefix, "share", "pkgconfig")
            environment["PKG_CONFIG_ALLOW_SYSTEM_CFLAGS"] = "1"
            if run(pkg_config, "--modversion", "opword", env=environment).strip() != "1.0.0":
                sys.exit("error: wrong version in the pkg-config file")
            cflags = run(pkg_config, "--cflags", "opword", env=environment).split()
            main_file, program = os.path.join(directory, "main.cpp"), os.path.join(directory, "main")
            write(main_file, PROGRAM)
            run(compiler, "-std=c++17", *cflags, main_file, "-o", program)
            check_output(program)
        if system == "cmake":
            build_with_cmake(tool, compiler, os.path.join(directory, "package"), "find_package(opword 1.0 REQUIRED)",
                             f"-DCMAKE_PREFIX_PATH={prefix}")
            build_with_cmake(tool, compiler, os.path.join(directory, "subdirectory"),
                             f'add_subdirectory("{source}" opword)')
        print(f"{len(headers)} headers installed with {system}, all programs work"
              + ("" if pkg_config else "; pkg-config was not found and not tested"))


if __name__ == "__main__":
    main()
