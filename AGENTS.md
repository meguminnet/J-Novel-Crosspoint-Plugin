# AGENTS.md: working on the J-Novel Club plugin

Everything a new session (human or agent) needs to pick this repository up.
`README.md` is for readers of the plugin only; keep developer detail here.

## What this is

A CrossPoint e-reader plugin with two parts:

- **`app.bin`**: a dessen app (sandboxed RV32IM program run by the firmware
  from the plugin's SD folder). Source: `app/jnc.c`, freestanding C, no libc,
  built against the dessen SDK. This is the reader-side UI.
- **`plugin.js`**: a card on the reader's web page (CrossPoint web UI,
  `CrossPoint.registerPlugin`). Settings, the full-library page, the
  "buy with coins" switch.
- **`manifest.json`**: title, description, author, `version`, `app_api` (see App updates). The firmware
  lists the plugin from it (there is no `device.json` any more).

Firmware: upstream crosspoint-reader PR 4559 (dessen runtime), merged into
`develop` on 2026-12-25; not in the 2.1.0 release. Firmware without dessen cannot run the plugin; the old
`device.json` list was removed on purpose.

## Repository layout

| Path | What |
|---|---|
| `app/jnc.c` | The whole app (about 2,000 lines; sections marked `// ----`). |
| `app/Makefile` | `make DESSEN=<dessen checkout>` builds `../app.bin`; `make test` runs `test/run.sh`. |
| `app/DESSEN_COMMIT`, `app/FREEINK_SDK_COMMIT` | Pins for the SDK the app is built against and for the desktop runner. Keep in step with the firmware's dessen submodule. |
| `app/test/fixtures.py` | Fake J-Novel Club (files named by URL) plus a fake SD card. Env: `JNC_BOOKS`, `BIG_BOOKS`, `BUY`, `JNC_COINS`. |
| `app/test/run.sh` | App tests: feeds keys/taps to dessen's desktop runner and greps its draw trace. |
| `app/test/shots.py`, `app/test/screenshots.sh` | Realistic library and the script that redraws `docs/screenshots/*.png`. |
| `plugin.js`, `test/*.mjs` | Web card and its tests (`npm test`, Node 22, no dependencies; `test/mock-device.mjs` fakes the reader and J-Novel Club). |
| `.github/` | CI and release workflows; `actions/dessen-setup` installs the toolchain and builds the runner. |
| `docs/screenshots/` | README images, made by `app/test/screenshots.sh`. |

`.gitattributes` keeps `app/`, `test/` and `package.json` out of GitHub's
source archives.

## Building and testing

```sh
pip install platformio
pio pkg install -g -t "espressif/toolchain-riscv32-esp@12.2.0+20230208"
git clone https://github.com/Free-Ink/dessen && git -C dessen checkout $(cat app/DESSEN_COMMIT)
git clone https://github.com/Free-Ink/freeink-sdk && git -C freeink-sdk checkout $(cat app/FREEINK_SDK_COMMIT)
make -C dessen build/dessen FREEINK_SDK=../freeink-sdk     # needs libssl-dev
make -C app DESSEN=$PWD/dessen                              # app.bin
make -C app test DESSEN=$PWD/dessen                         # app tests
npm test                                                    # web card tests
app/test/screenshots.sh $PWD/dessen                         # README screenshots
```

- `app.bin` is not in the repository (`.gitignore`): two pull requests that
  both rebuilt it always conflicted. Don't commit it. To try a branch on a
  reader, use the `jnc-plugin` artifact from CI or build it as above; the
  pinned toolchain gives the same bytes. If merging `main` into an older branch
  reports a conflict on it, run `git rm app.bin`.
- Desktop runner: keys `c` Confirm, `b` Back, `p`/`n` Up/Down, text lines for
  keyboard input, `t<x>,<y>;` tap, `T<x>,<y>;` hold. Env: `DESSEN_BOARD=touch|buttons|both`,
  `DESSEN_SCREEN=480x800`, `DESSEN_HINTS=1` (button bar),
  `DESSEN_SNAPSHOT=x.png` (render the last frame), `DESSEN_FS_ROOT`,
  `DESSEN_NET_ROOT`. A tap inside the app's `dsn_back_button` rect becomes Back.
- Net fixtures are files at `<net>/<host><path>`, with `?` and other
  characters the runner escapes written as `%3F` etc.; `<file>.status` sets the
  HTTP status. The runner ignores the method, so POST fixtures are plain files.
