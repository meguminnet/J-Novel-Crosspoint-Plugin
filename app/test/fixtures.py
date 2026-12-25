"""Writes a fake J-Novel Club (and SD card) for the dessen desktop runner.

usage: python3 fixtures.py <net_root> <fs_root> [optimizer]
"""
import json, os, sys, zipfile, io

net, fs = sys.argv[1], sys.argv[2]
optimizer = len(sys.argv) > 3
JNC = os.path.join(net, "labs.j-novel.club", "app", "v2")


def write(path, data, status=None):
    if path.startswith(net):  # the runner's file name for a URL: '?' and the like as %XX
        path = net + "".join("%%%02X" % ord(c) if c in '\\:*?"<>|' else c for c in path[len(net):])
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
        z.writestr("META-INF/container.xml", "<container/>")
    return b.getvalue()


# JNC_BOOKS adds books past the first 25, spread over 40 more series, for big-library tests.
count = int(os.environ.get("JNC_BOOKS", "25"))
books = []
for i in range(count):
    part, num = i // 5 + 1, i % 5 + 1
    title = f"Ascendance of a Bookworm: Part {part} Volume {num}"
    serie = {"title": f"Ascendance of a Bookworm: Part {part}"}
    if i >= 25:
        k, num = (i * 7) % 40, (i - 25) // 40 + 1
        serie = {"title": f"Big Series {k:02d}"}
        title = f"Big Series {k:02d} Volume {num}"
    if i == 1:
        title = "Héros “Quoted” \u2019s: Vol/2"  # escapes, UTF-8 and FAT-illegal characters
        serie = {"title": "Héros “Quoted”"}
    book = {
        "volume": {"id": f"vol{i:02d}", "title": title, "shortTitle": f"Short {i}",
                   **({} if i == 2 else {"publishing": "2099-06-01T00:00:00Z" if i == 3 else f"2021-03-{i % 28 + 1:02d}T00:00:00Z"}),
                   "description": "x" * (5000 if os.environ.get("BIG_BOOKS") else 400), "number": num},
        "serie": serie,
        "status": "PREORDER" if i == 3 else "OWNED",
        "purchased": f"2026-01-{i + 1:02d}T00:00:00Z",
    }
    if i == 24:
        del book["serie"]  # no series: the name comes from the title
    books.append(book)
# J-Novel Club's own order is not by series: newest purchase first here.
books.reverse()

write(os.path.join(JNC, "auth", "login?format=json"), json.dumps({"id": "tok123", "ttl": "PT1H"}))
for limit in (1, 2, 4, 8):
    for skip in range(0, count + 5):
        page = books[skip:skip + limit]
        write(os.path.join(JNC, "me", f"library?include=serie&format=json&skip={skip}&limit={limit}"),
              json.dumps({"books": page, "pagination": {"limit": limit, "skip": skip,
                                                        "lastPage": skip + limit >= len(books)}}))
for b in books:
    vid = b["volume"]["id"]
    link = f"https://dl.test/{vid}.epub" if vid != "vol04" else "/file/not-an-epub"
    downloads = [{"type": "PDF", "link": "https://dl.test/x.pdf"}, {"type": "EPUB", "link": link}]
    if b["status"] == "PREORDER":
        downloads = []
    write(os.path.join(JNC, "me", "library", "volume", f"{vid}?format=json"), json.dumps({"downloads": downloads}))
    slug = "".join(c if c.isalnum() else "-" for c in b.get("serie", {}).get("title", "none").lower())
    write(os.path.join(JNC, "me", "library", "volume", f"{vid}?include=serie&format=json"),
          json.dumps({"volume": b["volume"], "serie": {"slug": slug}, "downloads": downloads}))
    write(os.path.join(net, "dl.test", f"{vid}.epub"), epub())
write(os.path.join(net, "labs.j-novel.club", "file", "not-an-epub"), "<html>nope</html>")

# Buying: Part 1 has volumes 1-7 at J-Novel Club; the library holds 1, 3, 4 and 5
# (vol00, vol02, vol03, vol04). Long parts push the answer past several of the
# app's read windows, so volume 7 sits near the end.
def part(v, k):
    return {"id": f"part{v}-{k}", "title": f"Part {k}", "volume": None if k % 2 else 3,
            "description": "p" * 1500 + '"volume":{"id":"fake","title":"Fake"}'}
agg_vols = []
owned_ids = {1: "vol00", 3: "vol02", 4: "vol03", 5: "vol04"}
for num in range(1, 8):
    vid = owned_ids.get(num, f"p1v{num}")
    agg_vols.append({"volume": {"id": vid, "slug": f"bookworm-p1-v{num}",
                                "title": f"Ascendance of a Bookworm: Part 1 Volume {num}", "number": num,
                                "publishing": "2099-01-01T00:00:00Z" if num == 7 else f"2020-0{num}-01T00:00:00Z",
                                "description": "d" * 800},
                     "parts": [part(num, k) for k in range(1, 6)]})
agg = {"series": {"id": "s1", "slug": "ascendance-of-a-bookworm--part-1", "title": "Ascendance of a Bookworm: Part 1",
                  "description": "s" * 2000},
       "volumes": agg_vols}
write(os.path.join(JNC, "series", "ascendance-of-a-bookworm--part-1", "aggregate?format=json"), json.dumps(agg))
for num in (2, 6, 7):
    vid = f"p1v{num}"
    write(os.path.join(JNC, "volumes", f"bookworm-p1-v{num}", "price?format=json"), json.dumps({"coins": 799}))
    write(os.path.join(JNC, "me", "coins", "redeem", f"{vid}?format=json"), "", status=204)
    write(os.path.join(JNC, "me", "library", "volume", f"{vid}?format=json"),
          json.dumps({"downloads": [{"type": "EPUB", "link": f"https://dl.test/{vid}.epub"}]}))
    write(os.path.join(net, "dl.test", f"{vid}.epub"), epub())
write(os.path.join(JNC, "me?format=json"), json.dumps({"id": "u1", "coins": int(os.environ.get("JNC_COINS", "1000"))}))

cfg = {"email": "me@example.com", "password": "pw", "server": "", "optimizer_key": "",
       "use_server": "off", "api_base": "https://labs.j-novel.club", "server_key": ""}
if optimizer:  # an optimizer that is down: downloads must fall back to J-Novel Club
    cfg.update(server="https://opt.test", optimizer_key="k", use_server="on", api_base="https://opt.test",
               server_key="k")
if os.environ.get("BUY"):
    cfg["buy_with_coins"] = "on"
write(os.path.join(fs, "app", "config.json"), json.dumps(cfg))
# Already on the card, under the name the old catalog used.
write(os.path.join(fs, "J-Novel Club", "Ascendance of a Bookworm_ Part 1 Volume 1.epub"), epub())
