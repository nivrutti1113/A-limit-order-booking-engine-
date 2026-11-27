CXX ?= g++
CMAKE ?= cmake
BUILD_DIR ?= build
PYTHON ?= python

.PHONY: all build test bench results plots clean

all: build

build:
	$(CMAKE) -B $(BUILD_DIR) -G "Ninja" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_COMPILER_ID=GNU" "-DCMAKE_CXX_COMPILER_VERSION=13.2.0" "-DCMAKE_C_COMPILER_ID=GNU" "-DCMAKE_C_COMPILER_VERSION=13.2.0" "-DCMAKE_CXX_COMPILER_WORKS=TRUE" "-DCMAKE_C_COMPILER_WORKS=TRUE" "-DCMAKE_CXX_STANDARD_COMPUTED_DEFAULT=17" "-DCMAKE_CXX_EXTENSIONS_COMPUTED_DEFAULT=OFF" "-DCMAKE_C_STANDARD_COMPUTED_DEFAULT=17" "-DCMAKE_C_EXTENSIONS_COMPUTED_DEFAULT=OFF"
	$(CMAKE) --build $(BUILD_DIR) -j

test: build
	$(BUILD_DIR)/lob_tests.exe

bench: build
	$(BUILD_DIR)/lob_bench.exe

results: build
	$(PYTHON) python/analyze.py

plots: results

clean:
	rm -rf $(BUILD_DIR)
