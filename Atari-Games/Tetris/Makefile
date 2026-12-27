# Needs nothing but a C compiler, make and a POSIX shell. CMakeLists.txt does the same for users of CMake.
CC       ?= cc
CFLAGS   ?= -O2
INSTALL  ?= install
PREFIX   ?= /usr/local
BINDIR   ?= $(PREFIX)/bin
MANDIR   ?= $(PREFIX)/share/man
OUT      ?= out

FLAGS    := -std=c11 -Wall -Wextra -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -Isrc
PARTS    := keys options picture play results rules screen terminal
HEADERS  := $(wildcard src/*.h tests/*.h) Makefile
OBJECTS  := $(PARTS:%=$(OUT)/%.o)
TESTS    := rules_test keys_test picture_test results_test program_test terminal_test

.PHONY: all check install uninstall clean

all: $(OUT)/tetris

$(OUT)/tetris: $(OUT)/main.o $(OBJECTS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(OUT)/%.o: src/%.c $(HEADERS) | $(OUT)
	$(CC) $(FLAGS) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(OUT)/%_test: tests/%_test.c tests/check.c tests/session.c $(OBJECTS) $(HEADERS) | $(OUT)
	$(CC) $(FLAGS) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -Itests -o $@ \
		$< tests/check.c tests/session.c $(OBJECTS) $(LDLIBS)

$(OUT):
	mkdir -p $@

check: $(OUT)/tetris $(TESTS:%=$(OUT)/%)
	set -e; for test in $(TESTS); do $(OUT)/$$test $(OUT)/tetris; done
	sh tests/install_test.sh "$(MAKE)" .

# Installing touches these two files only, never a list of results.
install: $(OUT)/tetris
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man6"
	$(INSTALL) -m 755 $(OUT)/tetris "$(DESTDIR)$(BINDIR)/tetris"
	$(INSTALL) -m 644 doc/tetris.6 "$(DESTDIR)$(MANDIR)/man6/tetris.6"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/tetris" "$(DESTDIR)$(MANDIR)/man6/tetris.6"

clean:
	rm -rf $(OUT)
