#!/usr/bin/env bash
# Drives ../../app.bin in dessen's desktop runner against a fake J-Novel Club.
# usage: test/run.sh <dessen checkout with build/dessen built>
set -u
DESSEN=${1:?dessen checkout}
HERE=$(cd "$(dirname "$0")" && pwd)
APP="$HERE/../../app.bin"
RUNNER="$DESSEN/build/dessen"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
fails=0

# run <name> <keys> [optimizer]: fresh card and server, then feed keys to the app.
run() {
  rm -rf "$WORK/net" "$WORK/fs"
  python3 -I "$HERE/fixtures.py" "$WORK/net" "$WORK/fs" ${3:+optimizer}
  [ -n "${SETUP:-}" ] && eval "$SETUP"
  again "$2"
  CASE=$1
}
# again <keys>: run the app once more on the same card and server.
again() {
  # TOUCH=1: a touch-only reader in portrait, with no button hints.
  if [ -n "${TOUCH:-}" ]; then
    printf '%b' "$1" | DESSEN_BOARD=touch DESSEN_SCREEN=480x800 DESSEN_FS_ROOT="$WORK/fs" DESSEN_NET_ROOT="$WORK/net" \
      "$RUNNER" "$APP" >"$WORK/out" 2>"$WORK/err"
  else
    printf '%b' "$1" | DESSEN_HINTS=1 DESSEN_FS_ROOT="$WORK/fs" DESSEN_NET_ROOT="$WORK/net" "$RUNNER" "$APP" \
      >"$WORK/out" 2>"$WORK/err"
  fi
}
# in_days <days> <keys>: the same as again, that many days from now.
in_days() { DESSEN_NOW=$(($(date +%s) + $1 * 86400)) again "$2"; }
expect() {  # expect <text the screen trace must contain>
  if ! grep -qF -- "$1" "$WORK/out"; then echo "FAIL [$CASE] screen lacks: $1"; fails=$((fails + 1)); fi
}
lacks() {  # lacks <text the screen trace must not contain>
  if grep -qF -- "$1" "$WORK/out"; then echo "FAIL [$CASE] screen has: $1"; fails=$((fails + 1)); fi
}
expect_file() {
  if [ ! -f "$WORK/fs/$1" ]; then echo "FAIL [$CASE] missing file: $1"; fails=$((fails + 1)); fi
}
expect_no_file() {
  if [ -e "$WORK/fs/$1" ]; then echo "FAIL [$CASE] unexpected file: $1"; fails=$((fails + 1)); fi
}

# secret <file> <key> <value>: the file holds it encrypted, with the desktop runner's device ID.
secret() {
  local hex; hex=$(grep -o "\"$2_enc\":\"[0-9a-f]*" "$WORK/fs/app/$1" | sed 's/.*"//')
  [ "$(printf "$(echo "${hex:32}" | sed 's/../\\x&/g')" | openssl enc -d -aes-128-cbc -K 00112233445566778899aabbccddeeff -iv "${hex:0:32}" 2>/dev/null)" = "jnc1:$3" ] ||
    { echo "FAIL [$CASE] $1: $2 is not saved encrypted"; fails=$((fails + 1)); }
}

LIB="$WORK/net/labs.j-novel.club/app/v2/me/library%3Finclude=serie&format=json"

# The app opens on the series list (Part 1 is selected); Confirm opens a series.
run "library is read and sorted by series" "b"
expect "25 volumes in 6 series."
expect "Refresh library"
expect "Updated today"
expect "Page 1/2"
expect "Ascendance of a Bookworm: Part 1"
expect "4 volumes"
expect_file "app/library.idx"
grep "Ascendance of a Bookworm: Part [0-9]$" "$WORK/out" | tail -5 | grep -o "Part [0-9]" | tr '\n' ' ' |
  grep -q "Part 1 Part 2 Part 3 Part 4 Part 5" || { echo "FAIL [$CASE] series not in A-Z order"; fails=$((fails + 1)); }

run "series list pages" "nnnnnb"
expect "Page 2/2"
expect "Héros “Quoted”"
expect "1 volume"

