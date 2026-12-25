
# J-Novel Club Crosspoint Plug-In

Download the EPUBs you own on J-Novel Club straight to the reader. If you
turn it on, the reader can also buy volumes with J-Novel Coins you already
have. It never buys coins.

This plugin has relied on https://github.com/Anpanator/jnc-downloader and uses the same license.

## Requirements

CrossPoint firmware that runs dessen apps (small apps loaded from the SD
card). The plugin is an app (`app.bin`) that runs on the reader, plus a card on
the device web page. Firmware without dessen apps can't run it.

## What it does

- **Sign in on the reader.** Type your J-Novel Club email and password with
  the reader's keyboard; the web page is optional.
- **Your whole library, by series.** The app reads your full library once,
  keeps it on the SD card, and lists it by series from A to Z, with each
  series' volumes in order. Later starts show it at once.
- **New purchases found on their own.** Each start checks for new purchases
  and offers to update the list; **Refresh library** does it by hand.
- **Always the EPUB.** The app picks the EPUB download (never a PDF) and
  checks that the file really is an EPUB before keeping it.
- **Books on the card are marked.** Volumes already in `/J-Novel Club/` show
  **On reader**, and Confirm opens them. Preorders are marked too.
- **Optimizer switch on the reader**, and if the optimizer server doesn't
  answer, the download comes straight from J-Novel Club instead of failing.
- **Expired sign-ins are renewed** without any action from you.
- **Buy with coins (optional, off by default).** A series can list the
  volumes you don't own and buy one with your J-Novel Coins, after showing the
  price and your balance and asking you to confirm.

## Set up

Sign in on the reader (**Plugins → J-Novel Club → Settings → Sign
in to J-Novel Club**), or from a browser as below. The optimizer server's URL
and password can only be set from the browser.

