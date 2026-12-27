# J-Novel Club for CrossPoint

Read your J-Novel Club library on your CrossPoint e-reader. Browse it by
series, download the EPUBs you own, and, if you turn it on, buy new volumes
with the J-Novel Coins you already have.

<p>
<img src="docs/screenshots/library-touch.png" width="240" alt="Your library, by series">
<img src="docs/screenshots/series-touch.png" width="240" alt="A series' volumes with release dates">
<img src="docs/screenshots/buy-confirm-touch.png" width="240" alt="Buying a volume with coins">
</p>

## What you need

- A CrossPoint e-reader with firmware that runs **dessen apps** (small apps
  loaded from the SD card). Older firmware can't run this plugin.
- The app is made for **dessen 0.2**. Dessen is still changing, so firmware
  with another dessen version may not run it. The notes of each new release say which version it needs.
- A J-Novel Club account with an email and password. Accounts that sign in
  with Google or Facebook can't be used.
- Wi-Fi saved on the reader (Settings → Wi-Fi).

## Install

Install it from the reader's plugin list, or by hand: download
`jnc-<version>.zip` from the [Releases](../../releases) page and copy the three
files in it (`app.bin`, `manifest.json`, `plugin.js`) into the plugin's folder
on the SD card.

## Updates

Once a week, when it starts, the app asks GitHub whether a newer version is
out. If there is one, choose **Update now** or **Later**:

<img src="docs/screenshots/app-update-touch.png" width="240" alt="App update: Later or Update now">

The app downloads the new version and restarts by itself. Your sign-in,
settings and library are kept. Keep the reader on until it's done.

- The app offers each version once. To update later, or to check yourself,
  open **Settings → Check for app updates**.
- Version 2.0.1 and older can't update themselves: copy the new files over the
  old ones on the card one last time.

## Sign in

On the reader, open **Plugins → J-Novel Club → Settings → Sign in to J-Novel
Club** and type your email and password. Or sign in from a browser: open the
reader's web page → **Settings** → the J-Novel Club card, fill in your email
and password, tap **Test**, then **Save**.

## Your library

The first time, the app reads your whole library from J-Novel Club and keeps
it on the SD card, so later starts are instant. A large library takes a while
to read: the screen shows how many volumes it has read so far, and the reader
doesn't respond until it's done. Up to 1,700 volumes are kept.

<p>
<img src="docs/screenshots/library-buttons.png" width="240" alt="The library on a reader with buttons">
<img src="docs/screenshots/series-touch.png" width="240" alt="A series">
</p>

- Your series are listed **A to Z**, with how many volumes each has. Open one
  to see its volumes in order, with the date each came out (or comes out).
- **Settings** and **Refresh library** are the two buttons at the top.
  Refresh shows when the library was last read.
- In Settings, sign in again, turn the optimizer server or buying with
  coins on or off, get a QR code to buy more coins, or check for app updates. The whole box is the button:

  <img src="docs/screenshots/settings-touch.png" width="240" alt="Settings (touch)">
  <img src="docs/screenshots/settings-buttons.png" width="240" alt="Settings (buttons)">

- Open a volume to download it to the `/J-Novel Club/` folder. Volumes already
  there are marked **On reader** and open straight away. **Preorder** volumes
  can be downloaded once they're out.
- The app connects to Wi-Fi by itself when you open a volume. The Downloading
  screen names the step it is on: connecting to Wi-Fi, asking for the download
  link, saving the book to the card. When it's done you're back on the list,
  which says **Saved to /J-Novel Club**; if it fails, the list says why.
- To stop a download while the book is being saved, press **Back** (or tap the back arrow on a touch screen
  without buttons). Nothing is saved, and a copy already on the card stays as
  it was. Open the volume again to start over.
- **With buttons:** Up and Down move, Confirm opens, Back goes back. Going
  past the last row turns the page.
- **On a touch screen without buttons:** tap to open, use the **back arrow**
  at the top left, and **Previous page** / **Next page** at the bottom (or
  swipe up and down).

### New purchases

Once a week, when it starts, the app checks J-Novel Club for volumes you've
bought since the library was last read (the message shows at the bottom of the
screen; please wait for it). On other days it opens straight away, without
Wi-Fi. If there are new ones, it asks before reading the library again,
because that can take a while:

<img src="docs/screenshots/new-purchases-buttons.png" width="240" alt="New purchases: Later or Update now">

Choose **Update now**, or **Later**: the Refresh library button then says
"New purchases to add", and the app won't ask again until you refresh.

- Bought something and don't want to wait? Choose **Refresh library**.
- If a weekly check fails (no Wi-Fi, for example), the app tries again the next
  day. If the reader's clock isn't set, it doesn't check by itself.

## Buying with coins

This is **off** until you turn it on, in one of two places:

- **On the reader:** open **Settings → Buying with coins**. A warning comes
  first; choose **Turn on**, or **Keep it off**.
- **On the reader's web page:** tick **Buy volumes with coins on the reader**
  on the J-Novel Club card (it asks you to confirm).

You can turn it off again in either place.

