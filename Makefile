# Быстрые цели разработки Kage.

BUILD_DIR ?= build
GENERATOR ?= Ninja

.PHONY: all build test format format-check lint clean help

all: build test

help:
	@echo "make build | test | format | format-check | lint | clean"

build:
	cmake -S . -B $(BUILD_DIR) -G $(GENERATOR) -DCMAKE_BUILD_TYPE=Debug
	cmake --build $(BUILD_DIR)

test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure

format:
	clang-format -i $$(find include src plugins tests -type f \( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.hpp' \))

format-check:
	clang-format --dry-run --Werror $$(find include src plugins tests -type f \( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.hpp' \))

lint: build
	@if command -v clang-tidy >/dev/null 2>&1; then \
	  clang-tidy -p $(BUILD_DIR) \
	    src/core/alloc.c src/core/log.c src/core/event.c src/core/plugin.c src/core/api.c; \
	else \
	  echo "clang-tidy not found"; exit 1; \
	fi

clean:
	rm -rf $(BUILD_DIR)