1. Open the device web page → **Settings** → the J-Novel Club card.
2. Enter your J-Novel Club email and password.
3. Optional: the URL of your EPUB optimizer server ([Matcha-Epub-Optimizer](https://github.com/meguminnet/Matcha-Epub-Optimizer)) and
   the **Optimizer password** it was started with. Leave the URL blank to
   download straight from J-Novel Club.
   **Use the optimizer server** is off by default, so entering a URL alone
   does not route downloads through it: tick it to use the server. It turns
   the server on or off without clearing its URL and password: untick it to
   download straight from J-Novel Club (for example while the server is
   down), tick it to go back. It takes
   effect right away, on the reader too, without pressing Save.
4. Optional: tick **Buy volumes with coins on the reader** to let the reader
   spend your J-Novel Coins (see "Buying with coins" below). It is off by
   default, asks you to confirm when you tick it, and takes effect right away.
   The reader can turn it off but not on.
5. Tap **Test** (it checks the J-Novel Club sign-in, and the optimizer password
   if you set a server), then **Save**.

## Direct or through the optimizer

| | Blank server URL, or the optimizer switched off | With the optimizer server in use |
|---|---|---|
| Downloads from | J-Novel Club | your server, which fetches from J-Novel Club |
| File | the original EPUB | images shrunk, fonts stripped (server settings) |
| Format check | the EPUB is picked and PDF-only volumes are skipped; the reader app also checks the file is an EPUB | only valid EPUBs are delivered; PDF-only volumes are refused |

## Use

### On the reader

1. Go to **Plugins → J-Novel Club**.
2. The first time, choose **Settings → Sign in to J-Novel Club**
   and type your email and password with the reader's keyboard. They are saved
   to the same `config.json` the web page uses, so you can also sign in from
   the web page as before. The password shows on screen while you type.
3. The first time, the app reads your whole library from J-Novel Club and
   saves it on the card (in the plugin's folder), so later starts show it at
   once. A large library takes a while to read; the screen shows how many
   volumes it has read so far and does not respond until it ends. Up to 1,700
   volumes are kept.
4. Your library is listed by series, A to Z, with the number of volumes in
   each. Press Confirm on a series to see its volumes in order, each with its
   release date (after a **Refresh library**, for lists read by older versions); Back returns to
   the series list. **Settings** and **Refresh library** are the two buttons
   above the list. Press Down on the last row (or swipe up) for the next page,
   Up on the first row (or swipe down) for the previous one. On a touch reader
   without buttons, every screen has a back arrow at the top left, and long
   lists have **Previous page** and **Next page** buttons at the bottom.
5. Each time the app starts it checks J-Novel Club for new purchases (the
   message shows at the bottom of the screen). If there are any, it asks
   whether to read the library again now (**Update now**) or **Later**, since
   a large library takes a while. After **Later**, **Refresh library** says
   "New purchases to add" and later starts don't ask again until the library
   has been read. **Refresh library**
   (it shows when the list was last read) also reads the library by hand,
   for example to update preorders that have since been released.
6. Press Confirm on a volume to download it to `/J-Novel Club/`. The app picks
   the EPUB (never a PDF) and checks that the file really is an EPUB before
   keeping it. Volumes already on the card are marked **On reader**; Confirm
   opens them. Volumes marked **Preorder** can't be downloaded until they are
   released.
7. **Settings** also turns the optimizer server on or off. The
   server's URL and password are still set on the web page. If the optimizer
   doesn't answer, the app downloads straight from J-Novel Club and says so.

### Buying with coins

Only when **Buy volumes with coins on the reader** is ticked on the web page.

1. Open a series. Above its volumes is a **Buy with coins** button.
2. The app asks J-Novel Club for every volume of the series and lists the ones
   not in your library. Volumes not released yet are marked **Preorder**, with
   their release date.
3. Press Confirm on a volume. The app shows its price, your coins, and what
   is left after buying, with two large buttons: **Don't buy** and **Buy for N
   coins**. With buttons, **Don't buy** is selected first, so pressing Confirm
   again buys nothing; to buy, press Down to **Buy for N coins**, then
   Confirm. On a touch screen, tap **Don't buy** to leave; tap **Buy for N
   coins** twice, or hold it, to buy (one tap only selects it).
4. A bought volume downloads right away (a preorder downloads once it is
   out). It appears in the series' list the next time the app starts, or after
   **Refresh library**.

If you don't have enough coins, the app says so and offers no Buy button.
Coins can only be bought on j-novel.club. Spent coins can't be given back from
the reader; J-Novel Club decides on refunds. If the reader loses the
connection while buying, it can't tell whether the purchase went through:
refresh the library before trying again. With buying on, anyone holding the
reader can spend your coins.

While a volume downloads, or the app checks for new purchases, the screen does
not respond and there is no progress bar; the firmware does not offer either to apps yet. If the
`/J-Novel Club/` folder doesn't exist, books are saved at the top of the card
(apps can't create folders yet).

GitHub Actions (`.github/workflows/`) run the web card tests, build `app.bin`,
check that the committed `app.bin` matches the source, and run the app tests on
every push to a branch and every pull request. To publish a release, set the new
version in `manifest.json`, commit `app.bin` rebuilt, then push a tag `v<version>`
(for example `git tag v1.7.0 && git push origin v1.7.0`): the Release workflow
checks the tag against `manifest.json`, runs everything again and attaches
`jnc-<version>.zip` (`app.bin`, `manifest.json`, `plugin.js`) to a GitHub release.
`app/DESSEN_COMMIT` and `app/FREEINK_SDK_COMMIT` pin what the build and tests use.

To build `app.bin` yourself, see `app/Makefile` (it needs a
[dessen](https://github.com/Free-Ink/dessen) checkout matching your firmware
and PlatformIO's RISC-V toolchain); `make test` runs the app against a fake
J-Novel Club in dessen's desktop runner.

### From the browser: your full library

1. On the J-Novel Club card, under **Library**, tap **Load library**.
2. Your volumes are grouped by series. Open a series to see its volumes, in
   order. Volumes already in `/J-Novel Club/` are marked **On the reader**.
3. Search by series or volume name, sort by series name or by most recent
   purchase, or show only volumes that aren't on the reader yet.
4. **Hide this series** tucks away series you don't need; tick **Show hidden
   series** to see them again. This only affects the web page, not the
   reader's list.
5. Tap **Send** on a volume, or tick several (**Select the … not on the
   reader** ticks a whole series' missing volumes) and tap **Send selected**.
   The reader downloads them to `/J-Novel Club/` on the SD card. Keep the page
   open until the status line says they were sent.

## Notes

- If the optimizer server is unreachable, the reader app downloads straight
  from J-Novel Club. Sending from the browser page fails instead; untick
  **Use the optimizer server** to send directly until it's back.
- Through the optimizer, the first download of a volume may take a while
  while the server works; repeats are instant.
- Sign-in only works with an account created directly on J-Novel Club. Accounts
  that log in through Google or Facebook can't use this plugin.
- Preorders and volumes not released yet have nothing to download, so they fail
  with a download error. Through the optimizer, so do volumes J-Novel Club only
  offers in another format (such as PDF), and files that aren't valid EPUBs or
  are unsafe to unpack; nothing is saved.
- If you use an optimizer server, open the web card once after updating the
  plugin: it updates your saved settings for this version. If you see a
  request for the optimizer password, add it and Save.
- Using a server needs [Matcha-Epub-Optimizer](https://github.com/meguminnet/Matcha-Epub-Optimizer) from the same release or later: older
  servers don't answer the request the plugin now makes.
- Files sent from the browser replace characters the SD card can't store
  (`:` becomes ` -`). The reader's own downloads may name the same volume
  slightly differently; the page still recognizes either as **On the reader**.
- The page's choices (hidden series, sort) are kept in
  `library-prefs.json` in the plugin's folder.
- Your credentials and the optimizer password are stored in plain text on the
  SD card, so keep the card somewhere safe.
- Buying uses J-Novel Club's undocumented API (the same calls as
  jnc-downloader). If J-Novel Club changes it, buying may stop working until
  the plugin is updated; downloads of owned volumes are not affected.

## Clear

Tap **Clear** on the web card, or delete `config.json` from the plugin's folder.