- App memory: 96 KB (`APP_MEM`) including an 8 KB stack. Check
  `riscv32-esp-elf-size app/build/jnc.elf` after adding buffers (about 80 KB
  plus the stack used with app updates).

## CI and releases

- `CI` runs on every branch push and pull request: web card tests; app build
  and app tests. It keeps `app.bin`, `manifest.json` and `plugin.js` as the
  `jnc-plugin` artifact (same `jnc` folder as the release zip). On pull
  requests from this repository, one comment links to the artifact; each new
  build updates it.
- `Release` runs on tags `v*`: the tag must equal `v` + `manifest.json`'s
  version; same checks; uploads `jnc-<version>.zip` (`app.bin`,
  `manifest.json`, `plugin.js`) and the same three files one by one to a
  GitHub release with generated notes. **Publishing a release offers it to
  every reader** (the latest one that is not a draft or pre-release).
- To release: bump `manifest.json` `version`, merge to `main`, then
  `git tag v<version> && git push origin v<version>`.
  Or on GitHub: Releases → Draft a new release → tag `v<version>` ("Create
  new tag on publish", target `main`) → Publish; the workflow adds the files to
  that release.
- Every release's notes name the dessen version. The workflow reads it from
  the pinned checkout (`library.json`) and adds "Needs CrossPoint firmware with
  dessen <major.minor>." Notes written by hand should say it too; if they
  don't, the workflow appends the line.

## Working agreement

- Changes go to a work branch cut from `main`; the owner (GitHub
  `meguminnet`) merges into `main` themself. Don't push to `main`.
- Don't bump `manifest.json`'s version on your own: the owner says when.
- Update `README.md` when behaviour a reader sees changes, and redraw the
  screenshots if a screen in them changed.
- Changing `app/DESSEN_COMMIT` to a new dessen version: also update the version
  in `README.md` (What you need) and here (dessen ABI notes), and say so in the
  next release's notes. Patch notes always name the dessen version.
- Nothing here is verified on hardware unless the owner says so; say what was
  tested (desktop runner, fixtures) and what wasn't (real J-Novel Club answers,
  a real device).
- Plain English, short sentences, for non-native readers, in UI text and docs.

## Decisions (and why)

- **No firmware changes** for this plugin: it must work on upstream
  CrossPoint. Limits that need firmware (download progress, folder creation)
  are documented, not worked around.
- **The optimizer stays an optimizer**: the Matcha-Epub-Optimizer server only
  fetches, validates, shrinks and serves EPUBs. It never lists libraries,
  holds J-Novel Club credentials, or buys anything.
- **Buying spends existing coins only**, never buys coins (card payments go
  through Stripe with 3-D Secure that can't run on the reader, and a lost
  reader could spend money). Buying is off by default. It can be turned on
  from the web card (with a browser `confirm()`) or, since the owner asked for
  it on 2026-12-27, in the app's Settings, after a warning with "Keep it off"
  selected first (`switch_buying()`). Turning it off never asks. Every purchase needs a deliberate second action (see below).
- **Never persist a transient failure**: a failed refresh keeps the old cache
  (two generations, `a`/`b`); a failed library read saves nothing.

## The app (`app/jnc.c`)

### Screens and input

Modes `SERIES` (library by series), `VOLUMES` (a series), `BUY` (volumes not
owned), plus modal loops: `settings()`, `confirm_buy()`, `choose()` (new
purchases, app updates, turning buying on), and
`busy()` full-screen notes before blocking calls.

- List screens: header, a row of outlined action buttons (Settings / Refresh
  library on SERIES; "Buy with coins" on VOLUMES when buying is on), rows,
  then the status (two small lines) at the **bottom** so the list never moves.
- `navBar` = touch reader with no button bar (`has_touch && hint_height == 0`):
  back arrow in every header (registered with `dsn_back_button`), Previous /
  Next page buttons, thin row separators, no selection highlight.
- `settings()`: one large outlined button per setting (label, small second line,
  a switch where the setting can be changed here), the status right below them.
  When the buttons are too low for two lines (800x480 with a button bar), the
  second line goes to the right of the label.
  "Back to the library" is left out when `navBar` shows the back arrow. Its
  messages are cleared on leaving, except an unfinished update (`updateNote`).
- `Choice` helpers draw one or two large buttons (side by side, stacked below
  600 px wide), at least `min_touch` tall; the selected one is black.
- `show_coins()` (Settings, Get more coins): a QR code of
  `https://j-novel.club/user/coins`, for the phone. The code is a fixed table
  (`coinsQr`); the comment above it says how to make a new one. Shown whether
  or not buying is on.
