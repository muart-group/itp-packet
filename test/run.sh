#!/bin/sh
# Builds the library with the host compiler and runs the tests. Needs a C++20 compiler (set CXX to choose one).
# Each test/*.cpp is its own program (with its own main and its own itp_log_write/itp_millis).
set -e
cd "$(dirname "$0")/.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
for test in test/*.cpp; do
  name="$(basename "$test" .cpp)"
  echo "== $name"
  "${CXX:-c++}" -std=c++20 -Isrc "$test" src/*.cpp src/packets/*.cpp -o "$out/$name"
  "$out/$name"
done
