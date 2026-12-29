# Makefile of cgen, for GNU make. CMakeLists.txt is the main build; this file needs only a compiler.
#
#   make                          builds out/cgen
#   make check                    builds and runs the tests (needs GoogleTest)
#   make install                  copies cgen to $(DESTDIR)$(PREFIX)/bin
#   make install DEST=DIRECTORY   copies it to $(DESTDIR)DIRECTORY
#   make uninstall                removes it from there
#   make clean                    removes out/

PREFIX ?= /usr/local
DEST ?= $(PREFIX)/bin
CXXFLAGS ?= -O2
WARNINGS ?= -Wall -Wextra

COMPILE = $(CXX) -std=c++17 $(WARNINGS) -Isrc $(CPPFLAGS) $(CXXFLAGS)
LINK = $(CXX) $(CXXFLAGS) $(LDFLAGS)

LIBRARY_OBJECTS := $(patsubst %.cpp,out/%.o,$(filter-out src/app/main.cpp,$(wildcard src/core/*.cpp src/app/*.cpp)))
OBJECTS := $(LIBRARY_OBJECTS) out/embedded.o
SUPPORT_OBJECTS := out/tests/support.o
PROGRAM_TEST_SOURCES := $(addprefix tests/,command_test.cpp files_test.cpp git_test.cpp \
	questions_test.cpp template_directory_test.cpp)
CORE_TEST_SOURCES := $(filter-out $(PROGRAM_TEST_SOURCES) tests/support.cpp tests/build_test.cpp,\
	$(wildcard tests/*.cpp))
GTEST_LIBS ?= -lgtest_main -lgtest -pthread

.PHONY: all check install uninstall clean
.DELETE_ON_ERROR:
all: out/cgen

out/cgen: out/src/app/main.o $(OBJECTS)
	$(LINK) -o $@ $^ $(LDLIBS)

out/%.o: %.cpp
	@mkdir -p $(@D)
	$(COMPILE) -MMD -MP -c -o $@ $<

out/embedded.o: out/embedded.cpp
	$(COMPILE) -MMD -MP -c -o $@ $<

out/embed: tools/embed.cpp
	@mkdir -p $(@D)
	$(COMPILE) $(LDFLAGS) -o $@ $< $(LDLIBS)

# The names of some templates contain braces, which make cannot have in a list of prerequisites, so
# find looks for files and directories that have changed.
CHANGED_DATA := $(shell find templates licenses -newer out/embedded.cpp 2>/dev/null)
ifneq ($(CHANGED_DATA),)
.PHONY: out/embedded.cpp
endif
out/embedded.cpp: out/embed
	out/embed $@ embedded_templates templates embedded_licenses licenses

out/tests/%.o: tests/%.cpp
	@mkdir -p $(@D)
	$(COMPILE) -DCGEN_PROGRAM='"$(CURDIR)/out/cgen"' -DFULL_MATRIX=0 -MMD -MP -c -o $@ $<

out/core_tests: $(CORE_TEST_SOURCES:%.cpp=out/%.o) $(OBJECTS)
	$(LINK) -o $@ $^ $(GTEST_LIBS) $(LDLIBS)
out/program_tests: $(PROGRAM_TEST_SOURCES:%.cpp=out/%.o) $(SUPPORT_OBJECTS) $(OBJECTS)
	$(LINK) -o $@ $^ $(GTEST_LIBS) $(LDLIBS)
out/build_tests: out/tests/build_test.o $(SUPPORT_OBJECTS) $(OBJECTS)
	$(LINK) -o $@ $^ $(GTEST_LIBS) $(LDLIBS)

check: out/cgen out/core_tests out/program_tests out/build_tests
	./out/core_tests --gtest_brief=1
	./out/program_tests --gtest_brief=1
	./out/build_tests --gtest_brief=1

install: out/cgen
	install -d "$(DESTDIR)$(DEST)"
	install -m 755 out/cgen "$(DESTDIR)$(DEST)/cgen"

uninstall:
	rm -f "$(DESTDIR)$(DEST)/cgen"

clean:
	rm -rf out

-include $(shell find out -name '*.d' 2>/dev/null)