- Buy confirmation: buttons boards start on **Don't buy** (Down, then
  Confirm, buys). Touch: a tap on Buy only selects it; a second tap or a hold
  (`DSN_EV_LONG_PRESS`, touch only; buttons have no hold event) buys.
- Volume rows show the title without the series name (`short_title`), and
  the release date as the second line (`volume_sub`).

### Library cache (on the card, in the plugin folder)

- `lib-<g>NN.dat`: 32 records of 320 bytes per file (`Rec`: id, number,
  flags, purchased, series, title, sub). `<g>` alternates `a`/`b` per read;
  the old generation is deleted after the index is written (1,700 volumes
  need at most 54 files).
- `library.idx`: `JNC1`, u16 volume count, u16 series count, u32 build time,
  generation byte, 3 spare; then the volume order (u16 record numbers, by
  series hash then number), then the series table (u16 first position, u16
  count, sorted A-Z by name). Max 1,700 volumes.
- `Rec.sub` holds `volume.publishing` as `YYYY-MM-DD` (older caches hold
  `volume.shortTitle`; shown only when it differs from the row title).
- New purchases: at start, at most once a week (see Checks at start), `GET /me/library?skip=<cached count>&limit=1`; any
  book means the library grew (works whatever J-Novel Club's order). `later.dat`
  (u32 = the cache's build time) marks known purchases that aren't in the cache:
  written when the check finds some (before asking Later / Update now) and after
  buying on the reader. While it holds, the Refresh button says "New purchases
  to add" and nothing is asked or checked; a successful refresh deletes it.
- Library pages are requested 8 at a time, halved while an answer doesn't fit
  the 24 KB response buffer.

### App updates

- Source: `RELEASES` (GitHub releases of `J-Novel-Crosspoint-Plugin`).
  `check_update()` saves `latest/download/manifest.json` as `latest.json` with
  `dsn_fetch_to_sd` (it follows GitHub's redirects; `dsn_net_request` doesn't)
  and compares `version` with the installed `manifest.json`'s.
- `install_update()` gets the files from `download/v<version>/`: `app.bin` as
  `app.new` first (a trial, deleted: nothing has changed if it fails), then
  `plugin.js`, `app.bin`, and `manifest.json` **last**, so an unfinished update
  is offered again. Then `dsn_open_app()` restarts it. Replacing `app.bin` is
  safe: the firmware runs it from memory, and swaps a file only once its
  download is complete. Apps can't rename or copy files.
- `app_api` in `manifest.json` = `APP_API` in `jnc.c` (tested). Raise both when
  `app.bin` starts to need newer firmware: older apps then won't install it.
  The app can't read the firmware's version.
- A new file in the plugin folder must be added to `install_update()`,
  `release.yml` and `ci.yml`; versions already out won't fetch it.
- `update.dat`: u32 time GitHub was last asked, the version last offered (16
  bytes), "just updated" byte, 3 spare, u32 time J-Novel Club was last asked for
  new purchases (files from 2.1.2 and older end before it: 24 bytes, still read).
- The firmware doesn't check TLS certificates, so neither do updates.

### Checks at start

- The owner wants a fast start: with a cached library and no check due, the app
  doesn't turn Wi-Fi on. New purchases and app updates are each checked at most
  once a week (`check_due`), or when the reader's owner asks (Refresh library,
  Settings). Reading the library counts as a check for purchases.
- A failed check is due again after a day (`check_done` saves a time six days
  back), so being offline costs one wait a day. When the first check finds no
  Wi-Fi, the second one isn't tried.
- With the clock unset, nothing is checked at start.
- Tests: `in_days <days> <keys>` in `run.sh` runs the app with a later clock.

### Other files

`config.json` (flat string map, shared with the web card): `email`,
`password_enc`, `server`, `optimizer_key_enc`, `use_server` (`on`/`off`),
`buy_with_coins` (`on`/`off`). Downloads go through the optimizer only when
`use_server` is `on` and `server` is set; the optimizer password is sent only
to the optimizer (`X-Optimizer-Key`), never to J-Novel Club. The app's
`save_config()` must write every key, or a sign-in on the reader drops one.
Since 2.0.0 there is no migration of settings from the pre-dessen plugin
(`api_base`/`server_key` from 1.x are ignored and dropped on the next save).
`token.json`: `{"id_enc": "<bearer token, encrypted>"}`. `series.json`: temporary, during the
buy list. `library-prefs.json`: web page only.

### Encrypted passwords

- A secret `x` is saved as `x_enc` = lowercase hex of `iv || AES-128-CBC("jnc1:" + value)`,
  PKCS#7 padded, random 16-byte IV. The key is the first 16 bytes of the
  plugin's device ID. Code: "secrets" in `app/jnc.c` and in `plugin.js`; the two
  tests share one sample value, so change both sides together.
- Device ID = SHA-256 of a random secret in the reader's NVS and the plugin's
  folder name: `dsn_device_id` in the app, `deviceId` from
  `GET /api/status?plugin=<name>` on the web page. The web page's uses the name in
  lowercase, the app's the name as it is, so with capitals in the name (or over
  64 bytes) there is no shared key.
