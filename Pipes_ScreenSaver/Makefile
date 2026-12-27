# make                 builds out/pipes
# make check           builds and runs all tests
# make install         copies the program and its manual page below PREFIX
# make uninstall       removes these two files again
#
# CC, CFLAGS, LDFLAGS, PREFIX and DESTDIR can be set as usual.

CFLAGS ?= -O2 -Wall -Wextra
PREFIX ?= /usr/local

LANGUAGE = -std=c11 -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -D__BSD_VISIBLE=1
COMPILE = $(CC) $(LANGUAGE) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -Isrc

PARTS = src/arguments.c src/colour.c src/keys.c src/number.c src/options.c src/painter.c \
	src/picture.c src/player.c src/plumbing.c src/program.c src/random.c src/style.c \
	src/terminal.c src/text.c
HEADERS = src/arguments.h src/colour.h src/keys.h src/number.h src/options.h src/painter.h \
	src/picture.h src/player.h src/plumbing.h src/program.h src/random.h src/scene.h src/style.h \
	src/terminal.h src/text.h
UNIT = tests/unit.c tests/unit_base.c tests/unit_pipes.c tests/check.c tests/compare.c tests/screen.c
PROGRAM_TESTS = tests/program_tests.c tests/program_print.c tests/program_terminal.c tests/check.c \
	tests/compare.c tests/forecast.c tests/screen.c tests/session.c
TEST_HEADERS = tests/check.h tests/compare.h tests/forecast.h tests/program_tests.h tests/screen.h \
	tests/session.h tests/unit.h

all: out/pipes

out/pipes: src/main.c $(PARTS) $(HEADERS)
	@mkdir -p out
	$(COMPILE) -o $@ src/main.c $(PARTS)

out/unit: $(UNIT) $(TEST_HEADERS) $(PARTS) $(HEADERS)
	@mkdir -p out
	$(COMPILE) -o $@ $(UNIT) $(PARTS) -lm

out/program_tests: $(PROGRAM_TESTS) $(TEST_HEADERS) $(PARTS) $(HEADERS)
	@mkdir -p out
	$(COMPILE) -o $@ $(PROGRAM_TESTS) $(PARTS)

check: out/pipes out/unit out/program_tests
	out/unit
	out/program_tests out/pipes
	sh tests/documents.sh out/pipes
	MAKE="$(MAKE)" sh tests/install.sh

# The old files are removed first. Writing into them would fail while the program runs,
# and if one of them is a link, it would change the file that the link points to.
install: out/pipes
	mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/share/man/man6"
	rm -f "$(DESTDIR)$(PREFIX)/bin/pipes" "$(DESTDIR)$(PREFIX)/share/man/man6/pipes.6"
	cp out/pipes "$(DESTDIR)$(PREFIX)/bin/pipes"
	chmod 755 "$(DESTDIR)$(PREFIX)/bin/pipes"
	cp doc/pipes.6 "$(DESTDIR)$(PREFIX)/share/man/man6/pipes.6"
	chmod 644 "$(DESTDIR)$(PREFIX)/share/man/man6/pipes.6"

# Folders stay on a real system, because others may use them. A folder given with
# DESTDIR was made for this program alone, and becomes empty again.
uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/pipes" "$(DESTDIR)$(PREFIX)/share/man/man6/pipes.6"
	@if [ -n "$(DESTDIR)" ] && cd "$(DESTDIR)"; then \
		for folder in bin share/man/man6; do \
			folder=".$(PREFIX)/$$folder"; \
			while [ "$$folder" != . ] && rmdir "$$folder" 2>/dev/null; do \
				folder=$$(dirname "$$folder"); \
			done; \
		done; \
	fi

clean:
	rm -rf out

.PHONY: all check install uninstall clean
