#!/bin/bash
# A start of the Linux port with no game files (.github/workflows/linux-port.yml, docs/linux-port.md#ci): the
# executable must load (its libraries are all found), make the user folder ($XDG_DATA_HOME/gtasa-pc, else
# ~/.local/share/gtasa-pc), and stop at the data-folder check with its message and exit status 1, in each of the ways a
# data folder is looked for. Run in a scratch HOME and folder with an empty environment, so it touches nothing of the
# machine's user, and with no display (SDL is never started before the check).
#
# GTASA_START_ENV adds NAME=VALUE settings to each start (LD_DEBUG=libs to see what loads).
#
# usage: start-check.sh EXECUTABLE
set -u
executable=$(realpath "$1")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
mkdir -p "$scratch/home" "$scratch/start" "$scratch/empty" "$scratch/xdg"
failed=0

# check NAME EXPECTED-TEXT ARGS...: exit status 1 and the text on stderr; $extra_env, if set, is one more NAME=VALUE
extra_env=
check() {
  local name=$1 expected=$2
  shift 2
  # at most 60 s: a start that waits on something is a failure too
  (cd "$scratch/start" && timeout 60 env -i HOME="$scratch/home" PATH=/usr/bin:/bin $extra_env ${GTASA_START_ENV:-} \
     "$executable" "$@") > "$scratch/out" 2>&1
  local status=$?
  echo "--- $name: exit status $status"
  cat "$scratch/out"
  if [ "$status" = 124 ]; then
    echo "::error::$name: still running after 60 s"
    failed=1
  elif [ "$status" != 1 ]; then
    echo "::error::$name: exit status $status, not 1"
    failed=1
  elif ! grep -q "$expected" "$scratch/out"; then
    echo "::error::$name: no \"$expected\" in its output"
    failed=1
  fi
}

check "no data folder" "isn't the game's folder"
check "--data, an empty folder" "isn't the game's folder" --data "$scratch/empty"
check "--data=, a missing folder" "can't open the data folder" --data="$scratch/missing"
extra_env="GTASA_DATA=$scratch/empty"
check "GTASA_DATA, an empty folder" "isn't the game's folder"
extra_env="XDG_DATA_HOME=$scratch/xdg"
check "XDG_DATA_HOME set, no data folder" "isn't the game's folder"
extra_env=
for folder in "$scratch/home/.local/share/gtasa-pc" "$scratch/xdg/gtasa-pc"; do
  if [ -d "$folder" ]; then
    echo "--- the user folder: ${folder#"$scratch/"} is there"
  else
    echo "::error::no ${folder#"$scratch/"} made"
    failed=1
  fi
done
exit $failed
