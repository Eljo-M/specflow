.PHONY: all build test asan bench clean

all: build test

build:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
	cmake --build build -j

test: build
	ctest --test-dir build --output-on-failure

asan:
	cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSPECFLOW_ENABLE_SANITIZERS=ON
	cmake --build build-asan -j
	ctest --test-dir build-asan --output-on-failure

bench: build
	./build/specflow_bench

clean:
	rm -rf build build-asan
