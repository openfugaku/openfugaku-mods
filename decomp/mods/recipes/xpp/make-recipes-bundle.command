#!/usr/bin/env python3
"""make-recipes-bundle.command: build FUJIMOD/RECIPES.JSN, the one file the X100F reads its recipes from.

  Double-click in Finder: uses the SD card's FUJIMOD folder (the one card mounted in /Volumes).
  Terminal:  python3 make-recipes-bundle.command /Volumes/CARD/FUJIMOD

The X70 recipe files in FUJIMOD/RECIPES/*.JSN stay the source (the X70 reads them, unchanged). The
X100F reads only FUJIMOD/RECIPES.JSN: a JSON array of {"file": "NAME.JSN", "recipe": {...}} entries,
each recipe exactly the X70 file's object.

Run it again after you add, change or delete recipe files on a computer, and after using the X100F
(it saves into RECIPES.JSN). Before rebuilding, it copies the X100F's work back into the folder:
  "state": "changed" / "new"  -> written to FUJIMOD/RECIPES/NAME.JSN (the X70 sees it too);
  "state": "deleted"          -> the file is moved to FUJIMOD/RECIPES-DELETED/ (never erased).
Only 8.3 names ending in .JSN, at most 2048 bytes, are bundled; macOS "._" files are skipped.

CARD FILMS: the X70 film files in FUJIMOD/FILMS/NNN*.JSN (NNN 200..215, at most 4095 bytes) go into the same file,
first and in file-ID order, as {"file": "NNNXXXXX.JSN", "film": {...}} entries, each film exactly the X70 file's object.
The X100F loads the lowest six. The camera never changes them; the folder stays the source.
"""
import glob
import json
import os
import shutil
import sys

MAX_RECIPES = 72
MAX_FILE = 2048
MAX_BUNDLE = 65534            # the camera's buffer (64 KiB) less the terminator
MAX_FILM = 4095               # the X70's film text size less the terminator
MAX_FILMS = 6                 # card films the X100F loads (x100f-212.h XPP_FILM_CARDS)
OK_NAME = set("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_~$!#%&@()-")


def eight_three(name):
    up = name.upper()
    if not up.endswith(".JSN"):
        return None
    base = up[:-4]
    if not 1 <= len(base) <= 8 or any(c not in OK_NAME for c in base):
        return None
    return up


def find_fujimod():
    if len(sys.argv) > 1:
        return sys.argv[1]
    hits = [d for d in glob.glob("/Volumes/*/FUJIMOD") if os.path.isdir(d)]
    if len(hits) != 1:
        print("Found %d card FUJIMOD folders in /Volumes. Insert exactly one card, or pass the folder:" % len(hits))
        print("  python3 make-recipes-bundle.command /Volumes/CARD/FUJIMOD")
        sys.exit(1)
    return hits[0]


def write_recipe(path, recipe):
    tmp = path + ".new"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(json.dumps(recipe, indent=2, ensure_ascii=False) + "\n")
    os.replace(tmp, path)


def sync_back(fujimod, folder):
    bundle = os.path.join(fujimod, "RECIPES.JSN")
    if not os.path.exists(bundle):
        return
    try:
        with open(bundle, encoding="utf-8") as f:
            entries = json.load(f)
    except (ValueError, UnicodeDecodeError) as e:
        print("RECIPES.JSN is not valid JSON (%s); camera changes in it are NOT copied back." % e)
        keep = bundle + ".bad"
        shutil.copyfile(bundle, keep)
        print("  A copy is kept as %s." % keep)
        return
    if not isinstance(entries, list):
        return
    written = moved = 0
    for e in entries:
        if not isinstance(e, dict):
            continue
        name = eight_three(str(e.get("file", "")))
        state = e.get("state")
        if not name or state not in ("changed", "new", "deleted"):
            continue
        path = os.path.join(folder, name)
        if state == "deleted":
            if os.path.exists(path):
                gone = os.path.join(fujimod, "RECIPES-DELETED")
                os.makedirs(gone, exist_ok=True)
                shutil.move(path, os.path.join(gone, name))
                moved += 1
        elif isinstance(e.get("recipe"), dict):
            write_recipe(path, e["recipe"])
            written += 1
    if written or moved:
        print("From the X100F: %d recipe file(s) written, %d moved to RECIPES-DELETED." % (written, moved))