<img src="docs/screenshots/buying-on-touch.png" width="240" alt="The warning before buying is turned on">

<p>
<img src="docs/screenshots/buy-list-touch.png" width="240" alt="Volumes you don't own">
<img src="docs/screenshots/buy-confirm-touch.png" width="240" alt="Price and your coins (touch)">
<img src="docs/screenshots/buy-confirm-buttons.png" width="240" alt="Price and your coins (buttons)">
</p>

1. Open a series and choose **Buy with coins**. You see the volumes of the
   series you don't own yet, with their release dates.
2. Pick a volume. The app shows its price, your coins, and what you'd have
   left.
3. To buy: **with buttons**, press Down to **Buy for N coins**, then Confirm
   (**Don't buy** is selected first, so a stray Confirm buys nothing). **On a
   touch screen**, tap **Buy for N coins** twice, or hold it. Tap **Don't
   buy** to leave.
4. The volume downloads right away (a preorder once it's out), and shows up
   in the series after a Refresh library.

Good to know:

- Coins can only be bought on j-novel.club; the app never buys coins. To top
  up, open **Settings → Get more coins** and scan the QR code with your phone.
  It opens [j-novel.club/user/coins](https://j-novel.club/user/coins), where you
  may need to sign in. The new coins show the next time you open a volume to
  buy.

  <img src="docs/screenshots/get-coins-touch.png" width="240" alt="QR code to buy coins on your phone">

- Spent coins can't be given back from the reader; refunds are up to J-Novel
  Club.
- If the connection drops while buying, the app can't tell whether the
  purchase went through: refresh the library before trying again.
- While buying is on, anyone holding your reader can spend your coins.

## The web page

The J-Novel Club card on the reader's web page (**Settings**) has:

- **Email and password**, with **Test**, **Save** and **Clear**.
- **Optimizer server** (optional): the URL and password of a
  [Matcha-Epub-Optimizer](https://github.com/meguminnet/Matcha-Epub-Optimizer)
  server, which makes EPUBs smaller (images shrunk, fonts removed) before they
  reach the reader. **Use the optimizer server** turns it on and off without
  forgetting the URL and password; it can also be switched on the reader, in
  Settings. If the server doesn't answer, the reader downloads straight from
  J-Novel Club instead.
- **Buy volumes with coins on the reader**, off by default. It can also be
  switched on the reader, in Settings.
- **Library**: tap **Load library** to see your whole library by series, search
  it, sort it, hide series you don't need, and send several volumes to the
  reader at once (**Send selected**). Keep the page open until it says they
  were sent.

## Files in the plugin's folder

| File | What it is |
|---|---|
| `app.bin`, `manifest.json`, `plugin.js` | The plugin itself. |
| `config.json` | Your sign-in and settings. Delete it (or tap **Clear**) to sign out. |
| `token.json` | Your sign-in session; made again when needed. |
| `library.idx`, `lib-…dat` | Your library, saved on the card. Delete them to read it again from scratch. |
| `update.dat` | When the app last checked for updates and new purchases, and which version it offered. |
| `later.dat` | Remembers that there are new purchases to add. |
| `library-prefs.json` | The web page's hidden series and sort order. |

Anything else (such as a `device.json` from older versions) can be deleted.
Your password, the optimizer password and your sign-in session are saved
encrypted, with a key kept in the reader's own memory, so a lost or copied card
doesn't give them away. Your email address stays readable. Good to know:

- Passwords saved by an older version are encrypted the first time you open the
  app or the web page.
- You need to type the passwords again when you move the card to another
  reader, erase the reader's whole memory, rename the plugin's folder, or go
  back to an older version of the plugin.
- Keep the plugin's folder name in lowercase letters (such as `jnc`). With
  capital letters in it, the passwords are stored in plain text.
- While the reader's web page is on, others on the same Wi-Fi network can open
  it and see the passwords there, so only use it on a network you trust.

## Troubleshooting

- **"No connection"**: check the reader's Wi-Fi, and that J-Novel Club (or your
  optimizer server) is reachable.
- **The reader doesn't respond for a while**: it's downloading, buying or
  reading your library. The firmware can't show progress for apps yet. A
  download can be stopped with Back; reading the library and buying can't, so
  wait for them to finish.
- **A download seems stuck**: the last step has no progress to show, and large
  books take longer. If the server stops answering, the download ends by itself
  after a few minutes and the list says so.
- **A volume won't download**: it may be a preorder that isn't out yet, or
  only available as a PDF.
- **The app won't open after an update**: the reader probably lost power while
  updating. Copy the three files from the [Releases](../../releases) page to
  the card again; the rest of the folder can stay.
- **Books land at the top of the card**: create a `J-Novel Club` folder on the
  card; the app can't create folders itself.
- **Buying stopped working**: buying uses J-Novel Club's unofficial API. If
  they change it, the plugin needs an update; downloading what you own isn't
  affected.

## Credits

Built on what [jnc-downloader](https://github.com/Anpanator/jnc-downloader)
learned about J-Novel Club's API, and shares its license. Developers: see
[AGENTS.md](AGENTS.md).
