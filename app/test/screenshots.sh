#!/usr/bin/env bash
# Redraws the README screenshots (docs/screenshots/) from ../../app.bin.
# usage: test/screenshots.sh <dessen checkout with build/dessen built>
set -eu
DESSEN=${1:?dessen checkout}
HERE=$(cd "$(dirname "$0")" && pwd)
APP="$HERE/../../app.bin"
OUT="$HERE/../../docs/screenshots"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"

# shot <png> <board: touch|buttons> <keys> [new]: fresh card, a first run to read the library, then the keys.
shot() {
  rm -rf "$WORK/net" "$WORK/fs"
  python3 -I "$HERE/shots.py" "$WORK/net" "$WORK/fs"
  run "$2" "" /dev/null
  [ -n "${4:-}" ] && python3 -I "$HERE/shots.py" "$WORK/net" "$WORK/fs.new" new
  # The check for new purchases runs once a week.
  [ -n "${4:-}" ] && export DESSEN_NOW=$(($(date +%s) + 8 * 86400))
  run "$2" "$3" "$OUT/$1"
  unset DESSEN_NOW
}
run() {
  local env=(DESSEN_SCREEN=480x800 DESSEN_FS_ROOT="$WORK/fs" DESSEN_NET_ROOT="$WORK/net" DESSEN_BOARD="$1")
  [ "$1" = buttons ] && env+=(DESSEN_HINTS=1)
  [ "$3" != /dev/null ] && env+=(DESSEN_SNAPSHOT="$3")
  printf '%b' "$2" | env "${env[@]}" "$DESSEN/build/dessen" "$APP" >/dev/null 2>&1
}

shot library-touch.png touch ""
shot library-buttons.png buttons ""
shot series-touch.png touch "c"
shot buy-list-touch.png touch "nnncc"
shot buy-confirm-touch.png touch "nnnccct240,720;"
shot buy-confirm-buttons.png buttons "nnnccc"
shot settings-touch.png touch "ppc"
shot settings-buttons.png buttons "ppc"
shot buying-on-touch.png touch "ppcnncc"
shot get-coins-touch.png touch "ppcnnnc"
shot new-purchases-buttons.png buttons "" new
RELEASE=2.2.0 shot app-update-touch.png touch "ppcnnnnc"
echo "screenshots in $OUT"
