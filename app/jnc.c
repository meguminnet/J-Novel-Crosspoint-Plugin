// J-Novel Club for CrossPoint, as a dessen app (app.bin).
//
// Settings live in config.json, written by the web card (plugin.js) or by this
// app's own sign-in. The J-Novel Club token is kept in token.json. Passwords
// and the token are encrypted with a key only this reader has (see "secrets").
//
// No libc: everything below is freestanding C on top of the dsn_* calls.
#include "dessen.h"

#define JNC_BASE "https://labs.j-novel.club"
#define DEST_DIR "/J-Novel Club"

#define RESP_CAP 24576  // one HTTP response body (library page or volume)
#define MAX_ROWS 10     // volumes per page, before the screen limits it
#define LOCKED "The saved password can't be read on this reader. Sign in again in Settings."
#define CHECKING "Checking for new purchases\xE2\x80\xA6 Please wait."

// ---------------------------------------------------------------- strings

static int slen(const char *s) {
  int n = 0;
  while (s[n]) n++;
  return n;
}

static int seq(const char *a, const char *b) {
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int seqi_n(const char *a, int n, const char *b) {
  for (int i = 0; i < n; i++)
    if (!b[i] || lower((unsigned char)a[i]) != lower((unsigned char)b[i])) return 0;
  return b[n] == 0;
}

// Copies at most cap-1 bytes without cutting a UTF-8 sequence.
static void scopy(char *dst, int cap, const char *src, int n) {
  if (n > cap - 1) {
    n = cap - 1;
    while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
  }
  for (int i = 0; i < n; i++) dst[i] = src[i];
  dst[n] = 0;
}

typedef struct {
  char *p;
  int n, cap, overflow;
} Sb;

static void sb_init(Sb *b, char *p, int cap) {
  b->p = p, b->n = 0, b->cap = cap, b->overflow = 0;
  p[0] = 0;
}

static void sb_addn(Sb *b, const char *s, int n) {
  if (b->n + n >= b->cap) {
    b->overflow = 1;
    return;
  }
  for (int i = 0; i < n; i++) b->p[b->n++] = s[i];
  b->p[b->n] = 0;
}

static void sb_add(Sb *b, const char *s) { sb_addn(b, s, slen(s)); }

static void sb_int(Sb *b, int v) {
  char t[12];
  int n = 0;
  if (v < 0) sb_addn(b, "-", 1), v = -v;
  do t[n++] = (char)('0' + v % 10), v /= 10;
  while (v);
  while (n) sb_addn(b, &t[--n], 1);
}

// JSON string body (no quotes): escapes quotes, backslashes and control bytes.
static void sb_json(Sb *b, const char *s) {
  static const char hex[] = "0123456789abcdef";
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      char e[2] = {'\\', (char)c};
      sb_addn(b, e, 2);
    } else if (c < 0x20) {
      char e[6] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};
      sb_addn(b, e, 6);
    } else {
      sb_addn(b, (const char *)&c, 1);
    }
  }
}

// ---------------------------------------------------------------- JSON
// A cursor over a JSON text that never copies it: find values by key or
// index, skip the rest. Enough for J-Novel Club's responses and config.json.

