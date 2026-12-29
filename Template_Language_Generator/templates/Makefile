{{#make}}
{{#has_license}}
# SPDX-License-Identifier: {{license_id}}
{{/has_license}}
# Makefile of {{title|make}}, for GNU make
#
{{#executable}}
#   make             builds out/bin/{{file_name}}
{{/executable}}
{{#library}}
#   make             builds the library in out/lib and the example in out/bin
{{/library}}
{{#tests}}
#   make check       builds and runs the tests
{{/tests}}
#   make install     copies the result to $(DESTDIR)$(PREFIX)
#   make uninstall   removes it from there
#   make clean       removes out/
#
# {{compiler}}, {{compiler_flags}}, CPPFLAGS, LDFLAGS, LDLIBS{{#library}}{{#static}}, AR{{/static}}{{/library}} and WARNINGS can be set on
# the command line; the flags that the project itself needs are kept.
# SANITIZE=1 switches on AddressSanitizer and UndefinedBehaviorSanitizer.
# SPLIT_DEBUG=1 moves debug information to separate files, where gdb finds it.

NAME := {{file_name}}
VERSION := {{version}}
{{#library}}
{{#description}}
DESCRIPTION := {{description|pkgconfig|make}}
{{/description}}
{{^description}}
DESCRIPTION := {{title|pkgconfig|make}}
{{/description}}
{{/library}}
PREFIX ?= /usr/local
{{compiler_flags}} ?= -O2 -g
WARNINGS ?= -Wall -Wextra
OBJCOPY ?= objcopy
{{#has_packages}}
PKG_CONFIG ?= pkg-config
PACKAGES :={{#packages}} {{name}}{{/packages}}

# "clean" and "uninstall" need neither the packages nor a compiler.
ifneq ($(filter-out clean uninstall,$(or $(MAKECMDGOALS),all)),)
MISSING := $(strip $(foreach package,$(PACKAGES),$(if $(shell $(PKG_CONFIG) --exists $(package) && echo found),,$(package))))
ifneq ($(MISSING),)
$(error $(PKG_CONFIG) does not find: $(MISSING))
endif
PACKAGE_FLAGS := $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
{{#static_program}}
PACKAGE_LIBS := $(shell $(PKG_CONFIG) --static --libs $(PACKAGES))
{{/static_program}}
{{^static_program}}
PACKAGE_LIBS := $(shell $(PKG_CONFIG) --libs $(PACKAGES))
{{/static_program}}
endif
{{/has_packages}}

ifeq ($(SANITIZE),1)
SANITIZER := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
endif

MAKEFLAGS += --no-builtin-rules
.DELETE_ON_ERROR:
{{#executable}}

{{#tests}}
# Every file below src/ belongs to the program. All of them except main.{{source_suffix}} are
# also linked into the tests; every file tests/*.{{source_suffix}} is a test program.
{{/tests}}
{{^tests}}
# Every file below src/ belongs to the program.
{{/tests}}
SOURCES := $(sort $(shell find src -name '*.{{source_suffix}}'))
OBJECTS := $(SOURCES:%.{{source_suffix}}=out/obj/%.o)
PROGRAM := out/bin/$(NAME)
{{#tests}}
TESTED := $(filter-out out/obj/src/main.o,$(OBJECTS))
TESTS := $(patsubst %.{{source_suffix}},out/%,$(sort $(wildcard tests/*.{{source_suffix}})))
{{/tests}}

COMPILE = $({{compiler}}) -std={{std_option}} $(WARNINGS) -Isrc -D{{macro_prefix}}VERSION='"$(VERSION)"'
{{#has_packages}}
COMPILE += $(PACKAGE_FLAGS)
{{/has_packages}}
COMPILE += $(SANITIZER) $(CPPFLAGS) $({{compiler_flags}})
{{#static}}
# AddressSanitizer does not work in a static program.
LINK = $({{compiler}}) $(if $(SANITIZER),$(SANITIZER),-static) $({{compiler_flags}}) $(LDFLAGS)
{{/static}}
{{^static}}
LINK = $({{compiler}}) $(SANITIZER) $({{compiler_flags}}) $(LDFLAGS)
{{/static}}
LIBS ={{#has_packages}} $(PACKAGE_LIBS){{/has_packages}} $(LDLIBS)

.PHONY: all{{#tests}} check{{/tests}} install uninstall clean
all: $(PROGRAM)

$(PROGRAM): $(OBJECTS) out/link.txt
	@mkdir -p $(@D)
	$(LINK) -o $@ $(OBJECTS) $(LIBS)
ifeq ($(SPLIT_DEBUG),1)
	$(OBJCOPY) --only-keep-debug $@ $@.debug
	$(OBJCOPY) --strip-unneeded --add-gnu-debuglink=$@.debug $@
endif

out/obj/%.o: %.{{source_suffix}} out/compile.txt
	@mkdir -p $(@D)
	$(COMPILE) -MMD -MP -c -o $@ $<
{{#tests}}

out/tests/%: tests/%.{{source_suffix}} $(TESTED) out/compile.txt out/link.txt
	@mkdir -p $(@D) out/obj/tests
	$(COMPILE) -MMD -MP -MT $@ -MF out/obj/tests/$*.d -c -o $@.o $<
	$(LINK) -o $@ $@.o $(TESTED) $(LIBS)

check: $(TESTS)
	@failed=0; for test in $(TESTS); do \
	  if ./$$test; then echo "passed: $$test"; else echo "FAILED: $$test"; failed=1; fi; \
	done; exit $$failed
{{/tests}}

install: all
	install -d "$(DESTDIR)$(PREFIX)/bin"
	install -m 755 $(PROGRAM) "$(DESTDIR)$(PREFIX)/bin/$(NAME)"
ifeq ($(SPLIT_DEBUG),1)
	install -d "$(DESTDIR)$(PREFIX)/bin/.debug"
	install -m 644 $(PROGRAM).debug "$(DESTDIR)$(PREFIX)/bin/.debug/$(NAME).debug"
endif

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(NAME)" "$(DESTDIR)$(PREFIX)/bin/.debug/$(NAME).debug"
	@rmdir "$(DESTDIR)$(PREFIX)/bin/.debug" 2>/dev/null || true
{{/executable}}
{{#library}}

{{#tests}}
# Every file below src/ belongs to the library; every file tests/*.{{source_suffix}} is a test program.
{{/tests}}
{{^tests}}
# Every file below src/ belongs to the library.
{{/tests}}
SOURCES := $(sort $(shell find src -name '*.{{source_suffix}}'))
HEADERS := $(sort $(shell find include -name '*.{{header_suffix}}'))
LIBRARY := {{library_file}}
EXAMPLE := out/bin/example
{{#static}}
STATIC := out/lib/$(LIBRARY).a
STATIC_OBJECTS := $(SOURCES:%.{{source_suffix}}=out/obj/static/%.o)
{{/static}}
{{#shared}}
SONAME := $(LIBRARY).so.$(firstword $(subst ., ,$(VERSION)))
SHARED := out/lib/$(LIBRARY).so.$(VERSION)
SHARED_OBJECTS := $(SOURCES:%.{{source_suffix}}=out/obj/shared/%.o)
{{/shared}}
{{#tests}}
TESTS := $(patsubst %.{{source_suffix}},out/%,$(sort $(wildcard tests/*.{{source_suffix}})))
{{/tests}}

COMPILE = $({{compiler}}) -std={{std_option}} $(WARNINGS) -Iinclude
{{#has_packages}}
COMPILE += $(PACKAGE_FLAGS)
{{/has_packages}}
COMPILE += $(SANITIZER) $(CPPFLAGS) $({{compiler_flags}})
LINK = $({{compiler}}) $(SANITIZER) $({{compiler_flags}}) $(LDFLAGS)
LIBS ={{#has_packages}} $(PACKAGE_LIBS){{/has_packages}} $(LDLIBS)

# The example{{#tests}} and the tests{{/tests}} use the library in the same way as other programs.
{{#static}}
USED_LIBRARY := $(STATIC)
{{/static}}
{{^static}}
USED_LIBRARY := $(SHARED)
LINK_PROGRAM = $(LINK) -Wl,-rpath,'$$ORIGIN/../lib'
{{/static}}
{{#static}}
LINK_PROGRAM = $(LINK)
{{/static}}

.PHONY: all{{#tests}} check{{/tests}} install uninstall clean
all:{{#static}} $(STATIC){{/static}}{{#shared}} $(SHARED){{/shared}} $(EXAMPLE)
{{#static}}

$(STATIC): $(STATIC_OBJECTS) out/link.txt
	@mkdir -p $(@D)
	rm -f $@
	$(AR) rcs $@ $(STATIC_OBJECTS)

out/obj/static/%.o: %.{{source_suffix}} out/compile.txt
	@mkdir -p $(@D)
	$(COMPILE) -MMD -MP -c -o $@ $<
{{/static}}
{{#shared}}

$(SHARED): $(SHARED_OBJECTS) out/link.txt
	@mkdir -p $(@D)
	$(LINK) -shared -Wl,-soname,$(SONAME) -o $@ $(SHARED_OBJECTS) $(LIBS)
ifeq ($(SPLIT_DEBUG),1)
	$(OBJCOPY) --only-keep-debug $@ $@.debug
	$(OBJCOPY) --strip-unneeded --add-gnu-debuglink=$@.debug $@
endif
	ln -sf $(@F) out/lib/$(SONAME)
	ln -sf $(SONAME) out/lib/$(LIBRARY).so

# -fvisibility=hidden: only what is marked with {{macro_prefix}}API is exported.
out/obj/shared/%.o: %.{{source_suffix}} out/compile.txt
	@mkdir -p $(@D)
	$(COMPILE) -fPIC -fvisibility=hidden -MMD -MP -c -o $@ $<
{{/shared}}

$(EXAMPLE): example/main.{{source_suffix}} $(USED_LIBRARY) out/compile.txt out/link.txt
	@mkdir -p $(@D) out/obj
	$(COMPILE) -MMD -MP -MT $@ -MF out/obj/example.d -c -o $@.o $<
	$(LINK_PROGRAM) -o $@ $@.o $(USED_LIBRARY) $(LIBS)
{{#tests}}

out/tests/%: tests/%.{{source_suffix}} $(USED_LIBRARY) out/compile.txt out/link.txt
	@mkdir -p $(@D) out/obj/tests
	$(COMPILE) -MMD -MP -MT $@ -MF out/obj/tests/$*.d -c -o $@.o $<
	$(LINK_PROGRAM) -o $@ $@.o $(USED_LIBRARY) $(LIBS)

check: $(TESTS)
	@failed=0; for test in $(TESTS); do \
	  if ./$$test; then echo "passed: $$test"; else echo "FAILED: $$test"; failed=1; fi; \
	done; exit $$failed
{{/tests}}

define PKG_CONFIG_FILE
prefix=$(PREFIX)
libdir=$${prefix}/lib
includedir=$${prefix}/include
{{#has_dollar}}
dollar=$$
{{/has_dollar}}

Name: $(NAME)
Description: $(DESCRIPTION)
Version: $(VERSION)
{{#has_packages}}
{{#shared}}
Requires.private: $(PACKAGES)
{{/shared}}
{{^shared}}
Requires: $(PACKAGES)
{{/shared}}
{{/has_packages}}
Cflags: -I$${includedir}
Libs: -L$${libdir} -l{{link_name}}
endef
export PKG_CONFIG_FILE

install: all
	@printf '%s\n' "$$PKG_CONFIG_FILE" > out/$(NAME).pc
	install -d "$(DESTDIR)$(PREFIX)/lib/pkgconfig"
	install -m 644 out/$(NAME).pc "$(DESTDIR)$(PREFIX)/lib/pkgconfig/$(NAME).pc"
	for header in $(HEADERS); do install -D -m 644 $$header "$(DESTDIR)$(PREFIX)/$$header" || exit 1; done
{{#static}}
	install -m 644 $(STATIC) "$(DESTDIR)$(PREFIX)/lib/$(LIBRARY).a"
{{/static}}
{{#shared}}
	install -m 755 $(SHARED) "$(DESTDIR)$(PREFIX)/lib/$(notdir $(SHARED))"
	ln -sf $(notdir $(SHARED)) "$(DESTDIR)$(PREFIX)/lib/$(SONAME)"
	ln -sf $(SONAME) "$(DESTDIR)$(PREFIX)/lib/$(LIBRARY).so"
ifeq ($(SPLIT_DEBUG),1)
	install -D -m 644 $(SHARED).debug "$(DESTDIR)$(PREFIX)/lib/.debug/$(notdir $(SHARED)).debug"
endif
{{/shared}}

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/lib/pkgconfig/$(NAME).pc"
	for header in $(HEADERS); do rm -f "$(DESTDIR)$(PREFIX)/$$header"; done
	@cd "$(DESTDIR)$(PREFIX)/include" 2>/dev/null && \
	  rmdir -p $(patsubst include/%/,%,$(sort $(dir $(HEADERS)))) 2>/dev/null || true
{{#static}}
	rm -f "$(DESTDIR)$(PREFIX)/lib/$(LIBRARY).a"
{{/static}}
{{#shared}}
	rm -f "$(DESTDIR)$(PREFIX)/lib/$(LIBRARY).so"
	rm -f "$(DESTDIR)$(PREFIX)/lib/$(SONAME)"
	rm -f "$(DESTDIR)$(PREFIX)/lib/$(notdir $(SHARED))"
	rm -f "$(DESTDIR)$(PREFIX)/lib/.debug/$(notdir $(SHARED)).debug"
	@rmdir "$(DESTDIR)$(PREFIX)/lib/.debug" 2>/dev/null || true
{{/shared}}
{{/library}}

clean:
	rm -rf out

# These two files hold the commands of the last build. If a command or the list of
# files is different now, for example because of other flags, the build starts again.
COMPILE_NOW := $(strip $(COMPILE))
{{#executable}}
LINK_NOW := $(strip $(LINK) $(OBJECTS) $(LIBS) $(SPLIT_DEBUG))
{{/executable}}
{{#library}}
LINK_NOW := $(strip $(LINK) $(AR) $(SOURCES) $(LIBS) $(VERSION) $(SPLIT_DEBUG))
{{/library}}
ifneq ($(strip $(file <out/compile.txt)),$(COMPILE_NOW))
.PHONY: out/compile.txt
endif
ifneq ($(strip $(file <out/link.txt)),$(LINK_NOW))
.PHONY: out/link.txt
endif
out/compile.txt:
	@mkdir -p $(@D)
	@printf '%s\n' '$(subst ','\'',$(COMPILE_NOW))' > $@
out/link.txt:
	@mkdir -p $(@D)
	@printf '%s\n' '$(subst ','\'',$(LINK_NOW))' > $@

# The headers that each file includes. Only out/obj has such files; elsewhere a program could
# have a name that ends with .d.
-include $(shell find out/obj -type f -name '*.d' 2>/dev/null)
{{/make}}
