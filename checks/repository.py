r"""What may be in this repository, and what may not: nothing of the game, of Unity or of Live2D, nothing of anybody's PC.

  python -I checks\repository.py

It looks at the files git has. The programs in third_party\ are free ones, and Mono's have to be the ones of their list.
"""
import hashlib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
YOURS = ("downloads/", "client/", "server/", "build/", "bin/", "game/")
PICTURES = (".png", ".ico")
LIMIT = 8_000_000
# how the files of the game begin: bundles, its Lua, its sounds and videos, an APK or OBB, a library of Android
GAME = {b"UnityFS": "a Unity bundle", b"UnityWeb": "a Unity bundle", b"UnityRaw": "a Unity bundle", b"\x1bLJ": "compiled Lua", b"@UTF": "a CRIWARE file",
        b"AFS2": "a CRIWARE file", b"CRID": "a CRIWARE video", b"HCA\0": "a CRIWARE sound", b"PK\x03\x04": "a package", b"\x7fELF": "a library of Android"}
SOMEBODY = re.compile(r"[A-Za-z]:[\\/]+Users[\\/]+(?!Public\b|<|%|\$|\.\.\.)\w+", re.I)
LINK = re.compile(r"\]\(([^)\s]+)\)")


def tracked():
    out = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z", "--cached", "--others", "--exclude-standard"], capture_output=True, check=True).stdout.decode()
    return sorted(n for n in out.split("\0") if n and (ROOT / n).is_file())


def anchors(text):
    """The titles of a page, as GitHub turns them into links."""
    titles = re.findall(r"^#+\s+(.+?)\s*$", re.sub(r"^```.*?^```", "", text, flags=re.M | re.S), re.M)
    return {re.sub(r"[^\w\- ]", "", re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", t).lower()).replace(" ", "-") for t in titles}


def look(name, data):
    theirs = name.startswith("third_party/")
    if name.startswith(YOURS) or name == "Azur Lane.exe":
        yield "belongs to an installation, not to git"
    if len(data) > LIMIT:
        yield f"{len(data) / 1e6:.1f} MB"
    for start, what in GAME.items():
        if data.startswith(start):
            yield f"it is {what}"
    if theirs:
        return
    if b"\0" in data[:8192]:
        if not name.endswith(PICTURES):
            yield "a program or a data file, outside third_party"
        return
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        yield "not UTF-8"
        return
    if name.endswith(".sh"):
        yield "a shell script: whoever installs this has no shell to run it"
    for m in SOMEBODY.finditer(text):
        yield f"the folder of a person: {m[0]}"
    if name.endswith(".md"):
        for link in LINK.findall(re.sub(r"^```.*?^```", "", text, flags=re.M | re.S)):
            if re.match(r"[a-z]+:", link):
                continue
            file, _, title = link.partition("#")
            page = (ROOT / name).parent / file if file else ROOT / name
            if not page.exists():
                yield f"a link to nothing: {link}"
            elif title and page.suffix == ".md" and title not in anchors(page.read_text(encoding="utf-8")):
                yield f"a link to a title that isn't there: {link}"


def mono():
    folder = ROOT / "third_party/mono"
    listed = dict(reversed(x.split(maxsplit=1)) for x in (folder / "SHA256SUMS").read_text(encoding="utf-8").splitlines() if x.strip())
    listed = {n.lstrip("*"): s for n, s in listed.items()}
    have = {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in folder.glob("*.dll")}
    for n in sorted(listed.keys() | have.keys()):
        if listed.get(n) != have.get(n):
            yield f"third_party/mono/{n}: not the one of SHA256SUMS"


def main():
    names = tracked()
    wrong = [f"{n}: {w}" for n in names for w in look(n, (ROOT / n).read_bytes())] + list(mono())
    print("\n".join(wrong) if wrong else f"{len(names)} files, nothing that shouldn't be here")
    return bool(wrong)


if __name__ == "__main__":
    sys.exit(main())
