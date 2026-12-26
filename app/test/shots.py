"""A small, realistic library for README screenshots (see screenshots.sh).

usage: python3 shots.py <net_root> <fs_root> [new]   ("new": one more purchase)
"""
import io, json, os, sys, zipfile

net, fs = sys.argv[1], sys.argv[2]
JNC = os.path.join(net, "labs.j-novel.club", "app", "v2")


def write(path, data, status=None):
    if path.startswith(net):  # the runner's file name for a URL: '?' as %3F
        path = net + path[len(net):].replace("?", "%3F")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())
    if status:
        with open(path + ".status", "w") as f:
            f.write(str(status))


def epub():
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip", compress_type=zipfile.ZIP_STORED)
    return b.getvalue()


def slug(t):
    return "".join(c if c.isalnum() else "-" for c in t.lower())


SERIES = [  # title, owned volume numbers, first release year
    ("Ascendance of a Bookworm: Part 1", [1, 2, 3], 2019),
    ("Arifureta: From Commonplace to World's Strongest", [1, 2, 3, 4, 5, 6], 2017),
    ("How a Realist Hero Rebuilt the Kingdom", [1, 2, 3, 4], 2016),
    ("I Shall Survive Using Potions!", [1, 2, 3], 2019),
    ("My Next Life as a Villainess: All Routes Lead to Doom!", [1, 2], 2018),
    ("Sorcerous Stabber Orphen", [1], 2020),
]
if len(sys.argv) > 3:
    SERIES[5] = ("Sorcerous Stabber Orphen", [1, 2], 2020)
books = []
for s_title, owned, year in SERIES:
    for n in owned:
        books.append({
            "volume": {"id": f"{slug(s_title)[:20]}-v{n}", "title": f"{s_title} Volume {n}", "number": n,
                       "publishing": f"{year + (n - 1) // 3}-{(n - 1) % 3 * 4 + 2:02d}-15T00:00:00Z"},
            "serie": {"title": s_title, "slug": slug(s_title)},
            "status": "OWNED", "purchased": "2026-01-01T00:00:00Z"})
books.reverse()
write(os.path.join(JNC, "auth", "login?format=json"), json.dumps({"id": "tok", "ttl": "PT1H"}))
for limit in (1, 2, 4, 8):
    for skip in range(0, len(books) + 2):
        write(os.path.join(JNC, "me", f"library?include=serie&format=json&skip={skip}&limit={limit}"),
              json.dumps({"books": books[skip:skip + limit],
                          "pagination": {"lastPage": skip + limit >= len(books)}}))
for b in books:
    vid = b["volume"]["id"]
    write(os.path.join(JNC, "me", "library", "volume", f"{vid}?include=serie&format=json"), json.dumps(b))
    write(os.path.join(JNC, "me", "library", "volume", f"{vid}?format=json"),
          json.dumps({"downloads": [{"type": "EPUB", "link": f"https://dl.test/{vid}.epub"}]}))
    write(os.path.join(net, "dl.test", f"{vid}.epub"), epub())

# I Shall Survive Using Potions!: 10 volumes, the last one not out yet.
p = "I Shall Survive Using Potions!"
vols = []
for n in range(1, 11):
    vid = f"{slug(p)[:20]}-v{n}"
    vols.append({"volume": {"id": vid, "slug": f"potions-v{n}", "title": f"{p} Volume {n}", "number": n,
                            "publishing": "2027-03-15T00:00:00Z" if n == 10 else f"{2019 + n // 3}-0{n % 9 + 1}-15T00:00:00Z"}})
    write(os.path.join(JNC, "volumes", f"potions-v{n}", "price?format=json"), json.dumps({"coins": 799}))
write(os.path.join(JNC, "series", slug(p), "aggregate?format=json"), json.dumps({"series": {"title": p}, "volumes": vols}))
write(os.path.join(JNC, "me?format=json"), json.dumps({"coins": 1598}))

write(os.path.join(fs, "app", "config.json"), json.dumps({
    "email": "reader@example.com", "password": "pw", "server": "", "optimizer_key": "", "use_server": "off",
    "buy_with_coins": "on"}))
write(os.path.join(fs, "app", "manifest.json"), json.dumps({"version": "2.1.0", "app_api": 1}))
if os.environ.get("RELEASE"):  # a newer version on GitHub
    write(os.path.join(net, "github.com", "meguminnet", "J-Novel-Crosspoint-Plugin", "releases", "latest", "download",
                       "manifest.json"), json.dumps({"version": os.environ["RELEASE"], "app_api": 1}))
os.makedirs(os.path.join(fs, "J-Novel Club"), exist_ok=True)
for b in books:
    if b["volume"]["number"] <= 2 and "Arifureta" in b["volume"]["title"]:
        name = b["volume"]["title"].replace(":", " -")
        write(os.path.join(fs, "J-Novel Club", name + ".epub"), epub())