static int jws(const char *s, int n, int i) {
  while (i < n && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++;
  return i;
}

// Index just past the value at i, or -1 on malformed input.
static int jskip(const char *s, int n, int i) {
  i = jws(s, n, i);
  if (i >= n) return -1;
  if (s[i] == '"') {
    for (i++; i < n; i++) {
      if (s[i] == '\\') i++;
      else if (s[i] == '"') return i + 1;
    }
    return -1;
  }
  if (s[i] == '{' || s[i] == '[') {
    int depth = 0;
    for (; i < n; i++) {
      char c = s[i];
      if (c == '"') {
        i = jskip(s, n, i);
        if (i < 0) return -1;
        i--;
      } else if (c == '{' || c == '[') {
        depth++;
      } else if (c == '}' || c == ']') {
        if (--depth == 0) return i + 1;
      }
    }
    return -1;
  }
  while (i < n && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n' && s[i] != '\r' &&
         s[i] != '\t')
    i++;
  return i;
}

// Value of `key` in the object at i, or -1.
static int jkey(const char *s, int n, int i, const char *key, int keyLen) {
  i = jws(s, n, i);
  if (i >= n || s[i] != '{') return -1;
  i = jws(s, n, i + 1);
  while (i < n && s[i] == '"') {
    int k = i + 1, e = jskip(s, n, i);
    if (e < 0) return -1;
    int klen = e - 1 - k;
    i = jws(s, n, e);
    if (i >= n || s[i] != ':') return -1;
    int v = jws(s, n, i + 1);
    if (klen == keyLen) {
      int same = 1;
      for (int j = 0; j < klen; j++)
        if (s[k + j] != key[j]) same = 0;
      if (same) return v;
    }
    i = jskip(s, n, v);
    if (i < 0) return -1;
    i = jws(s, n, i);
    if (i < n && s[i] == ',') i = jws(s, n, i + 1);
  }
  return -1;
}

// Element `idx` of the array at i, or -1.
static int jidx(const char *s, int n, int i, int idx) {
  i = jws(s, n, i);
  if (i >= n || s[i] != '[') return -1;
  i = jws(s, n, i + 1);
  for (int k = 0; i < n && s[i] != ']'; k++) {
    if (k == idx) return i;
    i = jskip(s, n, i);
    if (i < 0) return -1;
    i = jws(s, n, i);
    if (i < n && s[i] == ',') i = jws(s, n, i + 1);
  }
  return -1;
}

// Dotted path such as "volume.title" or "downloads.0.link".
static int jpath(const char *s, int n, int i, const char *path) {
  while (i >= 0 && *path) {
    int len = 0;
    while (path[len] && path[len] != '.') len++;
    int num = len > 0, v = 0;
    for (int j = 0; j < len; j++) {
      if (path[j] < '0' || path[j] > '9') num = 0;
      v = v * 10 + (path[j] - '0');
    }
    i = num && jws(s, n, i) < n && s[jws(s, n, i)] == '[' ? jidx(s, n, i, v) : jkey(s, n, i, path, len);
    path += len;
    if (*path == '.') path++;
  }
  return i;
}

static int hexv(int c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int put_utf8(char *o, int cap, int n, unsigned cp) {
  char t[4];
  int k;
  if (cp < 0x80) t[0] = (char)cp, k = 1;
  else if (cp < 0x800) t[0] = (char)(0xC0 | cp >> 6), t[1] = (char)(0x80 | (cp & 63)), k = 2;
  else if (cp < 0x10000)
    t[0] = (char)(0xE0 | cp >> 12), t[1] = (char)(0x80 | (cp >> 6 & 63)), t[2] = (char)(0x80 | (cp & 63)), k = 3;
  else
    t[0] = (char)(0xF0 | cp >> 18), t[1] = (char)(0x80 | (cp >> 12 & 63)), t[2] = (char)(0x80 | (cp >> 6 & 63)),
    t[3] = (char)(0x80 | (cp & 63)), k = 4;
  if (n + k >= cap) return n;
  for (int j = 0; j < k; j++) o[n++] = t[j];
  return n;
}

// Decodes the string at i into out. Returns its length, or -1 if not a string.
static int jstr(const char *s, int n, int i, char *out, int cap) {
  int o = 0;
  out[0] = 0;
  if (i < 0) return -1;
  i = jws(s, n, i);
  if (i >= n || s[i] != '"') return -1;
  for (i++; i < n && s[i] != '"'; i++) {
    char c = s[i];
    if (c != '\\') {
      if (o + 1 < cap) out[o++] = c;
      continue;
    }
    if (++i >= n) break;
    c = s[i];
    if (c == 'u' && i + 4 < n) {
      unsigned cp = 0;
      for (int j = 1; j <= 4; j++) cp = cp << 4 | (unsigned)(hexv(s[i + j]) & 15);
      i += 4;
      if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < n && s[i + 1] == '\\' && s[i + 2] == 'u') {
        unsigned lo = 0;
        for (int j = 3; j <= 6; j++) lo = lo << 4 | (unsigned)(hexv(s[i + j]) & 15);
        if (lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00), i += 6;
      }
      o = put_utf8(out, cap, o, cp);
    } else {
      char d = c == 'n' ? ' ' : c == 't' ? ' ' : c == 'r' ? ' ' : c == 'b' || c == 'f' ? ' ' : c;
      if (o + 1 < cap) out[o++] = d;
    }
  }
  // Never end on half a UTF-8 sequence when cut short.
  if (o >= cap - 1) {
    while (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--;
    if (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0xC0) o--;
  }
  out[o] = 0;
  return o;
}

static int jbool(const char *s, int n, int i) {
  if (i < 0) return -1;
  i = jws(s, n, i);
  if (i + 4 <= n && s[i] == 't') return 1;
  if (i + 5 <= n && s[i] == 'f') return 0;
  return -1;
}

// ---------------------------------------------------------------- state

typedef struct {
  char email[128], password[128];
  char server[160], optimizer_key[96], use_server[4];
  char buy_with_coins[4];  // "on": volumes may be bought with coins
} Config;

typedef struct {
  char id[40];
  char title[160];
  char sub[96];
  char status[16];
  uint8_t onReader;
} Row;

static Config cfg;
static char token[128];
static char appDir[96];
static char destDir[32] = DEST_DIR;
static int haveDestDir;
static int wifiReady;  // the last connect_wifi() worked

static unsigned char resp[RESP_CAP];
static const char *body;  // into resp, after the status and headers
static int bodyLen;

// Screen state. The series list has two action rows above the series; a
// series' volume list has one ("Buy") when buying is on; the list of volumes
// to buy has none. `sel` counts the action rows first.
enum { SERIES, VOLUMES, BUY };
static int mode = SERIES, curSeries, seriesSkip, seriesSel, volSkip, volSel;
static Row rows[MAX_ROWS];
static int rowCount, skip, limit, total, sel;
static char status[200];

static int W, H, gutter, hintH, titleLh, bodyLh, smallLh, minTouch, hasTouch;
// A touch reader with no button hints gets an on-screen back arrow and page
// buttons instead.
static int navBar;

static void set_status(const char *a, const char *b) {
  Sb s;
  sb_init(&s, status, sizeof status);
  sb_add(&s, a);
  if (b) sb_add(&s, b);
}

static int viaServer(void) { return seq(cfg.use_server, "on") && cfg.server[0]; }
static int buyOn(void) { return seq(cfg.buy_with_coins, "on"); }

// ---------------------------------------------------------------- files

static void app_path(char *out, int cap, const char *leaf) {
  Sb s;
  sb_init(&s, out, cap);
  sb_add(&s, appDir);
  sb_add(&s, "/");
  sb_add(&s, leaf);
}

// ---------------------------------------------------------------- secrets
// A secret is saved as hex(iv || AES-128-CBC(SECRET_MARK + value)), PKCS#7
// padded. The key is the first 16 bytes of the plugin's device ID, which the
// firmware derives from a random number in the reader's own memory; plugin.js
// asks for the same ID, so both sides read each other's files.

#define SECRET_MARK "jnc1:"  // tells a value decrypted with another key apart
#define SECRET_MAX 144       // mark + value + padding, whole blocks
#define SEALED_CAP (2 * (16 + SECRET_MAX) + 1)

static unsigned char secretKey[16];
static int haveKey;
// Encrypted values that could not be read: written back as they are, so one
// failed read never loses them.
static char keptPassword[SEALED_CAP], keptOptimizerKey[SEALED_CAP];
static int loginLocked;  // the saved password could not be read

static void load_key(void) {
  char id[80];
  const char *name = appDir;
  for (const char *p = appDir; *p; p++)
    if (*p == '/') name = p + 1;
  // The web page's ID is made from the folder name in lowercase, this one from
  // the name as it is; and only the app gets one for names over 64 bytes.
  if (slen(name) > 64) return;
  for (const char *p = name; *p; p++)
    if (*p >= 'A' && *p <= 'Z') return;
  if (dsn_device_id(id, sizeof id) < 32) return;
  for (int i = 0; i < 16; i++) secretKey[i] = (unsigned char)(hexv(id[2 * i]) << 4 | hexv(id[2 * i + 1]));
  haveKey = 1;
}

// Encrypts value into out (SEALED_CAP bytes). 0 when it can't.
static int seal(const char *value, char *out) {
  static const char hex[] = "0123456789abcdef";
  unsigned char keyiv[32], data[16 + SECRET_MAX];
  char plain[SECRET_MAX];
  Sb s;
  if (!haveKey) return 0;
  sb_init(&s, plain, sizeof plain);
  sb_add(&s, SECRET_MARK);
  sb_add(&s, value);
  if (s.overflow || dsn_random_bytes(data, 16) < 0) return 0;
  for (int i = 0; i < 16; i++) keyiv[i] = secretKey[i], keyiv[16 + i] = data[i];
  int n = dsn_aes_cbc(DSN_AES_ENCRYPT, keyiv, sizeof keyiv, plain, s.n, data + 16, SECRET_MAX);
  if (n <= 0) return 0;
  n += 16;
  for (int i = 0; i < n; i++) out[2 * i] = hex[data[i] >> 4], out[2 * i + 1] = hex[data[i] & 15];
  out[2 * n] = 0;
  return 1;
}

// Decrypts what seal() or plugin.js wrote. 0, with out empty, when it can't.
static int unseal(const char *sealed, char *out, int cap) {
  unsigned char keyiv[32], data[SECRET_MAX];
  char plain[SECRET_MAX + 1];
  int n = slen(sealed) / 2 - 16, mark = slen(SECRET_MARK);
  out[0] = 0;
  if (!haveKey || n <= 0 || n > SECRET_MAX || n % 16 || slen(sealed) % 2) return 0;
  for (int i = 0; i < n + 16; i++) {
    int hi = hexv(sealed[2 * i]), lo = hexv(sealed[2 * i + 1]);
    if (hi < 0 || lo < 0) return 0;
    if (i < 16) keyiv[i] = secretKey[i], keyiv[16 + i] = (unsigned char)(hi << 4 | lo);
    else data[i - 16] = (unsigned char)(hi << 4 | lo);
  }
  n = dsn_aes_cbc(DSN_AES_DECRYPT, keyiv, sizeof keyiv, data, n, plain, SECRET_MAX);
  if (n < mark || n - mark >= cap) return 0;
  for (int i = 0; i < mark; i++)
    if (plain[i] != SECRET_MARK[i]) return 0;
  scopy(out, cap, plain + mark, n - mark);
  return 1;
}

// ---------------------------------------------------------------- settings files

#define CFG_FIELD(name) {#name, cfg.name, sizeof cfg.name}

// Reads the secret `key` of the JSON at s: its encrypted "<key>_enc", or a plain
// value from an older version. Returns 1 for a plain value that can be
// encrypted now, -1 for an encrypted one that can't be read.
static int read_secret(const char *s, int n, const char *key, char *out, int cap, char *kept) {
  char name[32];
  Sb b;
  sb_init(&b, name, sizeof name);
  sb_add(&b, key);
  sb_add(&b, "_enc");
  kept[0] = 0;
  if (jstr(s, n, jkey(s, n, 0, key, slen(key)), out, cap) > 0) return haveKey;
  if (jstr(s, n, jkey(s, n, 0, name, b.n), kept, SEALED_CAP) <= 0) return 0;
  return unseal(kept, out, cap) ? 0 : -1;
}

// Adds "key_enc":"..." for a secret, or "key":"..." when this reader has no key.
// An empty value keeps the encrypted one that could not be read, if any.
static void add_secret(Sb *b, const char *key, const char *value, const char *kept) {
  char sealed[SEALED_CAP];
  int enc = value[0] ? seal(value, sealed) : kept[0] != 0;
  sb_add(b, "\"");
  sb_add(b, key);
  sb_add(b, enc ? "_enc\":\"" : "\":\"");
  sb_json(b, !enc ? value : value[0] ? sealed : kept);
  sb_add(b, "\"");
}

// Returns 1 when the file holds a plain password that can be encrypted now.
static int load_config(void) {
  struct {
    const char *key;
    char *dst;
    int cap;
  } fields[] = {CFG_FIELD(email), CFG_FIELD(server), CFG_FIELD(use_server), CFG_FIELD(buy_with_coins)};
  char path[128];
  app_path(path, sizeof path, "config.json");
  int n = dsn_fs_read(path, slen(path), resp, RESP_CAP);
  const char *s = (const char *)resp;
  for (unsigned f = 0; f < sizeof fields / sizeof fields[0]; f++) {
    fields[f].dst[0] = 0;
    if (n > 0) jstr(s, n, jkey(s, n, 0, fields[f].key, slen(fields[f].key)), fields[f].dst, fields[f].cap);
  }
  int pass = read_secret(s, n, "password", cfg.password, sizeof cfg.password, keptPassword);
  int key = read_secret(s, n, "optimizer_key", cfg.optimizer_key, sizeof cfg.optimizer_key, keptOptimizerKey);
  loginLocked = pass < 0;
  return pass > 0 || key > 0;
}

static int save_config(void) {
  char path[128];
  Sb s;
  sb_init(&s, (char *)resp, RESP_CAP);
  sb_add(&s, "{\"email\":\"");
  sb_json(&s, cfg.email);
  sb_add(&s, "\",");
  add_secret(&s, "password", cfg.password, keptPassword);
  sb_add(&s, ",\"server\":\"");
  sb_json(&s, cfg.server);
  sb_add(&s, "\",");
  add_secret(&s, "optimizer_key", cfg.optimizer_key, keptOptimizerKey);
  sb_add(&s, ",\"use_server\":\"");
  sb_add(&s, viaServer() ? "on" : "off");
  sb_add(&s, "\",\"buy_with_coins\":\"");
  sb_add(&s, buyOn() ? "on" : "off");
  sb_add(&s, "\"}");
  app_path(path, sizeof path, "config.json");
  return dsn_fs_write(path, slen(path), resp, s.n);
}

static void save_token(void) {
  char path[128], buf[SEALED_CAP + 32];
  Sb s;
  app_path(path, sizeof path, "token.json");
  if (!token[0]) {
    dsn_fs_delete(path, slen(path));
    return;
  }
  sb_init(&s, buf, sizeof buf);
  sb_add(&s, "{");
  add_secret(&s, "id", token, "");
  sb_add(&s, "}");
  dsn_fs_write(path, slen(path), buf, s.n);
}

static void load_token(void) {
  char path[128], kept[SEALED_CAP];
  app_path(path, sizeof path, "token.json");
  int n = dsn_fs_read(path, slen(path), resp, RESP_CAP);
  // A token that can't be read is asked for again.
  if (read_secret((const char *)resp, n, "id", token, sizeof token, kept) > 0) save_token();
}

// ---------------------------------------------------------------- drawing

static void hints(const char *back, const char *confirm) {
  char buf[96];
  Sb s;
  sb_init(&s, buf, sizeof buf);
  sb_add(&s, back);
  sb_add(&s, "\n");
  sb_add(&s, confirm);
  sb_add(&s, "\nUp\nDown");
  dsn_button_hints(buf, s.n);
}

static void text(int x, int y, int w, int lh, const char *s, int font, int align, int lines, int flags) {
  dsn_text_box(x, y, w, lh * lines, s, slen(s), font, align, lines, flags);
}

static int header(const char *title, const char *right) {
  dsn_clear();
  int y = 16, tx = gutter;
  if (navBar) {
    // Back arrow; the reader turns a tap on it into Back, also during a download.
    int s = titleLh < minTouch ? minTouch : titleLh, cx = gutter + 6, cy = y + titleLh / 2, a = titleLh / 3;
    dsn_line(cx + a, cy - a, cx, cy, 3, DSN_BLACK);
    dsn_line(cx, cy, cx + a, cy + a, 3, DSN_BLACK);
    dsn_back_button(gutter - 12, cy - s / 2, s + 8, s);
    tx = gutter + s;
  }
  int rw = right ? (int)(dsn_measure_text(right, slen(right), DSN_FONT_SMALL, 0) >> 16) : 0;
  text(tx, y, W - tx - gutter - rw - 8, titleLh, title, DSN_FONT_TITLE, DSN_ALIGN_LEFT, 1, 0);
  if (right) text(W - gutter - rw, y, rw, titleLh, right, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 1, 0);
  y += titleLh + 6;
  dsn_line(gutter, y, W - gutter, y, 1, DSN_LIGHT_GRAY);
  y += 8;
  if (status[0]) {
    text(gutter, y, W - 2 * gutter, smallLh, status, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 2, 0);
    y += 2 * smallLh + 4;
  }
  return y;
}

// The reader also hands the app the Back that stopped a download; it must not
// leave the screen too.
static int dropBack;

static int wait_event(void) {
  for (;;) {
    int e = dsn_wait_event();
    if (dropBack && DSN_EV_TYPE(e) == DSN_EV_BACK) {
      dropBack = 0;
      continue;
    }
    dropBack = 0;
    return e;
  }
}

// A full-screen message, drawn before a call that blocks the screen. `back`
// labels the Back button when it stops the call (only downloads can be stopped).
static void busy_back(const char *title, const char *line1, const char *line2, const char *back) {
  char saved = status[0];
  status[0] = 0;
  int y = header(title, 0) + 24;
  status[0] = saved;
  text(gutter, y, W - 2 * gutter, bodyLh, line1, DSN_FONT_BODY, DSN_ALIGN_LEFT, 4, 0);
  if (line2) text(gutter, y + 4 * bodyLh + 12, W - 2 * gutter, smallLh, line2, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 3, 0);
  hints(back, "");
  dsn_refresh();
}

static void busy(const char *title, const char *line1, const char *line2) { busy_back(title, line1, line2, ""); }

static int rowHeight(void) { return bodyLh + smallLh + 16; }
static int actionHeight(void) { return bodyLh + 16; }
static int actions(void) { return mode == SERIES ? 2 : mode == VOLUMES && buyOn() ? 1 : 0; }

// Cache state, read from library.idx (see the cache section).
static int volCount, seriesCount, cacheLoaded;
static int libraryStale;  // new purchases known, not read yet
static uint32_t builtAt;

// An action button's label and its smaller second line ("" for none).
static void action_label(int i, const char **label, char *sub, int cap) {
  Sb s;
  sb_init(&s, sub, cap);
  if (mode == VOLUMES) {
    *label = "Buy with coins";
    sb_add(&s, "Volumes you don't own");
    return;
  }
  if (i == 0) {
    *label = "Settings";
    sb_add(&s, "Account, optimizer");
    return;
  }
  *label = cacheLoaded ? "Refresh library" : "Read your library";
  uint32_t now = dsn_time();
  if (libraryStale) {
    sb_add(&s, "New purchases to add");
  } else if (cacheLoaded && builtAt && now >= builtAt) {
    uint32_t days = (now - builtAt) / 86400;
    sb_add(&s, "Updated ");
    if (days == 0) sb_add(&s, "today");
    else if (days == 1) sb_add(&s, "yesterday");
    else sb_int(&s, (int)days), sb_add(&s, " days ago");
  }
}

// The action buttons sit in one row above the list.
static int actionRowHeight(void) {
  int h = bodyLh + smallLh + 20;
  return h < minTouch ? minTouch : h;
}
#define ACTION_GAP 12

static char seriesName[96];
static int itemTop[MAX_ROWS + 3];  // y of each item as last drawn, for taps

static int pagerHeight(void) { return navBar ? (actionHeight() + 8 < minTouch ? minTouch : actionHeight() + 8) : 0; }
static int pagerTop;  // y of the page buttons as last drawn, 0 when none

// Two small lines for the status, above the page buttons or the
// "Down: next page" line.
static int list_status_top(void) { return H - hintH - smallLh - 16 - pagerHeight() - 2 * smallLh - 4; }

// Previous / Next buttons along the bottom; only the ones that lead somewhere.
static void draw_pager(void) {
  int h = pagerHeight(), gap = 16, w = (W - 2 * gutter - gap) / 2;
  pagerTop = H - 12 - h;
  for (int i = 0; i < 2; i++) {
    int x = gutter + i * (w + gap), live = i == 0 ? skip > 0 : skip + limit < total;
    if (!live) continue;  // nothing that way: no button
    dsn_stroke(x, pagerTop, w, h, DSN_BLACK, 2, 14, DSN_CORNERS_ALL);
    text(x + 8, pagerTop + (h - bodyLh) / 2, w - 16, bodyLh, i == 0 ? "Previous page" : "Next page", DSN_FONT_BODY, DSN_ALIGN_CENTER, 1, 0);
  }
}

// -1 / 1 for a tap on a live page button, else 0.
static int pager_hit(int x, int y) {
  if (!pagerTop || y < pagerTop - 8) return 0;
  if (x < W / 2) return skip > 0 ? -1 : 0;
  return skip + limit < total ? 1 : 0;
}

// A volume's title without its series' name in front ("Volume 3" for
// "Series Name: Volume 3"), so a series' volumes can be told apart.
static const char *short_title(const char *title) {
  int n = slen(seriesName), i = 0;
  if (n < 3 || slen(title) <= n) return title;
  while (i < n && lower((unsigned char)title[i]) == lower((unsigned char)seriesName[i])) i++;
  if (i < n) return title;
  const char *rest = title + n;
  while (*rest == ' ' || *rest == ':' || *rest == '-' || *rest == ',') rest++;
  return *rest ? rest : title;
}

static void draw_list(void) {
  char right[32], label[96];
  Sb s;
  sb_init(&s, right, sizeof right);
  if (total > limit) {
    sb_add(&s, "Page ");
    sb_int(&s, skip / limit + 1);
    sb_add(&s, "/");
    sb_int(&s, (total + limit - 1) / limit);
  }
  // The status goes at the bottom here, so the list never moves when it changes.
  char saved = status[0];
  status[0] = 0;
  int y = header(mode == SERIES ? "J-Novel Club" : seriesName, right[0] ? right : 0);
  status[0] = saved;
  if (status[0]) text(gutter, list_status_top(), W - 2 * gutter, smallLh, status, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 2, 0);
  int n = actions();
  if (n) {
    // Outlined buttons in one row, so they don't read as library entries.
    int bh = actionRowHeight(), bw = (W - 2 * gutter - ACTION_GAP * (n - 1)) / n;
    y += 4;
    for (int i = 0; i < n; i++) {
      int bx = gutter + i * (bw + ACTION_GAP), on = sel == i && !navBar;
      const char *main;
      itemTop[i] = y;
      if (on) dsn_fill_round(bx, y, bw, bh, DSN_BLACK, 14, DSN_CORNERS_ALL);
      else dsn_stroke(bx, y, bw, bh, DSN_BLACK, 2, 14, DSN_CORNERS_ALL);
      action_label(i, &main, label, sizeof label);
      int ty = y + (bh - bodyLh - (label[0] ? smallLh : 0)) / 2, inv = on ? DSN_TEXT_INVERTED : 0;
      text(bx + 8, ty, bw - 16, bodyLh, main, DSN_FONT_BODY, DSN_ALIGN_CENTER, 1, DSN_TEXT_BOLD | inv);
      if (label[0]) text(bx + 8, ty + bodyLh, bw - 16, smallLh, label, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, inv);
    }
    y += bh + ACTION_GAP;
  }
  int rh = rowHeight();
  if (!rowCount && cacheLoaded)
    text(gutter, y + 16, W - 2 * gutter, bodyLh,
         mode == BUY ? "You own every volume of this series." : "No volumes in your library yet.", DSN_FONT_BODY,
         DSN_ALIGN_LEFT, 2, 0);
  for (int i = 0; i < rowCount; i++, y += rh) {
    const Row *r = &rows[i];
    itemTop[n + i] = y;
    if (sel == n + i && !navBar) dsn_fill_round(gutter - 12, y + 4, W - 2 * gutter + 24, rh - 8, DSN_LIGHT_GRAY, 14, DSN_CORNERS_ALL);
    const char *mark = r->onReader ? "On reader" : seq(r->status, "PREORDER") ? "Preorder" : 0;
    int mw = mark ? (int)(dsn_measure_text(mark, slen(mark), DSN_FONT_SMALL, 0) >> 16) + 12 : 0;
    text(gutter, y + 8, W - 2 * gutter - mw, bodyLh, mode == SERIES ? r->title : short_title(r->title), DSN_FONT_BODY,
         DSN_ALIGN_LEFT, 1,
         r->onReader ? 0 : DSN_TEXT_BOLD);
    if (r->sub[0]) text(gutter, y + 8 + bodyLh, W - 2 * gutter - mw, smallLh, r->sub, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, 0);
    if (mark) text(W - gutter - mw + 12, y + 8, mw - 12, smallLh, mark, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 1, 0);
    if (navBar) dsn_line(gutter, y + rh - 1, W - gutter, y + rh - 1, 1, DSN_LIGHT_GRAY);  // rows as tap targets
  }
  itemTop[n + rowCount] = y;
  pagerTop = 0;
  if (navBar && total > limit) draw_pager();
  if (!navBar && rowCount && skip + limit < total && sel == n + rowCount - 1)
    text(gutter, H - hintH - smallLh - 8, W - 2 * gutter, smallLh, "Down: next page", DSN_FONT_SMALL,
         DSN_ALIGN_RIGHT, 1, 0);
  const Row *cur = sel >= n && sel < n + rowCount ? &rows[sel - n] : 0;
  const char *confirm = !cur              ? (mode == VOLUMES ? "Buy" : "Open")
                        : mode == SERIES    ? "Volumes"
                        : mode == BUY       ? "Price"
                        : cur->onReader     ? "Read"
                                            : "Download";
  hints(mode == SERIES ? "Exit" : mode == BUY ? "Volumes" : "Series", confirm);
  dsn_refresh();
}

// Rows that fit one screen below the action rows, at most MAX_ROWS.
static int rows_per_screen(void) {
  int top = 16 + titleLh + 6 + 8 + 4 + actionRowHeight() + ACTION_GAP;
  int n = (list_status_top() - 4 - top) / rowHeight();
  return n < 1 ? 1 : n > MAX_ROWS ? MAX_ROWS : n;
}

// ---------------------------------------------------------------- network

// 0 once connected, -100 with no saved network, or a DSN_ERR_*. Asked before
// every request: the Wi-Fi can drop while the app is open, and the call returns
// at once while it is up.
static int connect_wifi(void) {
  int w = dsn_wifi_connect();
  wifiReady = w >= 0;
  return w >= 0 ? 0 : w == DSN_ERR_UNAVAILABLE ? -100 : w;
}

// Sends one request. Returns the HTTP status (body/bodyLen set) or a DSN_ERR_*.
static int http(const char *method, const char *url, int auth, int optimizer, const char *payload) {
  int w = connect_wifi();
  if (w < 0) return w;
  char head[1024];
  Sb s;
  sb_init(&s, head, sizeof head);
  sb_add(&s, method);
  sb_add(&s, " ");
  sb_add(&s, url);
  sb_add(&s, "\nAccept: application/json\n");
  if (auth && token[0]) sb_add(&s, "Authorization: Bearer "), sb_add(&s, token), sb_add(&s, "\n");
  if (optimizer && cfg.optimizer_key[0]) sb_add(&s, "X-Optimizer-Key: "), sb_add(&s, cfg.optimizer_key), sb_add(&s, "\n");
  if (payload) sb_add(&s, "Content-Type: application/json\n");
  if (s.overflow) return DSN_ERR_INVALID;
  int n = dsn_net_request(head, s.n, payload ? payload : "", payload ? slen(payload) : 0, resp, RESP_CAP);
  if (n < 0) return n;
  int st = resp[0] << 8 | resp[1], hl = resp[2] << 8 | resp[3];
  body = (const char *)resp + 4 + hl;
  bodyLen = n;
  return st;
}

// Saves a GET to dest; the bytes saved or a DSN_ERR_*. dessen 0.2 takes a
// request ("GET <url>" and header lines), not a bare URL.
static int fetch_file(const char *url, const char *dest) {
  char req[1040];
  Sb s;
  sb_init(&s, req, sizeof req);
  sb_add(&s, "GET ");
  sb_add(&s, url);
  if (s.overflow) return DSN_ERR_INVALID;
  int w = connect_wifi();
  if (w < 0) return w;
  return dsn_fetch_to_sd(req, s.n, dest, slen(dest));
}

static void net_error(const char *what, int r) {
  Sb s;
  sb_init(&s, status, sizeof status);
  sb_add(&s, what);
  if (r == -100) sb_add(&s, ": no saved Wi-Fi network. Connect once from Settings, Wi-Fi.");
  else if (r == DSN_ERR_TOO_BIG) sb_add(&s, ": the answer was too large.");
  else if (r == DSN_ERR_IO) sb_add(&s, ": no connection (Wi-Fi, server down, or low memory).");
  else if (r == DSN_ERR_CANCELLED) sb_add(&s, ": stopped.");
  else if (r == DSN_ERR_DENIED) sb_add(&s, ": the server refused it.");
  else if (r < 0) sb_add(&s, ": request refused by the reader."), sb_int(&s, r);
  else sb_add(&s, ": HTTP "), sb_int(&s, r);
}

// Signs in with config.json's email and password. 1 on success.
static int login(void) {
  if (!cfg.email[0] || !cfg.password[0]) {
    set_status(loginLocked ? LOCKED : "Not signed in. Open Settings to sign in.", 0);
    return 0;
  }
  char payload[400];
  Sb s;
  sb_init(&s, payload, sizeof payload);
  sb_add(&s, "{\"login\":\"");
  sb_json(&s, cfg.email);
  sb_add(&s, "\",\"password\":\"");
  sb_json(&s, cfg.password);
  sb_add(&s, "\",\"slim\":true}");
  int r = http("POST", JNC_BASE "/app/v2/auth/login?format=json", 0, 0, payload);
  if (r == 401 || r == 400) {
    set_status("J-Novel Club rejected this email and password.", 0);
    return 0;
  }
  if (r < 200 || r >= 300) {
    net_error("Sign-in failed", r);
    return 0;
  }
  jstr(body, bodyLen, jkey(body, bodyLen, 0, "id", 2), token, sizeof token);
  if (!token[0]) {
    set_status("Sign-in failed: J-Novel Club sent no token.", 0);
    return 0;
  }
  save_token();
  return 1;
}

static int body_has(const char *word) {
  int n = slen(word);
  for (int i = 0; i + n <= bodyLen; i++) {
    int j = 0;
    while (j < n && body[i + j] == word[j]) j++;
    if (j == n) return 1;
  }
  return 0;
}

// 401 from the optimizer about its own password, not J-Novel Club's token.
static int optimizer_refused(int r) { return r == 401 && body_has("ptimizer"); }

// GET with the bearer token; signs in again once when J-Novel Club refuses it.
static int authed_get(const char *url, int optimizer) {
  if (!token[0] && !login()) return -200;  // status already set
  int r = http("GET", url, 1, optimizer, 0);
  // 410: J-Novel Club's answer to an expired token.
  if ((r == 401 || r == 410) && !(optimizer && optimizer_refused(r))) {
    token[0] = 0;
    if (!login()) return -200;
    r = http("GET", url, 1, optimizer, 0);
  }
  return r;
}

// ---------------------------------------------------------------- library

// Loose name match, so differently sanitised file names still match: ASCII
// letters and digits lowercased, other ASCII and general punctuation dropped.
static int name_key(const char *s, int n, char *out, int cap) {
  int o = 0;
  if (n > 5 && seqi_n(s + n - 5, 5, ".epub")) n -= 5;
  for (int i = 0; i < n && o + 1 < cap; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) {
      if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) out[o++] = (char)c;
      else if (c >= 'A' && c <= 'Z') out[o++] = (char)(c + 32);
    } else if (c == 0xE2 && i + 2 < n && (unsigned char)s[i + 1] == 0x80) {
      i += 2;  // U+2000-203F: dashes, quotes, ellipsis
    } else {
      out[o++] = (char)c;
    }
  }
  out[o] = 0;
  return o;
}

