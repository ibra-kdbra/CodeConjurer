# Builds and installs without CMake:  make, make check, make install PREFIX=/usr/local
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man
DOCDIR ?= $(PREFIX)/share/doc/mojan
CC ?= cc
CFLAGS ?= -O2 -g
WARNINGS ?= -Wall -Wextra -pedantic
BUILD ?= build-make

core := doc editor fileio find highlight history keys mem replay screen syntax text utf8 words
program := main session terminal
tests := base doc editor files fuzz keys screen syntax terminal
flags = -std=c17 $(WARNINGS) $(CPPFLAGS) $(CFLAGS) -MMD -MP

core_objects := $(core:%=$(BUILD)/%.o)
program_objects := $(program:%=$(BUILD)/%.o)
test_objects := $(BUILD)/tests/support.o $(BUILD)/tests/vt.o
test_programs := $(tests:%=$(BUILD)/tests/test_%)
licence := $(firstword $(wildcard LICENSE ../LICENSE))

all: $(BUILD)/mojan

$(BUILD)/mojan: $(program_objects) $(core_objects)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/%.o: src/%.c | $(BUILD)/tests
	$(CC) $(flags) -c -o $@ $<

$(BUILD)/tests/%.o: tests/%.c | $(BUILD)/tests
	$(CC) $(flags) -Isrc -c -o $@ $<

$(BUILD)/tests/test_%: $(BUILD)/tests/test_%.o $(test_objects) $(core_objects)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ -lm $(LDLIBS)

$(BUILD)/tests:
	mkdir -p $@

check: $(BUILD)/mojan $(test_programs)
	$(BUILD)/tests/test_base
	$(BUILD)/tests/test_doc
	$(BUILD)/tests/test_editor
	$(BUILD)/tests/test_files
	$(BUILD)/tests/test_fuzz
	$(BUILD)/tests/test_keys
	$(BUILD)/tests/test_screen
	$(BUILD)/tests/test_syntax tests/marks
	$(BUILD)/tests/test_terminal $(BUILD)/mojan
	sh tests/cli.sh $(BUILD)/mojan

# Every file is first written completely under another name, so that an interruption leaves the
# installed program as it was.
install: $(BUILD)/mojan
	mkdir -p "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man1" "$(DESTDIR)$(DOCDIR)"
	install -m 755 $(BUILD)/mojan "$(DESTDIR)$(BINDIR)/.mojan.new"
	mv -f "$(DESTDIR)$(BINDIR)/.mojan.new" "$(DESTDIR)$(BINDIR)/mojan"
	install -m 644 mojan.1 "$(DESTDIR)$(MANDIR)/man1/mojan.1"
	$(if $(licence),install -m 644 "$(licence)" "$(DESTDIR)$(DOCDIR)/LICENSE")

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/mojan" "$(DESTDIR)$(MANDIR)/man1/mojan.1"
	rm -f "$(DESTDIR)$(DOCDIR)/LICENSE"
	-rmdir "$(DESTDIR)$(DOCDIR)" 2>/dev/null

clean:
	rm -rf $(BUILD)

.PHONY: all check install uninstall clean
.SECONDARY:

-include $(wildcard $(BUILD)/*.d $(BUILD)/tests/*.d)