run "volumes of a series, in order" "c"
expect " Volume 1"
expect "Released 2021-03-01"
expect "Out 2099-06-01"
expect "Short 2"
expect "On reader"
expect "Preorder"
grep "^text [0-9]*,[0-9]* Volume [0-9]$" "$WORK/out" | tail -4 | grep -o "Volume [0-9]" | tr '\n' ' ' |
  grep -q "Volume 1 Volume 3 Volume 4 Volume 5" || { echo "FAIL [$CASE] volumes not in number order"; fails=$((fails + 1)); }

run "back returns to the series list" "cb"
expect "Ascendance of a Bookworm: Part 5"

run "second start uses the cache" "b"
rm -r "$WORK/net/labs.j-novel.club/app/v2/me"
again "b"
expect "Ascendance of a Bookworm: Part 1"
grep -q "Reading your library" "$WORK/out" && { echo "FAIL [$CASE] library read again"; fails=$((fails + 1)); }

# New purchases: the app asks first ("Update now" is selected).
run "new purchases: update now" "b"
JNC_BOOKS=26 python3 -I "$HERE/fixtures.py" "$WORK/net" "$WORK/fs.new"
in_days 8 "cb"
expect "Checking for new purchases"
expect "You bought volumes since the library was last read."
expect "26 volumes in 7 series."

run "new purchases: later" "b"
JNC_BOOKS=26 python3 -I "$HERE/fixtures.py" "$WORK/net" "$WORK/fs.new"
in_days 8 "pc"
expect "New purchases on J-Novel Club. Refresh library adds them."
expect "New purchases to add"
grep -q "26 volumes in 7 series." "$WORK/out" && { echo "FAIL [$CASE] library read without asking"; fails=$((fails + 1)); }
expect_file "app/later.dat"
in_days 30 "b"
expect "New purchases to add"
lacks "Checking for new purchases"
grep -q "You bought volumes since" "$WORK/out" && { echo "FAIL [$CASE] asked again after Later"; fails=$((fails + 1)); }
again "pcb"
expect "26 volumes in 7 series."
again "b"
grep -q "New purchases to add" "$WORK/out" && { echo "FAIL [$CASE] still marked after a refresh"; fails=$((fails + 1)); }

# The list's status sits at the bottom: the buttons stay put while it changes.
run "status line at the bottom" "b"
again "b"
[ "$(grep -o "^text [0-9]*,[0-9]* Settings$" "$WORK/out" | sort -u | wc -l)" -eq 1 ] ||
  { echo "FAIL [$CASE] Settings button moved"; fails=$((fails + 1)); }

run "no new purchases" "b"
in_days 8 "b"
expect "Checking for new purchases"
awk '/^refresh/{last=f; f=""; next} {f=f $0 "\n"} END{printf "%s", last}' "$WORK/out" | grep -q "Checking for new" &&
  { echo "FAIL [$CASE] check message left on screen"; fails=$((fails + 1)); }
grep -q "Reading your library" "$WORK/out" && { echo "FAIL [$CASE] library read again"; fails=$((fails + 1)); }

run "new purchases: checked once a week" "b"
in_days 6 "b"
lacks "Checking for new purchases"
in_days 7 "b"
expect "Checking for new purchases"
in_days 13 "b"
lacks "Checking for new purchases"
in_days 15 "b"
expect "Checking for new purchases"
DESSEN_NOW=100 again "b"  # the clock isn't set
lacks "Checking for"

run "new purchases: a failed check is tried again after a day" "b"
mv "$WORK/net/labs.j-novel.club" "$WORK/net/gone"
in_days 8 "b"
expect "Checking for new purchases"
in_days 8 "b"
lacks "Checking for new purchases"
mv "$WORK/net/gone" "$WORK/net/labs.j-novel.club"
in_days 10 "b"
expect "Checking for new purchases"
in_days 12 "b"
lacks "Checking for new purchases"

run "new purchases: still marked when the refresh fails" "b"
JNC_BOOKS=26 python3 -I "$HERE/fixtures.py" "$WORK/net" "$WORK/fs.new"
rm "$LIB&skip=0&limit=8"
in_days 8 "cb"
expect "You bought volumes since the library was last read."
in_days 8 "b"
expect "New purchases to add"

run "refresh reads the library again" "b"
again "pcb"
expect "Reading your library"
expect "25 volumes in 6 series."
expect_file "app/lib-a00.dat"
expect_no_file "app/lib-b00.dat"

