# A short way to the usual steps. CMake does the work, in the directory build.
BUILD ?= build
PREFIX ?= /usr/local
CMAKE ?= cmake

.PHONY: all check install uninstall clean

all:
	$(CMAKE) -S . -B "$(BUILD)" -DBUILD_TESTING=OFF
	$(CMAKE) --build "$(BUILD)"

check:
	$(CMAKE) -S . -B "$(BUILD)" -DBUILD_TESTING=ON
	$(CMAKE) --build "$(BUILD)"
	cd "$(BUILD)" && ctest --output-on-failure

install: all
	DESTDIR="$(DESTDIR)" $(CMAKE) --install "$(BUILD)" --prefix "$(PREFIX)"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/pong"

clean:
	rm -rf "$(BUILD)"
