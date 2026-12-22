r"""The sum of each base piece: what isn't made here, but by Unity, Live2D or the game. If one isn't the expected one, the
game isn't built: the patches are made for exactly these files.

  python -I tools\sums.py            compares with sums.txt; exit code 1 if something doesn't match
  python -I tools\sums.py --write    a new version of the game or of Unity: writes the ones there are
"""
import hashlib
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import paths  # noqa: E402

LIST = Path(__file__).with_name("sums.txt")
PIECES = (paths.UNITY, paths.LIVE2D, paths.DLL_BASE, paths.DLL_HOTFIX, paths.APK_DATA)


def measured(pieces=PIECES):
    files = [f for p in pieces if p.is_dir() for f in sorted(p.rglob("*")) if f.is_file()]
    with ThreadPoolExecutor(8) as pool:
        sums = pool.map(lambda f: hashlib.sha256(f.read_bytes()).hexdigest(), files)
        return {f.relative_to(paths.ROOT).as_posix(): s for f, s in zip(files, sums)}


def expected():
    return {r[66:]: r[:64] for r in LIST.read_text(encoding="utf-8").splitlines()}


def wrong(pieces=PIECES):
    """What doesn't match, each with its reason."""
    there = measured(pieces)
    folders = tuple(p.relative_to(paths.ROOT).as_posix() + "/" for p in pieces)
    due = {f: s for f, s in expected().items() if f.startswith(folders)}
    return [f"{f}: {'missing' if f not in there else 'not expected' if f not in due else 'it is another one'}"
            for f in sorted(due.keys() | there.keys()) if due.get(f) != there.get(f)]


def main():
    if "--write" in sys.argv:
        there = measured()
        LIST.write_text("".join(f"{s} *{f}\n" for f, s in there.items()), encoding="utf-8", newline="\n")
        print(len(there), "pieces written")
        return 0
    bad = wrong()
    print(f"{len(expected())} base pieces, {len(bad)} wrong", *bad[:20], sep="\n  ")
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