# A refresh that fails half way keeps the old list.
run "failed refresh keeps the cache" "b"
echo 500 > "$LIB&skip=8&limit=8.status"
again "pcb"
expect "Ascendance of a Bookworm: Part 1"
expect_file "app/lib-b00.dat"
expect_no_file "app/lib-a00.dat"

# 6 volumes no longer fit one response: smaller requests are used.
BIG_BOOKS=1 run "large library answers" "b"
expect "25 volumes in 6 series."

JNC_BOOKS=425 run "big library" "b"
expect "425 volumes in 46 series."
expect "Page 1/10"
again "nnnnnnnnnnc"
expect " Volume 1"
grep "^text [0-9]*,[0-9]* Volume [0-9]*$" "$WORK/out" | tail -5 | grep -o "Volume [0-9]*" | tr '\n' ' ' |
  grep -q "Volume 1 Volume 2 Volume 3 Volume 4 Volume 5" || { echo "FAIL [$CASE] big series out of order"; fails=$((fails + 1)); }

# A download that stalls is stopped with Back: nothing is kept, and the Back
# that stopped it does not also leave the volume list.
SETUP='for f in "$WORK/net/dl.test/"*.epub; do touch "$f.stall"; done' run "download stopped" "nnnnnccb"
expect "Press Back to stop."
expect "Download stopped. Nothing was saved."
expect_no_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"
expect_no_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub.part"
[ "$(grep '^text 28,16 ' "$WORK/out" | tail -1)" = "text 28,16 Héros “Quoted”" ] ||
  { echo "FAIL [$CASE] Back left the volume list"; fails=$((fails + 1)); }

run "download direct" "nnnnncc"
expect "Downloading"
expect "Step 1 of 3: connecting to Wi-Fi"
expect "Step 2 of 3: asking for the download link"
expect "Step 3 of 3: saving the book to the card."
expect "Saved to /J-Novel Club."
expect_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

run "not an EPUB is deleted" "cnnnc"
expect "not a valid EPUB and was deleted"
expect_no_file "J-Novel Club/Ascendance of a Bookworm - Part 1 Volume 5.epub"

run "preorder refused" "cnnc"
expect "preorder and cannot be downloaded"

run "open a book saved under the old name" "cc"
expect "[launch reader /J-Novel Club/Ascendance of a Bookworm_ Part 1 Volume 1.epub]"

run "optimizer down falls back to J-Novel Club" "nnnnncc" optimizer
expect "straight from J-Novel Club"
expect_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

SETUP='rm "$WORK/fs/app/config.json"' run "sign in on the reader" "cceve@example.com\nsecret\nb"
expect "Sign in first"
expect "25 volumes in 6 series."
secret config.json password secret
secret token.json id tok123
grep -q '"email":"eve@example.com"' "$WORK/fs/app/config.json" || { echo "FAIL [$CASE] email not saved"; fails=$((fails + 1)); }

# The passwords and the token are encrypted on the card. SEALED ("hunter2") is
# also read by the web card's test (test/jnc.test.mjs).
SEALED=0f1e2d3c4b5a69788796a5b4c3d2e1f005f6e7cb3915ccc28a542f6ad99533d9
OTHER=0f1e2d3c4b5a69788796a5b4c3d2e1f005f6e7cb3915ccc28a542f6ad9953300
enc_config() {  # enc_config <password_enc> [<optimizer_key_enc>]
  echo "{\"email\":\"me@example.com\",\"password_enc\":\"$1\",\"server\":\"http://opt.test\",\"optimizer_key_enc\":\"${2:-$1}\",\"use_server\":\"off\",\"buy_with_coins\":\"on\"}" > "$WORK/fs/app/config.json"
}
run "plain passwords are encrypted at start" "b" optimizer
secret config.json optimizer_key k
grep -qE '"(password|optimizer_key)":' "$WORK/fs/app/config.json" && { echo "FAIL [$CASE] plain password left"; fails=$((fails + 1)); }
cp "$WORK/fs/app/config.json" "$WORK/before"
again "b"
cmp -s "$WORK/before" "$WORK/fs/app/config.json" || { echo "FAIL [$CASE] config.json written again"; fails=$((fails + 1)); }

SETUP='enc_config $SEALED; echo "{\"id\":\"plain\"}" > "$WORK/fs/app/token.json"' run "encrypted sign-in and a plain token" "b"
expect "25 volumes in 6 series."
secret config.json password hunter2
secret token.json id plain

