# For systems without CMake. Everything is compiled in one step into $(BUILD).

CC ?= cc
CFLAGS ?= -O2
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man
BUILD ?= build/make
PYTHON ?= python3

LANGUAGE = -std=c11 -Wall -Wextra -Wpedantic
CORE = src/files.c src/mem.c src/options.c src/publish.c src/report.c src/source.c src/state.c src/template.c src/text.c
HEADERS = src/files.h src/mem.h src/options.h src/platform.h src/publish.h src/report.h src/source.h src/state.h \
	src/template.h src/text.h
COMPILE = $(CC) $(LANGUAGE) -Isrc $(CPPFLAGS) $(CFLAGS)

all: $(BUILD)/staticpagegen

$(BUILD)/staticpagegen: src/main.c $(CORE) $(HEADERS) Makefile
	mkdir -p $(BUILD)
	$(COMPILE) -o $@ src/main.c $(CORE) $(LDFLAGS) $(LDLIBS)

$(BUILD)/unit: tests/unit.c $(CORE) $(HEADERS) Makefile
	mkdir -p $(BUILD)
	$(COMPILE) -o $@ tests/unit.c $(CORE) $(LDFLAGS) $(LDLIBS)

check: $(BUILD)/staticpagegen $(BUILD)/unit
	$(BUILD)/unit
	@if command -v $(PYTHON) >/dev/null 2>&1; then \
		$(PYTHON) -B tests/run.py $(BUILD)/staticpagegen; \
	else \
		echo "$(PYTHON) was not found: the tests of the finished program are left out"; \
	fi

install: $(BUILD)/staticpagegen
	mkdir -p "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man1"
	cp $(BUILD)/staticpagegen "$(DESTDIR)$(BINDIR)/staticpagegen"
	chmod 755 "$(DESTDIR)$(BINDIR)/staticpagegen"
	cp man/staticpagegen.1 "$(DESTDIR)$(MANDIR)/man1/staticpagegen.1"
	chmod 644 "$(DESTDIR)$(MANDIR)/man1/staticpagegen.1"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/staticpagegen" "$(DESTDIR)$(MANDIR)/man1/staticpagegen.1"

clean:
	rm -f $(BUILD)/staticpagegen $(BUILD)/unit
	@rmdir -p $(BUILD) 2>/dev/null || true

.PHONY: all check install uninstall clean
