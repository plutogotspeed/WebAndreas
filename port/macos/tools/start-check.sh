#!/bin/bash
# A start of gtasa-pc.app with no game files (docs/macos-port.md#ci): the executable must load (its libraries are all
# found), make the user folder in ~/Library/Application Support, and stop at the data-folder check with its message
# and exit status 1, in each of the three ways a data folder is looked for. Run in a scratch HOME and folder, so it
# touches nothing of the machine's user. GTASA_START_ARCH=x86_64 starts that slice of a universal .app (Rosetta).
#
# GTASA_START_ENV adds NAME=VALUE settings to each start (DYLD_PRINT_LIBRARIES=1 to see what loads).
#
# usage: start-check.sh APP
# (no set -u: macOS's /bin/bash 3.2 takes an empty "${launcher[@]}" for an unset variable)
app=$1
executable="$app/Contents/MacOS/gtasa-pc"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
mkdir -p "$scratch/home" "$scratch/start" "$scratch/empty"
launcher=()
if [ -n "${GTASA_START_ARCH:-}" ]; then
  launcher=(arch "-$GTASA_START_ARCH")
fi
failed=0

# check NAME EXPECTED-TEXT ARGS...: exit status 1 and the text on stderr; $extra_env, if set, is one more NAME=VALUE
extra_env=
start_dir="$scratch/start"
check() {
  local name=$1 expected=$2
  shift 2
  # at most 60 s (macOS has no timeout(1)): a start that waits on something (a dialog) is a failure too
  (cd "$start_dir" && env -i HOME="$scratch/home" PATH=/usr/bin:/bin $extra_env $GTASA_START_ENV \
     /usr/bin/perl -e 'alarm 60; exec @ARGV or die' "${launcher[@]}" "$executable" "$@") \
    > "$scratch/out" 2>&1
  local status=$?
  echo "--- $name: exit status $status"
  cat "$scratch/out"
  if [ "$status" = 142 ]; then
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
check "--data, a missing folder" "can't open the data folder" --data "$scratch/missing"
extra_env="GTASA_DATA=$scratch/empty"
check "GTASA_DATA, an empty folder" "isn't the game's folder"
# a start in / (the Finder's): the folder chooser (#4673), which a test's GTASA_PORT_DATA_CHOOSE stands for (an empty
# folder: not the game's) and GTASA_PORT_NO_MESSAGE_BOX leaves out; both end at the message, nothing waits
start_dir=/
extra_env="GTASA_PORT_DATA_CHOOSE=$scratch/empty"
check "from /, an empty folder chosen" "isn't the game's folder"
extra_env="GTASA_PORT_NO_MESSAGE_BOX=1"
check "from /, no chooser" "isn't the game's folder"
start_dir="$scratch/start"
extra_env=
if [ ! -d "$scratch/home/Library/Application Support/gtasa-pc" ]; then
  echo "::error::no ~/Library/Application Support/gtasa-pc made"
  failed=1
else
  echo "--- the user folder: ~/Library/Application Support/gtasa-pc is there"
fi
exit $failed