SETUP='enc_config $OTHER' run "another reader's sign-in: asked again, and kept" "ppcnncb"
expect "can't be read on this reader. Sign in again in Settings."
expect "Buying with coins is off."
[ "$(grep -o "$OTHER" "$WORK/fs/app/config.json" | wc -l)" -eq 2 ] || { echo "FAIL [$CASE] encrypted passwords lost"; fails=$((fails + 1)); }

SETUP='enc_config zz' run "damaged password" "b"
expect "can't be read on this reader."

# An expired token (410) must trigger a new sign-in; here that sign-in is refused, which shows it ran.
SETUP='echo "{\"id\":\"old\"}" > "$WORK/fs/app/token.json"; echo 410 > "$LIB&skip=0&limit=8.status"; echo 401 > "$WORK/net/labs.j-novel.club/app/v2/auth/login%3Fformat=json.status"' run "expired token signs in again" "b"
expect "J-Novel Club rejected this email and password."

SETUP='echo 401 > "$WORK/net/labs.j-novel.club/app/v2/auth/login%3Fformat=json.status"' run "rejected sign-in" "b"
expect "J-Novel Club rejected this email and password."
expect_no_file "app/library.idx"

run "optimizer switch" "ppcncb" optimizer
expect "Downloads now come straight from J-Novel Club."
grep -q '"use_server":"off"' "$WORK/fs/app/config.json" ||
  { echo "FAIL [$CASE] optimizer not switched off in config.json"; fails=$((fails + 1)); }

SETUP='f="$WORK/net/opt.test/app/v2/me/library/volume/vol01%3Fformat=json"; mkdir -p "${f%/*}"; echo "{\"error\":\"wrong or missing optimizer password\"}" > "$f"; echo 401 > "$f.status"' run "optimizer password refused" "nnnnncc" optimizer
expect "The optimizer rejected its password."
expect_no_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

SETUP='rm -r "$WORK/fs/J-Novel Club"' run "no J-Novel Club folder" "cc"
expect "the top of the card"
expect_file "Ascendance of a Bookworm - Part 1 Volume 1.epub"

# Buying with coins. The series list opens on Part 1; in its volume list the
# Buy row comes first when buying is on.
B1="J-Novel Club/Ascendance of a Bookworm - Part 1 Volume 2.epub"
run "buying off: no Buy row" "c"
grep -q "Buy with coins" "$WORK/out" && { echo "FAIL [$CASE] Buy row shown while buying is off"; fails=$((fails + 1)); }

BUY=1 run "buy list: volumes not in the library" "cc"
expect "Buy with coins"
expect "Volumes you don't own"
expect "3 volumes you don't own."
expect " Volume 2"
expect " Volume 6"
expect " Volume 7"
grep -q "^text [0-9]*,[0-9]* Ascendance of a Bookworm: Part 1 Volume" "$WORK/out" && { echo "FAIL [$CASE] series name repeated in rows"; fails=$((fails + 1)); }
expect "Out 2099-01-01"
grep -q "Fake" "$WORK/out" && { echo "FAIL [$CASE] volume text inside a description was listed"; fails=$((fails + 1)); }
expect_no_file "app/series.json"

BUY=1 run "price and balance; Confirm alone buys nothing" "cccc"
expect "Price: 799 coins. You have 1000, 201 after buying."
expect "Don't buy"
expect "Buy for 799 coins"
expect_no_file "$B1"

BUY=1 run "buy and download" "cccnc"
expect "Bought. Saved to /J-Novel Club."
expect_file "$B1"
expect "Press Down, then Confirm, to buy."
again "b"
expect "New purchases to add"
lacks "Checking for new purchases"

# Touch: the buttons stack on a narrow screen. Don't buy at y=638, Buy at y=720.
TOUCH=1 BUY=1 run "touch: one tap on Buy only selects it" "ccct240,720;"
expect "Tap Buy again, or hold it, to spend the coins."
expect_no_file "$B1"

TOUCH=1 BUY=1 run "touch: a second tap buys" "ccct240,720;t240,720;"
expect "Bought. Saved to /J-Novel Club."
expect_file "$B1"