def film_entries(fujimod, skipped):
    """FUJIMOD/FILMS/NNN*.JSN (NNN 200..215), lowest IDs first; one file per ID (a second one is skipped)."""
    folder = os.path.join(fujimod, "FILMS")
    out, ids = [], set()
    for n in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        path = os.path.join(folder, n)
        if n.startswith("._") or not os.path.isfile(path):
            continue
        name = eight_three(n)
        if not name or not name[:3].isdigit() or not 200 <= int(name[:3]) <= 215:
            if n.upper().endswith(".JSN"):
                skipped.append("FILMS/" + n + " (not an NNN*.JSN film name, NNN 200..215)")
            continue
        if int(name[:3]) in ids:
            skipped.append("FILMS/" + n + " (a second film with ID %s)" % name[:3])
            continue
        if os.path.getsize(path) > MAX_FILM:
            skipped.append("FILMS/" + n + " (over %d bytes)" % MAX_FILM)
            continue
        try:
            with open(path, encoding="utf-8") as f:
                film = json.load(f)
        except (ValueError, UnicodeDecodeError):
            skipped.append("FILMS/" + n + " (not valid JSON)")
            continue
        if not isinstance(film, dict):
            skipped.append("FILMS/" + n + " (not a film object)")
            continue
        ids.add(int(name[:3]))
        out.append({"file": name, "film": film})
    if len(out) > MAX_FILMS:
        print("Note: the X100F loads the first %d of %d card films." % (MAX_FILMS, len(out)))
    return out


def build(fujimod, folder):
    entries, skipped = [], []
    names = sorted(os.listdir(folder)) if os.path.isdir(folder) else []
    seen = set()
    for n in names:
        path = os.path.join(folder, n)
        if n.startswith("._") or not os.path.isfile(path):
            continue
        name = eight_three(n)
        if not name:
            if n.upper().endswith(".JSN"):
                skipped.append(n + " (not an 8.3 name)")
            continue
        if name in seen:
            continue
        if os.path.getsize(path) > MAX_FILE:
            skipped.append(n + " (over 2048 bytes)")
            continue
        try:
            with open(path, encoding="utf-8") as f:
                recipe = json.load(f)
        except (ValueError, UnicodeDecodeError):
            skipped.append(n + " (not valid JSON)")
            continue
        if not isinstance(recipe, dict):
            skipped.append(n + " (not a recipe object)")
            continue
        seen.add(name)
        entries.append({"file": name, "recipe": recipe})
    if len(entries) > MAX_RECIPES:
        print("Note: the camera reads the first %d of %d recipes." % (MAX_RECIPES, len(entries)))
        entries = entries[:MAX_RECIPES]
    films = film_entries(fujimod, skipped)
    recipe_count = len(entries)
    entries = films + entries         # films first: recipes that name a card film find it loaded
    text = "[" + ",\n".join(json.dumps(e, ensure_ascii=False, separators=(",", ":")) for e in entries) + "]\n"
    data = text.encode("utf-8")
    if len(data) > MAX_BUNDLE:
        print("RECIPES.JSN would be %d bytes; the camera holds %d. Remove some recipes or long descriptions." % (len(data), MAX_BUNDLE))
        sys.exit(1)
    out = os.path.join(fujimod, "RECIPES.JSN")
    with open(out + ".new", "wb") as f:
        f.write(data)
    os.replace(out + ".new", out)
    print("Wrote %s: %d recipes, %d card films, %d bytes (room for %d more bytes)." %
          (out, recipe_count, len(films), len(data), MAX_BUNDLE - len(data)))
    for s in skipped:
        print("Skipped:", s)


def main():
    fujimod = find_fujimod()
    if not os.path.isdir(fujimod):
        print("No such folder:", fujimod)
        sys.exit(1)
    folder = os.path.join(fujimod, "RECIPES")
    sync_back(fujimod, folder)
    build(fujimod, folder)


if __name__ == "__main__":
    main()
