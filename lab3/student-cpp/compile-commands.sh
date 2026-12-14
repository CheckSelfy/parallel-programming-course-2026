#!/usr/bin/env bash
# Writes compile_commands.json (for clangd / VS Code / CLion) with the same flags
# that build.sh and the stage 1 build use. Run it again after adding or moving files.
set -euo pipefail
cd "$(dirname "$0")"

CXX=${CXX:-g++}
BOOST=$(brew --prefix boost 2>/dev/null || true)
KIT_FLAGS="-O2 -std=c++20 -pthread -Wall -Wno-unused-parameter -Wno-unused-private-field -Isrc ${BOOST:+-I$BOOST/include}"
STAGE1_FLAGS="-O3 -march=native -std=c++20 -pthread -Wall"

first=1
entry() { # path flags
  [ $first = 0 ] && echo ","
  first=0
  printf '  {"directory": "%s", "command": "%s %s -c %s", "file": "%s/%s"}\n' \
    "$(pwd)" "$2" "$3" "$1" "$(pwd)" "$1"
}

{
  echo "["
  for f in src/*.cpp src/stage2/*.cpp tools/*.cpp; do entry "$f" "$CXX" "$KIT_FLAGS"; done
  for f in src/stage1/*.cpp; do entry "$f" "$CXX" "$STAGE1_FLAGS"; done
  echo "]"
} > compile_commands.json

echo "wrote $(pwd)/compile_commands.json"