// The file name plugin.js uses, so the web page and the reader agree.
static void file_name(const char *title, char *out, int cap) {
  Sb s;
  sb_init(&s, out, cap - 5);
  int space = 0;
  for (const char *p = title; *p && s.n < 180; p++) {
    char c = *p;
    if (c == ':') {
      if (s.n && !space) sb_add(&s, " ");
      sb_add(&s, "-");
      space = 0;
      continue;
    }
    if (c == '\\' || c == '/' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' ||
        ((unsigned char)c < 0x20 && c != ' '))
      c = '_';
    if (c == ' ') {
      if (!s.n || space) continue;
      space = 1;
    } else {
      space = 0;
    }
    sb_addn(&s, &c, 1);
  }
  while (s.n && (out[s.n - 1] == ' ' || out[s.n - 1] == '.')) out[--s.n] = 0;
  while (s.n && ((unsigned char)out[s.n - 1] & 0xC0) == 0x80) s.n--;  // cut at 180 inside a character
  if (s.n && ((unsigned char)out[s.n - 1] & 0xC0) == 0xC0) s.n--;
  out[s.n] = 0;
  if (!s.n) sb_add(&s, "volume");
  s.cap = cap;
  sb_add(&s, ".epub");
}

static void mark_on_reader(void) {
  for (int i = 0; i < rowCount; i++) rows[i].onReader = 0;
  int n = dsn_fs_list(destDir, slen(destDir), resp, RESP_CAP);
  haveDestDir = n >= 0 || n == DSN_ERR_TOO_BIG;  // too many books to list still means it exists
  if (n <= 0) return;
  char want[MAX_ROWS][96], have[96];
  for (int i = 0; i < rowCount; i++) name_key(rows[i].title, slen(rows[i].title), want[i], sizeof want[i]);
  const char *s = (const char *)resp;
  for (int a = 0; a < n;) {
    int b = a;
    while (b < n && s[b] != '\n') b++;
    if (b > a && s[b - 1] != '/') {
      name_key(s + a, b - a, have, sizeof have);
      for (int i = 0; i < rowCount; i++)
        if (have[0] && seq(have, want[i])) rows[i].onReader = 1;
    }
    a = b + 1;
  }
}

// ---------------------------------------------------------------- library cache
// The whole library is read once (or on Refresh) and kept on the card:
//   lib-<g>NN.dat  volume records, RECS_PER_FILE per file (dessen cannot append)
//   library.idx    header, volume order (by series, then number), series table
// <g> alternates between 'a' and 'b' so a failed refresh keeps the old cache.

#define REC_SIZE 320
#define RECS_PER_FILE 32
#define MAX_VOLUMES 1700  // sort keys (8 bytes) and the index (6 bytes) share resp
#define IDX_HEADER 16

typedef struct {
  char id[32];
  uint16_t number;
  uint8_t flags;  // REC_PREORDER
  uint8_t pad;
  char purchased[28];
  char series[96];
  char title[128];
  char sub[32];
} Rec;
#define REC_PREORDER 1
typedef char rec_size_check[sizeof(Rec) == REC_SIZE ? 1 : -1];

static unsigned char recbuf[RECS_PER_FILE * REC_SIZE];  // records being written, then the index
static char gen = 'a';
static int chunk;  // volumes per library request; halved when an answer does not fit

static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static uint32_t rd32(const unsigned char *p) { return rd16(p) | (uint32_t)rd16(p + 2) << 16; }
static void wr32(unsigned char *p, uint32_t v) { wr16(p, v & 0xffff), wr16(p + 2, v >> 16); }

static void rec_path(char *out, int cap, char g, int file) {
  char leaf[16] = "lib-a00.dat";
  leaf[4] = g;
  leaf[5] = (char)('0' + file / 10 % 10);
  leaf[6] = (char)('0' + file % 10);
  if (file >= 100) leaf[4] = (char)(g == 'a' ? 'A' : 'B'), leaf[5] = (char)('0' + file / 100 % 10);  // up to 999
  app_path(out, cap, leaf);
}