TOUCH=1 BUY=1 run "touch: holding Buy buys" "cccT240,720;"
expect "Bought. Saved to /J-Novel Club."
expect_file "$B1"

TOUCH=1 BUY=1 run "touch: Don't buy leaves" "ccct240,638;"
expect "Tap Buy twice, or hold it, to buy."
expect " Volume 6"
expect_no_file "$B1"

TOUCH=1 BUY=1 run "touch: a tap beside the buttons does nothing" "ccct240,500;t240,500;"
expect_no_file "$B1"

# Touch-only readers: a back arrow (taps at its spot are Back) and page buttons.
last_frame() { awk '/^refresh/{last=f; f=""; next} {f=f $0 "\n"} END{printf "%s", last}' "$WORK/out"; }
TOUCH=1 run "touch: back arrow leaves a series" "ct30,38;"
last_frame | grep -q "4 volumes" || { echo "FAIL [$CASE] back arrow did not return to the series"; fails=$((fails + 1)); }
expect " Volume 1"

TOUCH=1 run "touch: back arrow leaves settings" "ppct30,38;"
last_frame | grep -q "Refresh library" || { echo "FAIL [$CASE] back arrow did not leave settings"; fails=$((fails + 1)); }

# The two action buttons share a row (y 50-102): taps pick by x.
TOUCH=1 run "touch: Settings button" "t100,76;"
last_frame | grep -q "Sign in again" || { echo "FAIL [$CASE] Settings did not open"; fails=$((fails + 1)); }
# Settings buttons: Sign in again (y 50-110), then one every 72 px.
TOUCH=1 run "touch: optimizer switch" "t100,76;t440,152;" optimizer
last_frame | grep -q "Downloads now come straight from J-Novel Club." || { echo "FAIL [$CASE] a tap on the switch did nothing"; fails=$((fails + 1)); }
last_frame | grep -q "Back to the library" && { echo "FAIL [$CASE] Back to the library shown beside the back arrow"; fails=$((fails + 1)); }
[ "$(grep -o "^text [0-9]*,[0-9]* Optimizer server$" "$WORK/out" | sort -u | wc -l)" -eq 1 ] ||
  { echo "FAIL [$CASE] the buttons moved"; fails=$((fails + 1)); }
TOUCH=1 BUY=1 run "touch: buying turned off" "t100,76;t100,224;t30,24;"
expect "Buying with coins is off."
last_frame | grep -q "Buying with coins is off." && { echo "FAIL [$CASE] message left in the library"; fails=$((fails + 1)); }
TOUCH=1 run "touch: QR code to get coins" "t100,76;t100,296;"
last_frame | grep -q "j-novel.club/user/coins" || { echo "FAIL [$CASE] no QR screen"; fails=$((fails + 1)); }
[ "$(last_frame | grep -c "^fill ")" -gt 150 ] || { echo "FAIL [$CASE] no QR code drawn"; fails=$((fails + 1)); }
TOUCH=1 run "touch: back arrow leaves the QR code" "t100,76;t100,296;t30,38;"
last_frame | grep -q "Sign in again" || { echo "FAIL [$CASE] not back in Settings"; fails=$((fails + 1)); }
run "QR code to get coins, with buttons" "ppcnnnc"
last_frame | grep -q "j-novel.club/user/coins" || { echo "FAIL [$CASE] no QR screen"; fails=$((fails + 1)); }

TOUCH=1 run "touch: below the settings buttons" "t100,76;t100,600;"
last_frame | grep -q "Sign in again" || { echo "FAIL [$CASE] Settings was left"; fails=$((fails + 1)); }
TOUCH=1 run "touch: Refresh button" ""
TOUCH=1 again "t350,94;"
expect "Reading your library"

TOUCH=1 JNC_BOOKS=425 run "touch: page buttons" ""
TOUCH=1 again "t300,770;t300,770;t100,770;"
expect "Next page"
expect "Page 3/"
last_frame | grep -q "Page 2/" || { echo "FAIL [$CASE] Previous page did not go back"; fails=$((fails + 1)); }

TOUCH=1 run "touch: no page buttons on a single page" ""
grep -q "Next page" "$WORK/out" && { echo "FAIL [$CASE] page buttons on a single page"; fails=$((fails + 1)); }

