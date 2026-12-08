#!/bin/sh
# Builds the library with the host compiler and runs the tests. Needs a C++20 compiler (set CXX to choose one).
set -e
cd "$(dirname "$0")/.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -Isrc test/*.cpp src/*.cpp src/packets/*.cpp -o "$out/itp_packet_tests"
"$out/itp_packet_tests"