static void idx_path(char *out, int cap) { app_path(out, cap, "library.idx"); }

static int read_rec(int recNo, Rec *r) {
  char path[128];
  rec_path(path, sizeof path, gen, recNo / RECS_PER_FILE);
  return dsn_fs_read_at(path, slen(path), (unsigned)(recNo % RECS_PER_FILE) * REC_SIZE, r, REC_SIZE) == REC_SIZE;
}

static int idx_read(unsigned offset, void *out, int n) {
  char path[128];
  idx_path(path, sizeof path);
  return dsn_fs_read_at(path, slen(path), offset, out, n) == n;
}

// Position `pos` in series order -> record number.
static int order_at(int pos) {
  unsigned char b[2];
  return idx_read(IDX_HEADER + 2u * (unsigned)pos, b, 2) ? (int)rd16(b) : -1;
}

// Series i -> its first position in the order and its volume count.
static int series_at(int i, int *first, int *count) {
  unsigned char b[4];
  if (!idx_read(IDX_HEADER + 2u * (unsigned)volCount + 4u * (unsigned)i, b, 4)) return 0;
  *first = (int)rd16(b), *count = (int)rd16(b + 2);
  return 1;
}

static void load_cache(void) {
  unsigned char h[IDX_HEADER];
  cacheLoaded = idx_read(0, h, IDX_HEADER) && h[0] == 'J' && h[1] == 'N' && h[2] == 'C' && h[3] == '1';
  if (!cacheLoaded) return;
  volCount = (int)rd16(h + 4), seriesCount = (int)rd16(h + 6), builtAt = rd32(h + 8), gen = (char)h[12];
}

// Series name from a title, when J-Novel Club gives none: drop "Volume N…".
static void series_from_title(const char *title, char *out, int cap) {
  int n = slen(title), cut = n;
  for (int i = 0; i + 4 < n; i++) {
    if (title[i] != ' ') continue;
    const char *w = title + i + 1;
    int wl = seqi_n(w, 7, "volume ") ? 7 : seqi_n(w, 5, "vol. ") ? 5 : 0;
    if (wl && w[wl] >= '0' && w[wl] <= '9') cut = i;
  }
  while (cut > 0 && (title[cut - 1] == ' ' || title[cut - 1] == ':' || title[cut - 1] == ',' || title[cut - 1] == '-'))
    cut--;
  scopy(out, cap, title, cut ? cut : n);
}