BUY=1 JNC_COINS=100 run "not enough coins" "cccnc"
expect "not enough. Coins can be bought on j-novel.club."
grep -q "Buy for 799 coins" "$WORK/out" && { echo "FAIL [$CASE] Buy offered without enough coins"; fails=$((fails + 1)); }
expect_no_file "$B1"

R="$WORK/net/labs.j-novel.club/app/v2/me/coins/redeem/p1v2%3Fformat=json"
BUY=1 SETUP='echo 402 > "$R.status"' run "J-Novel Club says not enough coins" "cccnc"
expect "Not enough coins. Coins can be bought on j-novel.club."
expect_no_file "$B1"

BUY=1 SETUP='echo 409 > "$R.status"' run "already owned" "cccnc"
expect "You already own this volume."

BUY=1 SETUP='rm "$R" "$R.status"' run "no answer to the purchase" "cccnc"
expect "may or may not be bought"
expect_no_file "$B1"

BUY=1 run "preorder" "ccnncnc"
expect "Not out yet (out 2099-01-01): this is a preorder."
expect "Preordered."

BUY=1 run "buying turned off on the reader" "ppcnncb"
expect "Buying with coins is off."
grep -q '"buy_with_coins":"off"' "$WORK/fs/app/config.json" || { echo "FAIL [$CASE] not saved off"; fails=$((fails + 1)); }

# Turning it on asks first, with "Keep it off" selected.
buying() {  # buying <on|off>: what config.json holds (it has no value until the first save)
  local now=off; grep -Eq '"buy_with_coins": ?"on"' "$WORK/fs/app/config.json" && now=on
  [ $now = "$1" ] || { echo "FAIL [$CASE] buying is $now"; fails=$((fails + 1)); }
}
run "turning buying on: Confirm alone keeps it off" "ppcnncc"
expect "Anyone holding this reader could then spend your J-Novel Coins."
expect "Buying with coins stays off."
buying off
run "turning buying on: Back keeps it off" "ppcnncb"
expect "Buying with coins stays off."
buying off
run "buying turned on on the reader" "ppcnncnc"
expect "Buying with coins is on."
buying on
again "c"
expect "Buy with coins"
TOUCH=1 run "touch: turning buying on, a tap on Keep it off" "t100,76;t100,224;t240,638;"
expect "Buying with coins stays off."
buying off
TOUCH=1 run "touch: a double tap on the setting keeps buying off" "t100,76;t100,224;t100,224;"
buying off
TOUCH=1 run "touch: buying turned on" "t100,76;t100,224;t240,720;"
expect "Buying with coins is on."
buying on
SETUP='rm "$WORK/fs/app/config.json"' run "buying needs a sign-in first" "ppcnnc"
expect "Sign in to J-Novel Club first."
expect_no_file "app/config.json"

BUY=1 SETUP='rm "$WORK/fs/app/config.json"' run "sign-in on the reader keeps buying off" "cceve@example.com\nsecret\nb"
grep -q '"buy_with_coins":"off"' "$WORK/fs/app/config.json" || { echo "FAIL [$CASE] buy_with_coins missing"; fails=$((fails + 1)); }

# App updates from GitHub releases. REL holds the fake release: installed 2.0.1.
REL="$WORK/net/github.com/meguminnet/J-Novel-Crosspoint-Plugin/releases"
manifest() { echo "{\"title\": \"J-Novel Club\", \"version\": \"$1\", \"app_api\": $2}"; }
release() {  # release <version> [app_api]: publish it, with 2.0.1 installed
  mkdir -p "$REL/latest/download" "$REL/download/v$1"
  manifest 2.0.1 1 > "$WORK/fs/app/manifest.json"
  echo old > "$WORK/fs/app/plugin.js"
  manifest "$1" "${2:-1}" | tee "$REL/latest/download/manifest.json" > "$REL/download/v$1/manifest.json"
  echo new > "$REL/download/v$1/plugin.js"
  cp "$APP" "$REL/download/v$1/app.bin"
}
installed() {  # installed <version>: manifest.json's, and the plugin.js that goes with it
  grep -qF "\"$1\"" "$WORK/fs/app/manifest.json" || { echo "FAIL [$CASE] version $1 not installed"; fails=$((fails + 1)); }
}

