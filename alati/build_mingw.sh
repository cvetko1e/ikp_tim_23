#!/usr/bin/env bash
# Brzo prevođenje i pokretanje testova sa MinGW-w64 g++ (Git Bash).
# Zvanični build je IKP_Tim23.sln u Visual Studio-u; ovaj skript služi za brzu proveru
# na mašini bez Windows SDK-a i za automatske provere. Prevodi sa upozorenjima kao greškama.
#
# Upotreba: alati/build_mingw.sh [--bez-testova] [prefiks-testova]
#   alati/build_mingw.sh            gradi sve i pokreće sve testove
#   alati/build_mingw.sh Red_       gradi sve i pokreće samo testove čije ime počinje sa Red_
#   alati/build_mingw.sh --bez-testova
set -euo pipefail
shopt -s nullglob
cd "$(dirname "$0")/.."

CXX=${CXX:-g++}
OUT=build/mingw
mkdir -p "$OUT"

FLAGS=(-std=c++17 -g -O1 -Wall -Wextra -Wpedantic -Wconversion -Werror
       -ICommon -INetwork -DWIN32_LEAN_AND_MEAN -DNOMINMAX)
LIBS=(-lws2_32)

COMMON=(Common/*.cpp)
NETWORK=(Network/*.cpp)

echo "== Tests"
"$CXX" "${FLAGS[@]}" "${COMMON[@]}" "${NETWORK[@]}" Tests/*.cpp -o "$OUT/Tests.exe" "${LIBS[@]}"
for program in Agregator Izvor Potrosac Putanje; do
  echo "== $program"
  "$CXX" "${FLAGS[@]}" "${COMMON[@]}" "${NETWORK[@]}" "$program"/*.cpp -o "$OUT/$program.exe" "${LIBS[@]}"
done

if [ "${1:-}" = "--bez-testova" ]; then
  exit 0
fi
echo "== Pokretanje testova"
"$OUT/Tests.exe" ${1:+"$1"}