static void fill_rec(Rec *r, int b) {
  char tmp[16];
  for (int i = 0; i < REC_SIZE; i++) ((char *)r)[i] = 0;
  jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.id"), r->id, sizeof r->id);
  jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.title"), r->title, sizeof r->title);
  // sub: the release date (YYYY-MM-DD) when J-Novel Club gives one, else the short title.
  char date[32];
  if (jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.publishing"), date, sizeof date) >= 10) scopy(r->sub, sizeof r->sub, date, 10);
  else jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.shortTitle"), r->sub, sizeof r->sub);
  jstr(body, bodyLen, jkey(body, bodyLen, b, "purchased", 9), r->purchased, sizeof r->purchased);
  jstr(body, bodyLen, jkey(body, bodyLen, b, "status", 6), tmp, sizeof tmp);
  if (seq(tmp, "PREORDER")) r->flags |= REC_PREORDER;
  if (jstr(body, bodyLen, jpath(body, bodyLen, b, "serie.title"), r->series, sizeof r->series) <= 0)
    series_from_title(r->title, r->series, sizeof r->series);
  int v = jpath(body, bodyLen, b, "volume.number"), num = 0;
  if (v >= 0)
    for (int i = jws(body, bodyLen, v); i < bodyLen && body[i] >= '0' && body[i] <= '9'; i++) num = num * 10 + body[i] - '0';
  r->number = (uint16_t)(num > 65535 ? 65535 : num);
}

static uint32_t series_hash(const Rec *r, char *norm, int cap) {
  int n = name_key(r->series, slen(r->series), norm, cap);
  uint32_t hash = 2166136261u;
  for (int i = 0; i < n; i++) hash = (hash ^ (unsigned char)norm[i]) * 16777619u;
  return hash;
}

static int key_cmp(const unsigned char *a, const unsigned char *b, int n) {
  for (int i = 0; i < n; i++)
    if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
  return 0;
}

static void key_swap(unsigned char *a, unsigned char *b, int w) {
  for (int i = 0; i < w; i++) {
    unsigned char t = a[i];
    a[i] = b[i], b[i] = t;
  }
}

static void sift(unsigned char *k, int w, int root, int n) {
  for (;;) {
    int child = 2 * root + 1;
    if (child >= n) return;
    if (child + 1 < n && key_cmp(k + w * child, k + w * (child + 1), w) < 0) child++;
    if (key_cmp(k + w * root, k + w * child, w) >= 0) return;
    key_swap(k + w * root, k + w * child, w);
    root = child;
  }
}

// Heap sort of n keys of w bytes, compared bytewise.
static void heap_sort(unsigned char *k, int w, int n) {
  for (int i = n / 2 - 1; i >= 0; i--) sift(k, w, i, n);
  for (int end = n - 1; end > 0; end--) {
    key_swap(k, k + w * end, w);
    sift(k, w, 0, end);
  }
}

static int flush_recs(char g, int file, int n) {
  char path[128];
  rec_path(path, sizeof path, g, file);
  return n == 0 || dsn_fs_write(path, slen(path), recbuf, n * REC_SIZE) == 0;
}

// Reads the whole library into a new cache. 1 on success.
static int build_cache(void) {
  if (!token[0] && !login()) return 0;
  char newGen = gen == 'a' ? 'b' : 'a';
  int count = 0, inBuf = 0, file = 0, truncated = 0;
  if (chunk < 1) chunk = 8;
  for (;;) {
    char url[200], line[64];
    Sb s;
    sb_init(&s, line, sizeof line);
    sb_int(&s, count);
    sb_add(&s, " volumes so far");
    busy("Reading your library", line, "Please wait. This takes a while for a large library, and the screen does not respond until it ends.");
    sb_init(&s, url, sizeof url);
    sb_add(&s, JNC_BASE "/app/v2/me/library?include=serie&format=json&skip=");
    sb_int(&s, count);
    sb_add(&s, "&limit=");
    sb_int(&s, chunk);
    int r = authed_get(url, 0);
    if (r == DSN_ERR_TOO_BIG && chunk > 1) {
      chunk /= 2;
      continue;
    }
    if (r == -200) return 0;
    if (r < 200 || r >= 300) {
      net_error("Could not read the library", r);
      return 0;
    }
    int books = jkey(body, bodyLen, 0, "books", 5), got = 0;
    for (int i = 0;; i++) {
      int b = jidx(body, bodyLen, books, i);
      if (b < 0) break;
      got++;
      Rec *rec = (Rec *)(recbuf + inBuf * REC_SIZE);
      fill_rec(rec, b);
      if (!rec->id[0] || !rec->title[0]) continue;
      if (count == MAX_VOLUMES) {
        truncated = 1;
        break;
      }
      count++;
      if (++inBuf == RECS_PER_FILE) {
        if (!flush_recs(newGen, file++, inBuf)) {
          set_status("Could not save the library on the card.", 0);
          return 0;
        }
        inBuf = 0;
      }
    }
    int last = jbool(body, bodyLen, jpath(body, bodyLen, 0, "pagination.lastPage"));
    if (truncated || last == 1 || got < chunk || (last < 0 && got == 0)) break;
  }
  if (!flush_recs(newGen, file, inBuf)) {
    set_status("Could not save the library on the card.", 0);
    return 0;
  }

  // Sorting, now that the network is done. Volumes: 8-byte keys in resp
  // (series hash, number, record), which groups each series in number order.
  busy("Reading your library", "Sorting by series\xE2\x80\xA6", 0);
  char saved = gen, norm[96];
  gen = newGen;
  Rec r;
  unsigned char *vk = resp;
  for (int i = 0; i < count; i++) {
    if (!read_rec(i, &r)) {
      gen = saved;
      set_status("Could not read the library back from the card.", 0);
      return 0;
    }
    uint32_t h = series_hash(&r, norm, sizeof norm);
    unsigned char *k = vk + 8 * i;
    k[0] = (unsigned char)(h >> 24), k[1] = (unsigned char)(h >> 16), k[2] = (unsigned char)(h >> 8), k[3] = (unsigned char)h;
    k[4] = (unsigned char)(r.number >> 8), k[5] = (unsigned char)r.number;
    k[6] = (unsigned char)(i >> 8), k[7] = (unsigned char)i;
  }
  heap_sort(vk, 8, count);

  // Index after the keys: header, volume order, then the series table.
  unsigned char *ix = resp + 8 * count;
  int series = 0;
  for (int i = 0; i < count; i++) {
    wr16(ix + IDX_HEADER + 2 * i, (unsigned)(vk[8 * i + 6] << 8 | vk[8 * i + 7]));
    if (i == 0 || key_cmp(vk + 8 * i, vk + 8 * (i - 1), 4) != 0) series++;
  }
  // Series: keys in recbuf of as much of the name as fits, then first and count.
  int w = (int)sizeof recbuf / (series ? series : 1);
  if (w > 32) w = 32;
  int prefix = w - 4;
  for (int i = 0, g = -1; i < count; i++) {
    unsigned char *k;
    if (i == 0 || key_cmp(vk + 8 * i, vk + 8 * (i - 1), 4) != 0) {
      g++;
      k = recbuf + w * g;
      read_rec((int)rd16(ix + IDX_HEADER + 2 * i), &r);
      int n = name_key(r.series, slen(r.series), norm, sizeof norm);
      for (int j = 0; j < prefix; j++) k[j] = j < n ? (unsigned char)norm[j] : 0;
      k[prefix] = (unsigned char)(i >> 8), k[prefix + 1] = (unsigned char)i;
      k[prefix + 2] = k[prefix + 3] = 0;
    }
    k = recbuf + w * g;
    unsigned c = (unsigned)(k[prefix + 2] << 8 | k[prefix + 3]) + 1;
    k[prefix + 2] = (unsigned char)(c >> 8), k[prefix + 3] = (unsigned char)c;
  }
  heap_sort(recbuf, w, series);
  int pos = IDX_HEADER + 2 * count;
  for (int g = 0; g < series; g++) {
    const unsigned char *k = recbuf + w * g;
    wr16(ix + pos + 4 * g, (unsigned)(k[prefix] << 8 | k[prefix + 1]));
    wr16(ix + pos + 4 * g + 2, (unsigned)(k[prefix + 2] << 8 | k[prefix + 3]));
  }
  ix[0] = 'J', ix[1] = 'N', ix[2] = 'C', ix[3] = '1';
  wr16(ix + 4, (unsigned)count);
  wr16(ix + 6, (unsigned)series);
  wr32(ix + 8, dsn_time());
  ix[12] = (unsigned char)newGen;
  ix[13] = ix[14] = ix[15] = 0;
  char path[128];
  idx_path(path, sizeof path);
  if (dsn_fs_write(path, slen(path), ix, pos + 4 * series) != 0) {
    gen = saved;
    set_status("Could not save the library index on the card.", 0);
    return 0;
  }
  // The old generation is no longer referenced.
  for (int f = 0; f < 1000; f++) {
    rec_path(path, sizeof path, saved, f);
    if (dsn_fs_delete(path, slen(path)) != 0) break;
  }
  load_cache();
  Sb s;
  sb_init(&s, status, sizeof status);
  sb_int(&s, volCount);
  sb_add(&s, " volumes in ");
  sb_int(&s, seriesCount);
  sb_add(&s, " series.");
  if (truncated) sb_add(&s, " Only the first "), sb_int(&s, MAX_VOLUMES), sb_add(&s, " fit.");
  return 1;
}

static void load_buy_rows(void);
static void today(char out[12]);
static void mark_stale(void);

static int is_date(const char *s) {
  for (int i = 0; i < 10; i++)
    if (i == 4 || i == 7 ? s[i] != '-' : s[i] < '0' || s[i] > '9') return 0;
  return s[10] == 0;
}

// A volume row's second line: its release date, or the short title when it
// says more than the row's title (caches read before dates were kept).
static void volume_sub(Row *row, const Rec *r) {
  Sb s;
  sb_init(&s, row->sub, sizeof row->sub);
  if (is_date(r->sub)) {
    char now[12];
    today(now);
    int later = 0;
    for (int i = 0; now[0] && i < 10 && !later; i++) {
      if (r->sub[i] > now[i]) later = 1;
      else if (r->sub[i] < now[i]) break;
    }
    sb_add(&s, later ? "Out " : "Released ");
    sb_add(&s, r->sub);
  } else if (!seq(r->sub, short_title(r->title))) {
    sb_add(&s, r->sub);
  }
}

// Fills rows[] for the current screen from the cache.
static void load_rows(void) {
  Rec r;
  rowCount = 0;
  if (!cacheLoaded) {
    total = 0;
    return;
  }
  if (mode == SERIES) {
    total = seriesCount;
    for (int i = skip; i < total && rowCount < limit; i++) {
      int first, n, rec;
      if (!series_at(i, &first, &n) || (rec = order_at(first)) < 0 || !read_rec(rec, &r)) break;
      Row *row = &rows[rowCount++];
      scopy(row->title, sizeof row->title, r.series, slen(r.series));
      Sb s;
      sb_init(&s, row->sub, sizeof row->sub);
      sb_int(&s, n);
      sb_add(&s, n == 1 ? " volume" : " volumes");
      row->id[0] = row->status[0] = 0;
      row->onReader = 0;
    }
    return;
  }
  if (mode == BUY) {
    load_buy_rows();
    return;
  }
  int first, n;
  if (!series_at(curSeries, &first, &n)) n = 0;
  total = n;
  for (int i = skip; i < n && rowCount < limit; i++) {
    int rec = order_at(first + i);
    if (rec < 0 || !read_rec(rec, &r)) break;
    Row *row = &rows[rowCount++];
    if (i == skip || !seriesName[0]) scopy(seriesName, sizeof seriesName, r.series, slen(r.series));
    scopy(row->id, sizeof row->id, r.id, slen(r.id));
    scopy(row->title, sizeof row->title, r.title, slen(r.title));
    volume_sub(row, &r);
    scopy(row->status, sizeof row->status, r.flags & REC_PREORDER ? "PREORDER" : "", r.flags & REC_PREORDER ? 8 : 0);
  }
  mark_on_reader();
}

// ---------------------------------------------------------------- download

// Picks the EPUB entry from a volume's downloads into url. 1 on success.
static int epub_link(const char *base, char *url, int cap) {
  int list = jkey(body, bodyLen, 0, "downloads", 9);
  for (int i = 0;; i++) {
    int d = jidx(body, bodyLen, list, i);
    if (d < 0) return 0;
    char type[16], link[600];
    jstr(body, bodyLen, jkey(body, bodyLen, d, "type", 4), type, sizeof type);
    if (!seqi_n(type, slen(type), "epub")) continue;
    if (jstr(body, bodyLen, jkey(body, bodyLen, d, "link", 4), link, sizeof link) <= 0) continue;
    Sb s;
    sb_init(&s, url, cap);
    if (link[0] == '/') sb_add(&s, base);  // relative to the server that answered
    sb_add(&s, link);
    return !s.overflow;
  }
}

// An EPUB starts with a stored "mimetype" entry holding application/epub+zip.
static int looks_like_epub(const char *path) {
  unsigned char h[58];
  if (dsn_fs_read_at(path, slen(path), 0, h, sizeof h) != (int)sizeof h) return 0;
  if (h[0] != 'P' || h[1] != 'K' || h[2] != 3 || h[3] != 4) return 0;
  const char *m = "mimetypeapplication/epub+zip";
  for (int i = 0; m[i]; i++)
    if (h[30 + i] != (unsigned char)m[i]) return 0;
  return 1;
}

static void no_epub(const Row *row) {
  if (seq(row->status, "PREORDER")) set_status("This volume is a preorder and cannot be downloaded yet.", 0);
  else set_status("No EPUB for this volume (PDF only, or not released yet).", 0);
}

// The cached preorder mark can be out of date, so a preorder is still tried.
static void download(Row *row) {
  char url[700], dest[260], name[200];
  Sb s;
  file_name(row->title, name, sizeof name);
  sb_init(&s, dest, sizeof dest);
  sb_add(&s, haveDestDir ? destDir : "");
  sb_add(&s, "/");
  sb_add(&s, name);

  // The firmware shows nothing while it works and gives no progress, so each
  // step says what is going on. Only the last one can be stopped.
  int server = viaServer(), fellBack = 0, r;
  busy("Downloading", row->title, "Step 1 of 3: connecting to Wi-Fi\xE2\x80\xA6");
  r = connect_wifi();
  if (r < 0) {
    net_error("Download failed", r);
    return;
  }
  busy("Downloading", row->title, "Step 2 of 3: asking for the download link\xE2\x80\xA6");
  for (;;) {
    const char *base = server ? cfg.server : JNC_BASE;
    sb_init(&s, url, sizeof url);
    sb_add(&s, base);
    sb_add(&s, "/app/v2/me/library/volume/");
    sb_add(&s, row->id);
    sb_add(&s, "?format=json");
    r = authed_get(url, server);
    if (r == -200) return;
    if (server && optimizer_refused(r)) {
      set_status("The optimizer rejected its password. Check it on the web page, or turn the optimizer off.", 0);
      return;
    }
    if (server && (r < 0 || r >= 500)) {  // optimizer unreachable or broken: go direct
      server = 0, fellBack = 1;
      continue;
    }
    if (r == 404 || r == 415) {
      no_epub(row);
      return;
    }
    if (r < 200 || r >= 300) {
      net_error("Download failed", r);
      return;
    }
    if (!epub_link(base, url, sizeof url)) {
      no_epub(row);
      return;
    }
    break;
  }

  busy_back("Downloading", row->title,
            navBar ? "Step 3 of 3: saving the book to the card. Large books take longer. Tap the arrow at the top to stop."
                   : "Step 3 of 3: saving the book to the card. Large books take longer. Press Back to stop.",
            "Stop");
  r = fetch_file(url, dest);
  if (r == DSN_ERR_CANCELLED) {
    set_status("Download stopped. Nothing was saved.", 0);
    dropBack = 1;
    return;
  }
  if (r <= 0) {
    if (r == DSN_ERR_IO && fellBack == 0 && server) set_status("Download failed. Check the optimizer server, or turn it off in Settings.", 0);
    else net_error("Download failed", r == 0 ? DSN_ERR_IO : r);
    return;
  }
  if (!looks_like_epub(dest)) {
    dsn_fs_delete(dest, slen(dest));
    set_status("The download was not a valid EPUB and was deleted.", 0);
    return;
  }
  row->onReader = 1;
  set_status(fellBack ? "Saved, straight from J-Novel Club: the optimizer did not answer. " : "Saved to ",
             fellBack ? 0 : (haveDestDir ? DEST_DIR "." : "the top of the card. Create a \"J-Novel Club\" folder to keep books together."));
}

static void open_row(const Row *row) {
  char name[200], path[260];
  Sb s;
  file_name(row->title, name, sizeof name);
  sb_init(&s, path, sizeof path);
  sb_add(&s, haveDestDir ? destDir : "");
  sb_add(&s, "/");
  sb_add(&s, name);
  if (dsn_fs_read_at(path, s.n, 0, resp, 4) == 4) {
    dsn_open_book(path, s.n);  // ends the app
    return;
  }
  // Saved under another name (by the old catalog or the web page): find it.
  int n = dsn_fs_list(destDir, slen(destDir), resp, RESP_CAP);
  char want[96], have[96];
  name_key(row->title, slen(row->title), want, sizeof want);
  const char *l = (const char *)resp;
  for (int a = 0; n > 0 && a < n;) {
    int b = a;
    while (b < n && l[b] != '\n') b++;
    name_key(l + a, b - a, have, sizeof have);
    if (b > a && seq(have, want)) {
      sb_init(&s, path, sizeof path);
      sb_add(&s, destDir);
      sb_add(&s, "/");
      sb_addn(&s, l + a, b - a);
      dsn_open_book(path, s.n);
      return;
    }
    a = b + 1;
  }
  set_status("Could not find this book on the card.", 0);
}

// ---------------------------------------------------------------- choices
// One or two large buttons near the bottom of a screen, side by side when they
// fit, else stacked. `strong` (1) is drawn with a heavier outline and bold.

typedef struct {
  int items, x[2], y[2], w, h;
  int below;  // y under the buttons, for a line of help
} Choice;

static void choice_layout(Choice *c, int items, int minY) {
  int gap = 16, stack = items == 2 && W < 600;
  c->items = items;
  c->h = actionHeight() + 16;
  if (c->h < minTouch) c->h = minTouch;
  c->w = items == 2 && !stack ? (W - 2 * gutter - gap) / 2 : W - 2 * gutter;
  int by = H - hintH - 16 - smallLh - 12 - (stack ? 2 * c->h + gap : c->h);
  if (by < minY) by = minY;
  for (int i = 0; i < items; i++) {
    c->x[i] = stack ? gutter : gutter + i * (c->w + gap);
    c->y[i] = stack ? by + i * (c->h + gap) : by;
  }
  c->below = c->y[items - 1] + c->h + 12;
}

// `on`: the selected button (black, white text), or -1 for none.
static void choice_draw(const Choice *c, const char *const *labels, int on, int strong) {
  for (int i = 0; i < c->items; i++) {
    int sel = i == on, inv = sel ? DSN_TEXT_INVERTED : 0;
    if (sel) dsn_fill_round(c->x[i], c->y[i], c->w, c->h, DSN_BLACK, 14, DSN_CORNERS_ALL);
    else dsn_stroke(c->x[i], c->y[i], c->w, c->h, DSN_BLACK, i == strong ? 3 : 1, 14, DSN_CORNERS_ALL);
    text(c->x[i] + 8, c->y[i] + (c->h - bodyLh) / 2, c->w - 16, bodyLh, labels[i], DSN_FONT_BODY, DSN_ALIGN_CENTER, 1,
         (i == strong ? DSN_TEXT_BOLD : 0) | inv);
  }
}

// The button under a tap (with a small margin), or -1.
static int choice_hit(const Choice *c, int x, int y) {
  for (int i = 0; i < c->items; i++)
    if (x >= c->x[i] - 8 && x < c->x[i] + c->w + 8 && y >= c->y[i] - 8 && y < c->y[i] + c->h + 8) return i;
  return -1;
}

// ---------------------------------------------------------------- buying
// Only with buy_with_coins on (Settings or web page). A series' volumes come from J-Novel
// Club's series answer, which is far larger than resp: it is saved to the card
// and read back in windows. Buying spends coins the account already has; the
// app never buys coins.

typedef struct {
  char id[32];
  char title[128];
  char slug[64];  // asked for the price, as jnc-downloader does; id when absent
  char out[12];   // release date, YYYY-MM-DD
  uint8_t preorder;
} BuyItem;

// The volumes to buy live in recbuf, which only build_cache uses otherwise.
#define MAX_BUY ((int)(sizeof recbuf / sizeof(BuyItem)))
#define MAX_OWNED 256
static int buyCount;
static uint32_t owned[MAX_OWNED];  // id hashes of the series' volumes already in the library
static int ownedCount;

static BuyItem *buy_at(int i) { return (BuyItem *)recbuf + i; }

static uint32_t id_hash(const char *s) {
  uint32_t h = 2166136261u;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  return h;
}

static int jint(const char *s, int n, int i) {
  int v = -1;
  if (i < 0) return -1;
  for (i = jws(s, n, i); i < n && s[i] >= '0' && s[i] <= '9'; i++) v = (v < 0 ? 0 : v * 10) + s[i] - '0';
  return v;
}

// Today as YYYY-MM-DD, or "" when the clock is not set.
static void today(char out[12]) {
  uint32_t t = dsn_time();
  out[0] = 0;
  if (t < 1600000000u) return;
  // Days since 1970-01-01 to a civil date (Howard Hinnant's algorithm).
  int z = (int)(t / 86400) + 719468, era = z / 146097, doe = z - era * 146097;
  int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
  int y = yoe + era * 400 + (m <= 2);
  Sb s;
  sb_init(&s, out, 12);
  sb_int(&s, y);
  sb_add(&s, m < 10 ? "-0" : "-");
  sb_int(&s, m);
  sb_add(&s, d < 10 ? "-0" : "-");
  sb_int(&s, d);
}

static void load_buy_rows(void) {
  total = buyCount;
  for (int i = skip; i < buyCount && rowCount < limit; i++) {
    const BuyItem *b = buy_at(i);
    Row *row = &rows[rowCount++];
    scopy(row->id, sizeof row->id, b->id, slen(b->id));
    scopy(row->title, sizeof row->title, b->title, slen(b->title));
    Sb s;
    sb_init(&s, row->sub, sizeof row->sub);
    if (b->out[0]) sb_add(&s, b->preorder ? "Out " : "Released "), sb_add(&s, b->out);
    scopy(row->status, sizeof row->status, b->preorder ? "PREORDER" : "", b->preorder ? 8 : 0);
    row->onReader = 0;
  }
}

// Adds the volume object at v (in s) to the buy list unless owned or listed.
static void add_buy(const char *s, int n, int v, const char *now) {
  char id[32], date[32];
  if (buyCount >= MAX_BUY) return;
  if (jstr(s, n, jkey(s, n, v, "id", 2), id, sizeof id) <= 0) return;
  uint32_t h = id_hash(id);
  for (int i = 0; i < ownedCount; i++)
    if (owned[i] == h) return;
  for (int i = 0; i < buyCount; i++)
    if (seq(buy_at(i)->id, id)) return;
  BuyItem *b = buy_at(buyCount);
  for (unsigned i = 0; i < sizeof *b; i++) ((char *)b)[i] = 0;
  if (jstr(s, n, jkey(s, n, v, "title", 5), b->title, sizeof b->title) <= 0) return;
  scopy(b->id, sizeof b->id, id, slen(id));
  if (jstr(s, n, jkey(s, n, v, "slug", 4), b->slug, sizeof b->slug) <= 0) scopy(b->slug, sizeof b->slug, id, slen(id));
  if (jstr(s, n, jkey(s, n, v, "publishing", 10), date, sizeof date) >= 10) {
    scopy(b->out, sizeof b->out, date, 10);
    if (now[0]) {
      int later = 0;
      for (int i = 0; i < 10 && !later; i++) {
        if (b->out[i] > now[i]) later = 1;
        else if (b->out[i] < now[i]) break;
      }
      b->preorder = (uint8_t)later;
    }
  }
  buyCount++;
}

static int find_token(const char *s, int n, int i, const char *tok, int tl) {
  for (; i + tl <= n; i++) {
    int j = 0;
    while (j < tl && s[i + j] == tok[j]) j++;
    if (j == tl) return i;
  }
  return -1;
}

// Reads every "volume" object of the saved series answer. A raw "volume":
// cannot occur inside a JSON string, where its quotes would be escaped.
static void scan_series_file(const char *path) {
  static const char tok[] = "\"volume\":";
  const int tl = (int)sizeof tok - 1;
  char now[12];
  today(now);
  unsigned off = 0;
  for (;;) {
    int n = dsn_fs_read_at(path, slen(path), off, resp, RESP_CAP);
    if (n <= 0) return;
    const char *s = (const char *)resp;
    int full = n == RESP_CAP, i = 0, resume = -1;
    for (;;) {
      int k = find_token(s, n, i, tok, tl);
      if (k < 0) break;
      int v = jws(s, n, k + tl);
      if (v >= n) {
        resume = k;
        break;
      }
      int e = s[v] == '{' ? jskip(s, n, v) : -1;
      if (e < 0) {
        if (s[v] == '{' && full && k > 0) {  // cut by the window: read again from here
          resume = k;
          break;
        }
        i = k + tl;
        continue;
      }
      add_buy(s, n, v, now);
      i = e;
    }
    if (!full) return;
    // Overlap so a token split by the window is still found; add_buy skips repeats.
    off += resume > 0 ? (unsigned)resume : (unsigned)(n - tl);
  }
}

// Fills the buy list for the current series. 1 on success.
static int find_unowned(void) {
  int first, n;
  Rec r;
  buyCount = ownedCount = 0;
  if (!series_at(curSeries, &first, &n) || n < 1) return 0;
  for (int i = 0; i < n && ownedCount < MAX_OWNED; i++) {
    int rec = order_at(first + i);
    if (rec >= 0 && read_rec(rec, &r)) owned[ownedCount++] = id_hash(r.id);
  }
  int rec = order_at(first);
  if (rec < 0 || !read_rec(rec, &r)) return 0;

  busy("Buying with coins", "Looking for the volumes of this series you don't own\xE2\x80\xA6", 0);
  // The series of an owned volume.
  char url[300], slug[128];
  Sb s;
  sb_init(&s, url, sizeof url);
  sb_add(&s, JNC_BASE "/app/v2/me/library/volume/");
  sb_add(&s, r.id);
  sb_add(&s, "?include=serie&format=json");
  int st = authed_get(url, 0);
  if (st == -200) return 0;
  if (st < 200 || st >= 300) {
    net_error("Could not find the series", st);
    return 0;
  }
  if (jstr(body, bodyLen, jpath(body, bodyLen, 0, "serie.slug"), slug, sizeof slug) <= 0 &&
      jstr(body, bodyLen, jpath(body, bodyLen, 0, "serie.id"), slug, sizeof slug) <= 0) {
    set_status("J-Novel Club did not say which series this is.", 0);
    return 0;
  }
  // The series answer needs no sign-in, so it can go straight to the card.
  sb_init(&s, url, sizeof url);
  sb_add(&s, JNC_BASE "/app/v2/series/");
  sb_add(&s, slug);
  sb_add(&s, "/aggregate?format=json");
  char path[128];
  app_path(path, sizeof path, "series.json");
  st = fetch_file(url, path);
  if (st <= 0) {
    dsn_fs_delete(path, slen(path));
    net_error("Could not read the series", st == 0 ? DSN_ERR_IO : st);
    return 0;
  }
  scan_series_file(path);
  dsn_fs_delete(path, slen(path));
  return 1;
}

// POST with the bearer token; signs in again once when the token is refused
// (J-Novel Club then did nothing, so sending again is safe).
static int authed_post(const char *url) {
  if (!token[0] && !login()) return -200;
  int r = http("POST", url, 1, 0, 0);
  if (r == 401 || r == 410) {
    token[0] = 0;
    if (!login()) return -200;
    r = http("POST", url, 1, 0, 0);
  }
  return r;
}

static void remove_buy(int i) {
  for (; i + 1 < buyCount; i++) *buy_at(i) = *buy_at(i + 1);
  buyCount--;
}

static void purchase(int idx) {
  BuyItem b = *buy_at(idx);
  char url[200];
  Sb s;
  sb_init(&s, url, sizeof url);
  sb_add(&s, JNC_BASE "/app/v2/me/coins/redeem/");
  sb_add(&s, b.id);
  sb_add(&s, "?format=json");
  busy("Buying", b.title, "Waiting for J-Novel Club. Don't turn the reader off.");
  int r = authed_post(url);
  if (r == -200) return;
  if (r >= 200 && r < 300) {
    remove_buy(idx);
    mark_stale();
    if (b.preorder) {
      set_status("Preordered. Download it from this series once it is out (Refresh library first).", 0);
      return;
    }
    Row row;
    for (unsigned i = 0; i < sizeof row; i++) ((char *)&row)[i] = 0;
    scopy(row.id, sizeof row.id, b.id, slen(b.id));
    scopy(row.title, sizeof row.title, b.title, slen(b.title));
    download(&row);
    char done[sizeof status];
    scopy(done, sizeof done, status, slen(status));
    set_status("Bought. ", done);
    return;
  }
  if (r == 402) set_status("Not enough coins. Coins can be bought on j-novel.club.", 0);
  else if (r == 409) mark_stale(), set_status("You already own this volume. Refresh the library to see it.", 0);
  else if (r == 501) set_status("J-Novel Club does not sell this volume for coins right now.", 0);
  else if (r == 404) set_status("J-Novel Club could not find this volume.", 0);
  else if (r < 0) set_status("No answer from J-Novel Club, so it may or may not be bought. Refresh the library before trying again.", 0);
  else net_error("J-Novel Club refused the purchase", r);
}

// Price, balance and an explicit choice. "Don't buy" is selected first, so a
// stray Confirm buys nothing; a tap on "Buy" only selects it.
static void confirm_buy(int idx) {
  const BuyItem *b = buy_at(idx);
  char url[200];
  Sb s;
  busy("Buying with coins", b->title, "Checking the price and your coins\xE2\x80\xA6");
  sb_init(&s, url, sizeof url);
  sb_add(&s, JNC_BASE "/app/v2/volumes/");
  sb_add(&s, b->slug);
  sb_add(&s, "/price?format=json");
  int r = http("GET", url, 0, 0, 0);
  int price = r >= 200 && r < 300 ? jint(body, bodyLen, jkey(body, bodyLen, 0, "coins", 5)) : -1;
  if (price < 0) {
    if ((r >= 200 && r < 300) || r == 404) set_status("J-Novel Club gave no price for this volume.", 0);
    else net_error("Could not get the price", r);
    return;
  }
  r = authed_get(JNC_BASE "/app/v2/me?format=json", 0);
  if (r == -200) return;
  int coins = r >= 200 && r < 300 ? jint(body, bodyLen, jkey(body, bodyLen, 0, "coins", 5)) : -1;
  if (coins < 0) {
    net_error("Could not read your coins", r >= 200 && r < 300 ? DSN_ERR_IO : r);
    return;
  }

  int enough = coins >= price, item = 0, items = enough ? 2 : 1;
  char buyLabel[48], line[120];
  sb_init(&s, buyLabel, sizeof buyLabel);
  sb_add(&s, "Buy for ");
  sb_int(&s, price);
  sb_add(&s, " coins");
  status[0] = 0;
  for (;;) {
    int y = header("Buy with coins", 0) + 8;
    text(gutter, y, W - 2 * gutter, bodyLh, b->title, DSN_FONT_BODY, DSN_ALIGN_LEFT, 3, DSN_TEXT_BOLD);
    y += 3 * bodyLh + 8;
    sb_init(&s, line, sizeof line);
    sb_add(&s, "Price: ");
    sb_int(&s, price);
    sb_add(&s, " coins. You have ");
    sb_int(&s, coins);
    if (enough) sb_add(&s, ", "), sb_int(&s, coins - price), sb_add(&s, " after buying.");
    else sb_add(&s, ": not enough. Coins can be bought on j-novel.club.");
    text(gutter, y, W - 2 * gutter, bodyLh, line, DSN_FONT_BODY, DSN_ALIGN_LEFT, 3, 0);
    y += 3 * bodyLh + 4;
    if (b->preorder) {
      sb_init(&s, line, sizeof line);
      sb_add(&s, "Not out yet");
      if (b->out[0]) sb_add(&s, " (out "), sb_add(&s, b->out), sb_add(&s, ")");
      sb_add(&s, ": this is a preorder.");
      text(gutter, y, W - 2 * gutter, smallLh, line, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 2, 0);
      y += 2 * smallLh + 4;
    }
    text(gutter, y, W - 2 * gutter, smallLh, "Spent coins can't be given back from the reader.", DSN_FONT_SMALL,
         DSN_ALIGN_LEFT, 2, 0);
    y += 2 * smallLh + 12;
    // "Back" alone without enough coins. On a touch-only reader nothing is
    // selected until Buy is tapped once.
    Choice c;
    const char *labels[2] = {enough ? "Don't buy" : "Back", buyLabel};
    choice_layout(&c, items, y);
    choice_draw(&c, labels, !hasTouch || item == 1 || hintH > 0 ? item : -1, 1);
    if (enough) {
      const char *how = !hasTouch     ? "Press Down, then Confirm, to buy."
                        : item == 1   ? "Tap Buy again, or hold it, to spend the coins."
                                      : "Tap Buy twice, or hold it, to buy.";
      text(gutter, c.below, W - 2 * gutter, smallLh, how, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, 0);
    }
    hints("Back", "Select");
    dsn_refresh();

    int e = wait_event(), t = DSN_EV_TYPE(e);
    if (t == DSN_EV_TAP || t == DSN_EV_LONG_PRESS) {
      int hit = choice_hit(&c, DSN_EV_X(e), DSN_EV_Y(e));
      if (hit < 0) continue;
      // A tap on Buy only selects it; a second tap, or holding it, buys.
      if (hit == 1 && t == DSN_EV_TAP && item != 1) {
        item = 1;
        continue;
      }
      item = hit;
      t = DSN_EV_CONFIRM;
    }
    if (t == DSN_EV_BACK) return;
    if ((t == DSN_EV_PREV || t == DSN_EV_SWIPE_RIGHT) && item > 0) item--;
    else if ((t == DSN_EV_NEXT || t == DSN_EV_SWIPE_LEFT) && item < items - 1) item++;
    else if (t == DSN_EV_CONFIRM) {
      if (item == 1) purchase(idx);
      return;
    }
  }
}

// ---------------------------------------------------------------- settings

// A question with two buttons; `first` (0 or 1) is selected at the start and
// drawn heavier. Returns 0 or 1; Back is 0.
static int choose(const char *title, const char *line, const char *no, const char *yes, int first) {
  int item = first;
  const char *labels[2] = {no, yes};
  for (;;) {
    int y = header(title, 0) + 8;
    text(gutter, y, W - 2 * gutter, bodyLh, line, DSN_FONT_BODY, DSN_ALIGN_LEFT, 5, 0);
    Choice c;
    choice_layout(&c, 2, y + 5 * bodyLh + 12);
    choice_draw(&c, labels, navBar ? -1 : item, first);
    hints(no, "Select");
    dsn_refresh();
    int e = wait_event(), t = DSN_EV_TYPE(e);
    if (t == DSN_EV_TAP || t == DSN_EV_LONG_PRESS) {
      int hit = choice_hit(&c, DSN_EV_X(e), DSN_EV_Y(e));
      if (hit < 0) continue;
      return hit;
    }
    if (t == DSN_EV_BACK) return 0;
    if ((t == DSN_EV_PREV || t == DSN_EV_SWIPE_RIGHT) && item > 0) item--;
    else if ((t == DSN_EV_NEXT || t == DSN_EV_SWIPE_LEFT) && item < 1) item++;
    else if (t == DSN_EV_CONFIRM) return item;
  }
}

// ---------------------------------------------------------------- app updates
// The latest GitHub release carries manifest.json, plugin.js and app.bin as
// separate files. The reader keeps the running app in memory, so app.bin can be
// replaced while it runs. manifest.json is replaced last: until then the
// installed version stays the old one, and the update is offered again.

#define RELEASES "https://github.com/meguminnet/J-Novel-Crosspoint-Plugin/releases"
// Raised when app.bin starts to need newer firmware. A release whose
// manifest.json has a higher app_api isn't installed from here.
#define APP_API 1
#define CHECKING_APP "Checking for app updates\xE2\x80\xA6 Please wait."
#define DAY 86400
#define WEEK (7 * DAY)

static char appVersion[16];  // from manifest.json; "" when it can't be read
static char newVersion[16];  // the latest release's

// update.dat: when GitHub was last asked, the version last offered, whether the
// app has just updated itself, and when J-Novel Club was last asked for new
// purchases (missing in files from 2.1.2 and older). See check_done().
static struct {
  uint32_t asked;
  char offered[16];
  uint8_t updated, spare[3];
  uint32_t libraryAsked;
} upd;
#define UPD_OLD_SIZE 24

// Reads MAJOR.MINOR.PATCH. 0 for anything else: the text goes into a URL.
static int parse_version(const char *v, int out[3]) {
  for (int k = 0; k < 3; k++) {
    int n = 0, digits = 0;
    for (; *v >= '0' && *v <= '9'; v++, digits++) n = n * 10 + *v - '0';
    if (!digits || digits > 4 || *v != (k < 2 ? '.' : 0)) return 0;
    out[k] = n;
    v++;
  }
  return 1;
}

static int newer(const char *a, const char *b) {
  int x[3], y[3];
  if (!parse_version(a, x) || !parse_version(b, y)) return 0;
  for (int k = 0; k < 3; k++)
    if (x[k] != y[k]) return x[k] > y[k];
  return 0;
}

// Reads a manifest in the app's folder. 1 when it has a usable version.
static int read_manifest(const char *leaf, char version[16], int *api) {
  char path[128];
  int v[3];
  app_path(path, sizeof path, leaf);
  int n = dsn_fs_read(path, slen(path), resp, RESP_CAP);
  const char *s = (const char *)resp;
  version[0] = 0;
  if (n <= 0) return 0;
  jstr(s, n, jkey(s, n, 0, "version", 7), version, 16);
  if (api) {
    int at = jkey(s, n, 0, "app_api", 7);
    *api = at < 0 ? 0 : jint(s, n, at);
  }
  if (parse_version(version, v)) return 1;
  version[0] = 0;
  return 0;
}

static void load_update(void) {
  char path[128];
  app_path(path, sizeof path, "update.dat");
  int n = dsn_fs_read(path, slen(path), &upd, sizeof upd);
  if (n != (int)sizeof upd) upd.libraryAsked = 0;
  if (n != (int)sizeof upd && n != UPD_OLD_SIZE) upd.asked = 0, upd.offered[0] = 0, upd.updated = 0;
  upd.offered[sizeof upd.offered - 1] = 0;
}

static void save_update(void) {
  char path[128];
  app_path(path, sizeof path, "update.dat");
  dsn_fs_write(path, slen(path), &upd, sizeof upd);
}

// The checks at start run once a week. A clock that isn't set can't tell the
// week: Refresh library and Settings still check.
static int check_due(uint32_t last) {
  uint32_t now = dsn_time();
  return now > 1600000000u && (now < last || now - last >= WEEK);
}

// Saves when a check ran. A failed one is due again after a day, not at every
// start, so being offline costs one wait a day.
static void check_done(uint32_t *when, int ok) {
  *when = dsn_time() - (ok ? 0 : WEEK - DAY);
  save_update();
}

static void delete_file(const char *leaf) {
  char path[128];
  app_path(path, sizeof path, leaf);
  dsn_fs_delete(path, slen(path));
}

// Asks GitHub for the latest release: 1 when it is newer than this app, else 0
// with the reason in `status`.
static int check_update(void) {
  char path[128];
  int api, r = connect_wifi();
  if (r >= 0) {
    app_path(path, sizeof path, "latest.json");
    r = fetch_file(RELEASES "/latest/download/manifest.json", path);
  }
  check_done(&upd.asked, r > 0);
  if (r == DSN_ERR_CANCELLED) dropBack = 1;
  if (r <= 0) {
    net_error("Could not check for app updates", r == 0 ? DSN_ERR_IO : r);
    return 0;
  }
  int ok = read_manifest("latest.json", newVersion, &api);
  delete_file("latest.json");
  if (!ok) {
    set_status("Could not check for app updates: unexpected answer from GitHub.", 0);
    return 0;
  }
  if (!newer(newVersion, appVersion)) {
    set_status("You have the latest version, ", appVersion);
    return 0;
  }
  if (api > APP_API) {
    set_status(newVersion, " is out, but may need newer firmware. Update the reader, then copy it to the card by hand.");
    return 0;
  }
  return 1;
}

// Saves one of the release's files. For app.bin, checks that it is an app.
static int fetch_release(const char *leaf, const char *dest) {
  char url[200], path[128];
  unsigned char h[4];
  Sb s;
  sb_init(&s, url, sizeof url);
  sb_add(&s, RELEASES "/download/v");
  sb_add(&s, newVersion);
  sb_add(&s, "/");
  sb_add(&s, leaf);
  app_path(path, sizeof path, dest);
  int r = fetch_file(url, path);
  if (r <= 0) return r == 0 ? DSN_ERR_IO : r;
  if (seq(leaf, "app.bin") && (dsn_fs_read_at(path, slen(path), 0, h, 4) != 4 || rd32(h) != DSN_MAGIC)) return DSN_ERR_FORMAT;
  return r;
}

// `status` says how to finish an update: it stays when Settings is left.
static int updateNote;

// Installs newVersion and restarts the app. Returns only when that failed,
// with the reason in `status`.
static void install_update(void) {
  char line[80], path[128];
  Sb s;
  sb_init(&s, line, sizeof line);
  sb_add(&s, "Getting version ");
  sb_add(&s, newVersion);
  sb_add(&s, " from GitHub\xE2\x80\xA6");
  busy("Updating the app", line, "This takes a moment. Keep the reader on. The app restarts by itself.");

  // A trial download first: a missing file or a bad connection shows here,
  // before anything is replaced.
  int r = fetch_release("app.bin", "app.new"), changed = 0;
  delete_file("app.new");
  if (r > 0) r = fetch_release("plugin.js", "plugin.js"), changed = r > 0;
  if (r > 0) {
    r = fetch_release("app.bin", "app.bin");
    // The new file is no app: the old one is gone, so try hard to get it.
    for (int i = 0; r == DSN_ERR_FORMAT && i < 3; i++) r = fetch_release("app.bin", "app.bin");
  }
  updateNote = changed;
  if (r == DSN_ERR_FORMAT && changed) {
    set_status("The update is damaged. Before you close the app, update again from Settings.", 0);
    return;
  }
  if (r > 0) r = fetch_release("manifest.json", "manifest.json");
  if (r <= 0) {
    if (r == DSN_ERR_CANCELLED) dropBack = 1;
    if (r == DSN_ERR_FORMAT) set_status("The app was not updated: the download is damaged.", 0);
    else net_error(changed ? "The update did not finish. Update again from Settings" : "The app was not updated", r);
    return;
  }
  upd.updated = 1;
  save_update();
  app_path(path, sizeof path, "app.bin");
  dsn_open_app(path, slen(path));
  set_status("Updated. Close the app and open it again.", 0);
}

// Offers newVersion, and installs it on "Update now".
static void offer_update(void) {
  char line[200];
  Sb s;
  scopy(upd.offered, sizeof upd.offered, newVersion, slen(newVersion));
  save_update();
  status[0] = 0;
  sb_init(&s, line, sizeof line);
  sb_add(&s, "Version ");
  sb_add(&s, newVersion);
  sb_add(&s, " of this app is out. You have ");
  sb_add(&s, appVersion);
  sb_add(&s, ". Your sign-in, settings and library are kept.");
  if (choose("App update", line, "Later", "Update now", 1)) install_update();
  else set_status("To update later: Settings, Check for app updates.", 0);
}

// At start, when due. Each version is offered once.
static void weekly_update_check(void) {
  char was[sizeof status];
  scopy(was, sizeof was, status, slen(status));
  set_status(CHECKING_APP, 0);
  draw_list();
  int found = check_update();
  scopy(status, sizeof status, was, slen(was));
  if (found && !seq(newVersion, upd.offered)) offer_update();
}

static int ask(const char *prompt, char *out, int cap) {
  char buf[160];
  int n = dsn_text_input(prompt, slen(prompt), buf, sizeof buf);
  if (n <= 0) return 0;
  scopy(out, cap, buf, n);
  return 1;
}

static void apply_optimizer(int on) {
  scopy(cfg.use_server, sizeof cfg.use_server, on ? "on" : "off", on ? 2 : 3);
}

enum { SIGN_IN, OPTIMIZER, BUYING, COINS, UPDATE, LEAVE, SETTINGS_ITEMS };

// One settings button: its label, a smaller second line, and an on/off switch
// (-1 for none).
static void setting_label(int i, const char **label, char *sub, int cap, int *on) {
  Sb s;
  sb_init(&s, sub, cap);
  *on = -1;
  if (i == SIGN_IN) {
    *label = cfg.email[0] ? "Sign in again" : "Sign in to J-Novel Club";
    sb_add(&s, cfg.email[0] ? cfg.email : "With your email and password");
  } else if (i == OPTIMIZER) {
    *label = "Optimizer server";
    if (cfg.server[0]) *on = viaServer();
    sb_add(&s, cfg.server[0] ? "Set up on the reader's web page" : "Not set up. Use the reader's web page.");
  } else if (i == BUYING) {
    *label = "Buying with coins";
    *on = buyOn();
    sb_add(&s, "Uses J-Novel Coins you already have");
  } else if (i == COINS) {
    *label = "Get more coins";
    sb_add(&s, "QR code for your phone");
  } else if (i == UPDATE) {
    *label = "Check for app updates";
    if (appVersion[0]) sb_add(&s, "You have "), sb_add(&s, appVersion);
  } else {
    *label = "Back to the library";
  }
}

// A switch with its right edge at `right`. Returns its width.
static int draw_switch(int right, int cy, int on, int inverted) {
  int h = bodyLh, w = 2 * h, x = right - w, y = cy - h / 2, d = h - 10;
  int ink = inverted ? DSN_WHITE : DSN_BLACK, paper = inverted ? DSN_BLACK : DSN_WHITE;
  if (on) dsn_fill_round(x, y, w, h, ink, h / 2, DSN_CORNERS_ALL);
  else dsn_stroke(x, y, w, h, ink, 2, h / 2, DSN_CORNERS_ALL);
  dsn_fill_round(on ? right - d - 5 : x + 5, y + 5, d, d, on ? paper : ink, d / 2, DSN_CORNERS_ALL);
  return w;
}

// Large buttons over the full width, with the status below them so they never
// move. *top and *step place the buttons for taps.
static void draw_settings(int item, int items, int *top, int *step) {
  char saved = status[0];
  status[0] = 0;
  int y = header("Settings and account", 0) + 4, two = bodyLh + smallLh;
  status[0] = saved;
  int fit = (H - hintH - 12 - 2 * smallLh - y) / items;  // two status lines below
  int gap = fit >= two + 24 ? 12 : 6, h = fit - gap;
  if (h > two + 28) h = two + 28;
  if (h < minTouch) h = minTouch;
  *top = y, *step = h + gap;
  for (int i = 0; i < items; i++, y += h + gap) {
    const char *label;
    char sub[160];
    int on, sel = i == item && !navBar, inv = sel ? DSN_TEXT_INVERTED : 0, w = W - 2 * gutter - 32;
    setting_label(i, &label, sub, sizeof sub, &on);
    if (sel) dsn_fill_round(gutter, y, W - 2 * gutter, h, DSN_BLACK, 14, DSN_CORNERS_ALL);
    else dsn_stroke(gutter, y, W - 2 * gutter, h, DSN_BLACK, 2, 14, DSN_CORNERS_ALL);
    if (on >= 0) w -= draw_switch(W - gutter - 16, y + h / 2, on, sel) + 12;
    int oneLine = h < two;  // a low screen: the second line goes to the right of the label
    int ty = y + (h - (sub[0] && !oneLine ? two : bodyLh)) / 2;
    text(gutter + 16, ty, w, bodyLh, label, DSN_FONT_BODY, DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD | inv);
    if (sub[0] && oneLine) {
      int lw = (int)(dsn_measure_text(label, slen(label), DSN_FONT_BODY, DSN_TEXT_BOLD) >> 16) + 16;
      text(gutter + 16 + lw, y + (h - smallLh) / 2, w - lw, smallLh, sub, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 1, inv);
    } else if (sub[0]) {
      text(gutter + 16, ty + bodyLh, w, smallLh, sub, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, inv);
    }
  }
  if (status[0]) text(gutter, y, W - 2 * gutter, smallLh, status, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 2, 0);
  hints("Back", "Select");
  dsn_refresh();
}

// The QR code of COINS_URL: version 3, error correction Q, one row per number
// with the leftmost module in bit 28. To change the URL, make a new table:
// segno.make(url, error="q", mode="byte", micro=False).matrix (Python).
#define COINS_URL "j-novel.club/user/coins"
#define QR_SIZE 29
static const uint32_t coinsQr[QR_SIZE] = {
    0x1fd13f7f, 0x10468941, 0x174ef65d, 0x174bc85d, 0x175a6f5d, 0x10527941, 0x1fd5557f, 0x00034100,
    0x0fe97a31, 0x0b1cff7d, 0x0c74b9f0, 0x0403a3fa, 0x1a58daaf, 0x17b0fadb, 0x1cd0e4a0, 0x13bfb259,
    0x0cfc2a2e, 0x148966fb, 0x13726868, 0x1515e669, 0x135ba9f5, 0x00154d1b, 0x1fd4eb50, 0x105bf71b,
    0x175609fd, 0x175ca3a0, 0x1759b3f6, 0x1059c312, 0x1fc76a14,
};

// Coins are bought on the phone: the reader only shows where.
static void show_coins(void) {
  for (;;) {
    int y = header("Get more coins", 0) + 8, w = W - 2 * gutter;
    text(gutter, y, w, bodyLh, "Scan this with your phone to buy coins on J-Novel Club.", DSN_FONT_BODY, DSN_ALIGN_LEFT, 2, 0);
    y += 2 * bodyLh + 4;
    // Whole pixels per module, with the 4 empty modules a QR code needs around it.
    int room = H - hintH - 12 - smallLh - y, m = (room < w ? room : w) / (QR_SIZE + 8);
    if (m > 12) m = 12;
    int side = m * QR_SIZE, x0 = (W - side) / 2, y0 = y + (room - side) / 2;
    for (int r = 0; r < QR_SIZE; r++)
      for (int c = 0; c < QR_SIZE; c++) {
        int from = c;
        while (c < QR_SIZE && (coinsQr[r] >> (QR_SIZE - 1 - c) & 1)) c++;
        if (c > from) dsn_fill(x0 + from * m, y0 + r * m, (c - from) * m, m, DSN_BLACK);
      }
    text(gutter, y + room, w, smallLh, COINS_URL, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, 0);
    hints("Back", "");
    dsn_refresh();
    if (DSN_EV_TYPE(wait_event()) == DSN_EV_BACK) return;
  }
}

static void set_buying(int on) {
  scopy(cfg.buy_with_coins, sizeof cfg.buy_with_coins, on ? "on" : "off", on ? 2 : 3);
}

// Turning buying on asks first; turning it off doesn't.
static void switch_buying(void) {
  int on = !buyOn();
  if (on && !cfg.email[0]) {
    set_status("Sign in to J-Novel Club first.", 0);
    return;
  }
  status[0] = 0;
  if (on && !choose("Buying with coins",
                    "Anyone holding this reader could then spend your J-Novel Coins. Each purchase still asks first. "
                    "Spent coins can't be given back from the reader.",
                    "Keep it off", "Turn on", 0)) {
    set_status("Buying with coins stays off.", 0);
    return;
  }
  set_buying(on);
  if (save_config() < 0) {
    set_buying(!on);
    set_status("Could not save config.json: nothing was changed.", 0);
  } else {
    set_status(on ? "Buying with coins is on. Open a series to buy its volumes." : "Buying with coins is off.", 0);
  }
}

// Leaving Settings: its messages stay behind, except an update to finish.
static int leave_settings(void) {
  if (!updateNote) status[0] = 0;
  return 0;
}

// Returns 1 when the library should be reloaded.
static int settings(void) {
  // The back arrow already leads to the library.
  int item = 0, items = navBar ? LEAVE : SETTINGS_ITEMS;
  status[0] = 0;
  updateNote = 0;
  for (;;) {
    int top, step;
    draw_settings(item, items, &top, &step);

    int e = wait_event(), t = DSN_EV_TYPE(e);
    if (t == DSN_EV_TAP || t == DSN_EV_LONG_PRESS) {
      int y = DSN_EV_Y(e);
      if (y < top || y >= top + items * step) continue;
      item = (y - top) / step;
      t = DSN_EV_CONFIRM;
    }
    if (t == DSN_EV_BACK) return leave_settings();
    if (t == DSN_EV_PREV && item > 0) item--;
    else if (t == DSN_EV_NEXT && item < items - 1) item++;
    else if (t == DSN_EV_CONFIRM) {
      if (item == LEAVE) return leave_settings();
      updateNote = 0;
      if (item == UPDATE) {
        if (!appVersion[0]) {
          set_status("Can't tell this app's version: its manifest.json can't be read.", 0);
          continue;
        }
        busy_back("App updates", "Asking GitHub for the latest version\xE2\x80\xA6", 0, "Stop");
        if (check_update()) offer_update();
        continue;
      }
      if (item == COINS) {
        status[0] = 0;
        show_coins();
        continue;
      }
      if (item == BUYING) {
        switch_buying();
        continue;
      }
      if (item == SIGN_IN) {
        char email[128], password[128];
        if (!ask("J-Novel Club email", email, sizeof email)) continue;
        if (!ask("J-Novel Club password", password, sizeof password)) continue;
        scopy(cfg.email, sizeof cfg.email, email, slen(email));
        scopy(cfg.password, sizeof cfg.password, password, slen(password));
        busy("Signing in", "Checking your email and password with J-Novel Club\xE2\x80\xA6", 0);
        token[0] = 0;
        if (login()) {
          if (save_config() < 0) set_status("Signed in, but config.json could not be saved.", 0);
          else set_status("Signed in as ", cfg.email);
          return 1;
        }
        load_config();  // keep the saved login when the new one fails
      } else if (item == OPTIMIZER) {
        if (!cfg.server[0]) {
          set_status("Set up the optimizer server on the reader's web page first.", 0);
        } else if (!viaServer() && !cfg.optimizer_key[0]) {
          set_status("The optimizer has no password yet. Set it on the web page.", 0);
        } else {
          apply_optimizer(!viaServer());
          if (save_config() < 0) set_status("Could not save config.json.", 0);
          else set_status(viaServer() ? "Downloads now go through the optimizer." : "Downloads now come straight from J-Novel Club.", 0);
        }
      }
    }
  }
}

// ---------------------------------------------------------------- main

static void show(int newMode, int newSkip, int newSel) {
  mode = newMode, skip = newSkip;
  load_rows();
  int n = actions() + rowCount;
  sel = newSel < 0 ? 0 : newSel >= n ? (n ? n - 1 : 0) : newSel;
}

// The library grew if J-Novel Club has a volume past the cached count; this
// holds whatever order it lists purchases in. 1 or 0, or -1 when it can't tell.
static int library_grew(void) {
  if (volCount >= MAX_VOLUMES || !cfg.email[0]) return 0;
  char url[160];
  Sb s;
  sb_init(&s, url, sizeof url);
  sb_add(&s, JNC_BASE "/app/v2/me/library?include=serie&format=json&skip=");
  sb_int(&s, volCount);
  sb_add(&s, "&limit=1");
  int r = authed_get(url, 0);
  if (r < 200 || r >= 300) return -1;
  int books = jkey(body, bodyLen, 0, "books", 5);
  return books < 0 ? -1 : jidx(body, bodyLen, books, 0) >= 0;
}

// Reading the library counts as a check, whoever asked for it.
static int library_check_due(void) {
  uint32_t last = upd.libraryAsked;
  if (builtAt > last && builtAt <= dsn_time()) last = builtAt;
  return check_due(last);
}

// New purchases are known but not read yet: later.dat holds the time of the
// library read they are missing from, so the next read ends it.
static int later_saved(void) {
  char path[128];
  unsigned char b[4];
  app_path(path, sizeof path, "later.dat");
  return builtAt && dsn_fs_read(path, slen(path), b, 4) == 4 && rd32(b) == builtAt;
}

static void save_later(void) {
  char path[128];
  unsigned char b[4];
  if (later_saved()) return;
  wr32(b, builtAt);
  app_path(path, sizeof path, "later.dat");
  dsn_fs_write(path, slen(path), b, 4);
}

static void mark_stale(void) {
  libraryStale = 1;
  save_later();
}

// New purchases were found at start: read the library now or later.
static int ask_update(void) {
  char line[220];
  Sb s;
  sb_init(&s, line, sizeof line);
  sb_add(&s, "You bought volumes since the library was last read. Reading it again takes a while for ");
  sb_int(&s, volCount);
  sb_add(&s, " volumes, and the screen doesn't respond until it ends.");
  return choose("New purchases", line, "Later", "Update now", 1);
}

static void refresh_library(void) {
  int stale = libraryStale;
  status[0] = 0;
  libraryStale = 0;
  if (build_cache()) {
    char path[128];
    app_path(path, sizeof path, "later.dat");
    dsn_fs_delete(path, slen(path));
    show(SERIES, 0, 2);
  } else {
    libraryStale = stale;
    show(mode, skip, sel);
  }
}

int main(void) {
  dsn_device_info info;
  dsn_device(&info, sizeof info);
  W = dsn_screen_width(), H = dsn_screen_height();
  hintH = info.hint_height;
  minTouch = info.min_touch, hasTouch = info.has_touch;
  navBar = hasTouch && hintH == 0;
  gutter = W > 600 ? 28 : 16;
  titleLh = dsn_line_height(DSN_FONT_TITLE);
  bodyLh = dsn_line_height(DSN_FONT_BODY);
  smallLh = dsn_line_height(DSN_FONT_SMALL);

  if (dsn_fs_app_dir(appDir, sizeof appDir) < 0) appDir[0] = 0;
  load_key();
  if (load_config()) save_config();  // plain passwords from an older version
  load_token();
  read_manifest("manifest.json", appVersion, 0);
  load_update();
  load_cache();
  limit = rows_per_screen();
  haveDestDir = dsn_fs_list(destDir, slen(destDir), resp, 4) != DSN_ERR_IO;
  int offline = 0;  // don't wait for the Wi-Fi twice
  if (cacheLoaded) {
    show(SERIES, 0, 2);
    libraryStale = later_saved();
    if (!libraryStale && library_check_due()) {
      set_status(CHECKING, 0);
      draw_list();
      int grew = library_grew();
      check_done(&upd.libraryAsked, grew >= 0);
      offline = grew < 0 && !wifiReady;
      if (seq(status, CHECKING)) status[0] = 0;
      if (grew > 0) {
        mark_stale();
        if (ask_update()) refresh_library();
      }
    }
    if (libraryStale && !status[0]) set_status("New purchases on J-Novel Club. Refresh library adds them.", 0);
  } else if (cfg.email[0] && cfg.password[0]) {
    refresh_library();
  } else {
    set_status(loginLocked ? LOCKED : "Sign in first: open Settings.", 0);
    show(SERIES, 0, 0);
  }
  if (upd.updated) {
    upd.updated = 0;
    save_update();
    set_status("The app is updated to version ", appVersion);
  } else if (appVersion[0] && check_due(upd.asked)) {
    if (offline) check_done(&upd.asked, 0);
    else weekly_update_check();
  }

  for (;;) {
    draw_list();
    int e = wait_event(), t = DSN_EV_TYPE(e), n = actions();
    if (t == DSN_EV_TAP && pager_hit(DSN_EV_X(e), DSN_EV_Y(e))) {
      t = pager_hit(DSN_EV_X(e), DSN_EV_Y(e)) < 0 ? DSN_EV_SWIPE_DOWN : DSN_EV_SWIPE_UP;
    } else if (t == DSN_EV_TAP) {
      int y = DSN_EV_Y(e), hit = -1;
      for (int i = n; i < n + rowCount; i++)
        if (y >= itemTop[i] && y < itemTop[i + 1]) hit = i;
      if (n && y >= itemTop[0] && y < itemTop[0] + actionRowHeight()) {  // the button row: by x
        int bw = (W - 2 * gutter - ACTION_GAP * (n - 1)) / n;
        hit = (DSN_EV_X(e) - gutter) / (bw + ACTION_GAP);
        if (hit < 0) hit = 0;
        if (hit >= n) hit = n - 1;
      }
      if (hit < 0) continue;
      sel = hit;
      t = DSN_EV_CONFIRM;
    }
    if (t == DSN_EV_BACK) {
      if (mode == SERIES) return 0;
      status[0] = 0;
      if (mode == BUY) show(VOLUMES, volSkip, volSel);
      else show(SERIES, seriesSkip, seriesSel);
    } else if (t == DSN_EV_PREV || t == DSN_EV_SWIPE_DOWN) {
      if (t == DSN_EV_PREV && sel > 0) sel--;
      else if (skip > 0) status[0] = 0, show(mode, skip > limit ? skip - limit : 0, n + limit - 1);
    } else if (t == DSN_EV_NEXT || t == DSN_EV_SWIPE_UP) {
      if (t == DSN_EV_NEXT && sel < n + rowCount - 1) sel++;
      else if (skip + limit < total) status[0] = 0, show(mode, skip + limit, n);
    } else if (t == DSN_EV_CONFIRM) {
      if (mode == SERIES && sel == 0) {
        if (settings()) refresh_library();
        else show(SERIES, skip, sel);
      } else if (mode == SERIES && sel == 1) {
        refresh_library();
      } else if (mode == SERIES && sel >= n && sel < n + rowCount) {
        seriesSkip = skip, seriesSel = sel, curSeries = skip + sel - n;
        status[0] = 0;
        show(VOLUMES, 0, 0);
      } else if (mode == VOLUMES && sel < n) {
        volSkip = skip, volSel = sel;
        status[0] = 0;
        if (find_unowned()) {
          show(BUY, 0, 0);
          Sb s;
          sb_init(&s, status, sizeof status);
          if (buyCount) {
            sb_int(&s, buyCount);
            sb_add(&s, buyCount == 1 ? " volume" : " volumes");
            sb_add(&s, navBar ? " you don't own. Tap one to see its price." : " you don't own. Confirm shows the price.");
          }
        } else {
          show(VOLUMES, skip, sel);
        }
      } else if (mode == VOLUMES && sel < n + rowCount) {
        Row *row = &rows[sel - n];
        if (row->onReader) open_row(row);
        else download(row);
      } else if (mode == BUY && sel < rowCount) {
        int idx = skip + sel;
        confirm_buy(idx);
        show(BUY, skip, sel);
      }
    }
  }
}
