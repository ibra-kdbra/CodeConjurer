# Short forms for the commands of CMake.
BUILD ?= build

.PHONY: build test install clean

build:
	cmake -S . -B $(BUILD)
	cmake --build $(BUILD)

test: build
	ctest --test-dir $(BUILD) --output-on-failure

install: build
	cmake --install $(BUILD)

clean:
	rm -rf $(BUILD)
