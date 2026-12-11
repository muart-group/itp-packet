#!/bin/sh
# Builds the library and the tests with the host compiler and runs them. Needs CMake 3.20 or newer and a C++20
# compiler (set CXX to choose one before the first run). GoogleTest is downloaded on the first run.
# Arguments go to ctest, for example: test/run.sh -R MhkFahrenheit
set -e
cd "$(dirname "$0")/.."
cmake -S test -B build/test
cmake --build build/test --parallel
ctest --test-dir build/test --output-on-failure "$@"