SETUP='release 2.0.10' run "update: offered at start and installed" "c"
expect "Checking for app updates"
expect "Version 2.0.10 of this app is out. You have 2.0.1."
expect "[launch app /app/app.bin]"
installed 2.0.10
cmp -s "$APP" "$WORK/fs/app/app.bin" || { echo "FAIL [$CASE] app.bin not saved"; fails=$((fails + 1)); }
grep -q new "$WORK/fs/app/plugin.js" || { echo "FAIL [$CASE] plugin.js not saved"; fails=$((fails + 1)); }
expect_no_file "app/app.new"
expect_no_file "app/latest.json"
again "b"
expect "The app is updated to version 2.0.10"
again "b"
lacks "The app is updated"

SETUP='release 2.1.0' run "update: Later is asked once" "pcb"
expect "To update later: Settings, Check for app updates."
installed 2.0.1
printf '\0\0\0\0' | dd of="$WORK/fs/app/update.dat" conv=notrunc status=none  # due again
again "b"
expect "Checking for app updates"
lacks "of this app is out"
again "ppcnnnncc"
expect "Version 2.1.0 of this app is out."
installed 2.1.0

SETUP='release 2.0.1' run "update: already the latest" "ppcnnnncb"
expect "Check for app updates"
expect "You have 2.0.1"
expect "You have the latest version, 2.0.1"
last_frame | grep -q "You have the latest version" && { echo "FAIL [$CASE] message left in the library"; fails=$((fails + 1)); }
SETUP='release 1.9.9' run "update: never an older version" "b"
lacks "of this app is out"
SETUP='release "2.1.0/../x" 2>/dev/null' run "update: a strange version is refused" "ppcnnnncb"
expect "unexpected answer from GitHub"
SETUP='release 3.0.0 2' run "update: needs newer firmware" "ppcnnnncb"
expect "3.0.0 is out, but may need newer firmware."
installed 2.0.1

SETUP='release 2.1.0; rm "$REL/latest/download/manifest.json"' run "update: GitHub does not answer" "b"
expect "Checking for app updates"
last_frame | grep -q "app updates" && { echo "FAIL [$CASE] a failed check is left on screen"; fails=$((fails + 1)); }
again "b"
lacks "Checking for app updates"
in_days 2 "b"
expect "Checking for app updates"

SETUP='release 2.0.1' run "update: checked once a week" "b"
expect "Checking for app updates"
in_days 6 "b"
lacks "Checking for"
in_days 8 "b"
expect "Checking for app updates"

# update.dat from 2.1.2 has 24 bytes: what it says still holds.
SETUP='release 2.1.0' run "update: update.dat from 2.1.2" "pcb"
truncate -s 24 "$WORK/fs/app/update.dat"
again "b"
lacks "Checking for"
in_days 8 "b"
expect "Checking for app updates"
lacks "of this app is out"

SETUP='release 2.1.0; echo "<html>" > "$REL/download/v2.1.0/app.bin"' run "update: damaged app.bin changes nothing" "cb"
expect "The app was not updated: the download is damaged."
installed 2.0.1
expect_no_file "app/app.bin"
expect_no_file "app/app.new"
grep -q old "$WORK/fs/app/plugin.js" || { echo "FAIL [$CASE] plugin.js replaced"; fails=$((fails + 1)); }

SETUP='release 2.1.0; rm "$REL/download/v2.1.0/manifest.json"' run "update: half an update is offered again" "cb"
expect "The update did not finish."
installed 2.0.1
SETUP= again "ppcnnnnccb"
expect "The update did not finish."
last_frame | grep -q "The update did not finish." || { echo "FAIL [$CASE] unfinished update not shown in the library"; fails=$((fails + 1)); }
manifest 2.1.0 1 > "$REL/download/v2.1.0/manifest.json"
again "ppcnnnncc"
installed 2.1.0

SETUP='release 2.1.0; touch "$REL/download/v2.1.0/app.bin.stall"' run "update: stopped with Back" "cb"
expect "The app was not updated: stopped."
installed 2.0.1

grep -q "^#define APP_API $(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["app_api"])' "$HERE/../../manifest.json")$" \
  "$HERE/../jnc.c" || { echo "FAIL manifest.json app_api differs from APP_API in jnc.c"; fails=$((fails + 1)); }

if [ "$fails" -eq 0 ]; then echo "all app tests passed"; else echo "$fails failure(s)"; exit 1; fi