- No key: the secret is saved in plain text under its plain name (`x`). A plain value
  wins over `x_enc` and is encrypted at the next start of the app or web page.
- A secret that can't be read (another reader, erased NVS) is kept in the file
  until a new one is typed: the failure may be temporary. The web page
  refuses to save when the reader doesn't answer the ID request, rather than
  saving in plain text.
- This protects a lost or copied card only. Anyone who can reach the web server
  can get both the ID and `config.json`.
- The firmware's own scheme (XOR with the chip's MAC) isn't available to
  plugins: neither apps nor the web page can read the MAC.

### J-Novel Club API (unofficial, `https://labs.j-novel.club/app/v2`)

From jnc-downloader (`jnc_api_tools.py`) and jncep; no official docs.

| Call | Use |
|---|---|
| `POST /auth/login?format=json` `{"login","password","slim":true}` | token in `id`. 401/400 = wrong login. |
| `GET /me/library?include=serie&format=json&skip=&limit=` | library; `books[]` with `volume` (id, title, number, publishing, shortTitle), `serie.title`, `status` (`PREORDER`), `purchased`; `pagination.lastPage`. |
| `GET /me/library/volume/<id>?format=json` | `downloads[]` (`type` EPUB/PDF, `link`, plain GET). With `include=serie`: `serie.slug`. |
| `GET /series/<slug>/aggregate?format=json` | no auth; all volumes (`volumes[].volume`: id, slug, title, number, publishing) with parts. Can be large: saved to the card with `fetch_to_sd`, scanned in 24 KB windows for `"volume":` objects. |
| `GET /volumes/<slug>/price?format=json` | no auth; `coins`. |
| `GET /me?format=json` | `coins` balance. |
| `POST /me/coins/redeem/<volumeId>?format=json` | buy with coins: 204 ok, 402 not enough coins, 409 owned, 410 token expired, 404, 501 not sold for coins now. |

401 and 410 mean an expired token: sign in again once and retry (also for the
redeem POST, which J-Novel Club did not process). Coin prices: most light
novels 799 coins since October 2025 (1 coin = US$0.01).

### dessen ABI notes

- Built against dessen 0.2 (`015fbc0`). `dsn_fetch_to_sd` takes a request
  (`"GET <url>"` plus header lines), not a bare URL; a bare URL is
  `DSN_ERR_INVALID` (-1). `DSN_ERR_CANCELLED` when Back/Home stops it.
- `dsn_net_request` head: `"METHOD url\nHeader: value\n"`; response buffer
  starts with u16 status and u16 header length.
- No progress or folder creation for apps; downloads block the screen.
- The firmware shows no Wi-Fi screen for apps: `dsn_wifi_connect` joins the last
  used saved network silently (20 s limit). `connect_wifi()` runs it before every
  request, so a dropped connection comes back. `download()` draws a "Step n of 3"
  note before each wait. A silent server ends a download after three tries of 60 s.
- Back (or a tap in the `dsn_back_button` rect, or Home) stops `dsn_fetch_to_sd`:
  it returns `DSN_ERR_CANCELLED`, the firmware deletes its `<dest>.part`, and an
  existing `<dest>` is untouched. The reader then also gives the app that Back
  as an event; `wait_event()` drops it (`dropBack`) so the screen stays.
  `dsn_net_request` (library, buying) can't be stopped. Desktop runner: a
  `<fixture>.stall` file makes a download hang until Back.

## Open issues and ideas

- Real-device checks still wanted: an app update from GitHub, buy flow against the real store, the
  series aggregate size, `volume.publishing` in real library answers.
- Download progress needs firmware (`CrosspointServices` passes no progress to
  `downloadToFile`).
- Web card has no screenshot in the README (it renders inside the reader's web
  UI).
