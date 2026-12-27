# make                 builds out/matrix
# make check           builds and runs all tests
# make install         copies the program and its manual page below PREFIX
# make uninstall       removes these two files again
#
# CC, CFLAGS, LDFLAGS, PREFIX and DESTDIR can be set as usual.

CFLAGS ?= -O2 -Wall -Wextra
PREFIX ?= /usr/local

LANGUAGE = -std=c11 -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -D__BSD_VISIBLE=1
COMPILE = $(CC) $(LANGUAGE) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -Isrc

PARTS = src/arguments.c src/characters.c src/colour.c src/keys.c src/number.c src/options.c \
	src/painter.c src/picture.c src/player.c src/program.c src/rain.c src/random.c \
	src/terminal.c src/text.c
HEADERS = src/arguments.h src/characters.h src/colour.h src/keys.h src/number.h src/options.h \
	src/painter.h src/picture.h src/player.h src/program.h src/rain.h src/random.h src/scene.h \
	src/terminal.h src/text.h
UNIT = tests/unit.c tests/unit_base.c tests/unit_rain.c tests/check.c tests/compare.c tests/screen.c
PROGRAM_TESTS = tests/program_tests.c tests/program_print.c tests/program_terminal.c tests/check.c \
	tests/compare.c tests/forecast.c tests/screen.c tests/session.c
TEST_HEADERS = tests/check.h tests/compare.h tests/forecast.h tests/program_tests.h tests/screen.h \
	tests/session.h tests/unit.h

all: out/matrix

out/matrix: src/main.c $(PARTS) $(HEADERS)
	@mkdir -p out
	$(COMPILE) -o $@ src/main.c $(PARTS)

out/unit: $(UNIT) $(TEST_HEADERS) $(PARTS) $(HEADERS)
	@mkdir -p out
	$(COMPILE) -o $@ $(UNIT) $(PARTS)

out/program_tests: $(PROGRAM_TESTS) $(TEST_HEADERS) $(PARTS) $(HEADERS)
	@mkdir -p out
	$(COMPILE) -o $@ $(PROGRAM_TESTS) $(PARTS)

check: out/matrix out/unit out/program_tests
	out/unit
	out/program_tests out/matrix
	sh tests/documents.sh out/matrix
	MAKE="$(MAKE)" sh tests/install.sh

# The old files are removed first. Writing into them would fail while the program runs,
# and if one of them is a link, it would change the file that the link points to.
install: out/matrix
	mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/share/man/man6"
	rm -f "$(DESTDIR)$(PREFIX)/bin/matrix" "$(DESTDIR)$(PREFIX)/share/man/man6/matrix.6"
	cp out/matrix "$(DESTDIR)$(PREFIX)/bin/matrix"
	chmod 755 "$(DESTDIR)$(PREFIX)/bin/matrix"
	cp doc/matrix.6 "$(DESTDIR)$(PREFIX)/share/man/man6/matrix.6"
	chmod 644 "$(DESTDIR)$(PREFIX)/share/man/man6/matrix.6"

# Folders stay on a real system, because others may use them. A folder given with
# DESTDIR was made for this program alone, and becomes empty again.
uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/matrix" "$(DESTDIR)$(PREFIX)/share/man/man6/matrix.6"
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
