#!/bin/sh
# Formats src/ and test/ with clang-format. With --check, changes nothing and fails if a file would change.
# Set CLANG_FORMAT_VERSION to the version to use (CI's is in .github/workflows/ci.yml; the devcontainer sets it for
# you). Needs pipx or uv, which fetch that version; set CLANG_FORMAT instead to use a clang-format of your own.
set -e
cd "$(dirname "$0")/.."

if [ -z "$CLANG_FORMAT" ]; then
  if [ -z "$CLANG_FORMAT_VERSION" ]; then
    echo "Set CLANG_FORMAT_VERSION to the version in .github/workflows/ci.yml, or CLANG_FORMAT to your own." >&2
    exit 1
  fi
  if command -v pipx >/dev/null 2>&1; then
    CLANG_FORMAT="pipx run clang-format==$CLANG_FORMAT_VERSION"
  elif command -v uvx >/dev/null 2>&1; then
    CLANG_FORMAT="uvx --from clang-format==$CLANG_FORMAT_VERSION clang-format"
  else
    echo "Install pipx or uv, or set CLANG_FORMAT to clang-format $CLANG_FORMAT_VERSION." >&2
    exit 1
  fi
fi

if [ "$1" = "--check" ]; then
  mode="--dry-run --Werror"
else
  mode="-i"
fi

# shellcheck disable=SC2086 # the command and its options are meant to be split into words
find src test \( -name '*.cpp' -o -name '*.h' \) -print0 | xargs -0 $CLANG_FORMAT $mode
