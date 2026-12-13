#!/bin/sh
# Builds the tests with coverage instrumentation, runs them and reports how much of src/ they exercise: a table per
# file on the terminal, and build/coverage/coverage.xml (Cobertura) for tools such as Codecov.
# Needs gcovr (for example: pipx install gcovr) on top of what test/run.sh needs. gcovr reads gcc's coverage data
# with gcov by default; when building with clang, set GCOV="llvm-cov gcov".
set -e
cd "$(dirname "$0")/.."
CXXFLAGS="--coverage -O0 -g" LDFLAGS="--coverage" cmake -S test -B build/coverage
cmake --build build/coverage --parallel
ctest --test-dir build/coverage --output-on-failure
gcovr --root . --filter src/ --gcov-executable "${GCOV:-gcov}" \
  --txt build/coverage/coverage.txt --xml build/coverage/coverage.xml
cat build/coverage/coverage.txt
