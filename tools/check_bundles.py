r"""Opens every converted bundle without Unity: that each one is whole and for Windows, that its objects and textures add up
and that none for phones is left. And that each C# script they name exists in the game.

  python -I tools\check_bundles.py [<converted folder>] [--threads n] [--game <folder>]

Exit code 1 if one of them fails.
"""
import argparse
import collections
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import bundles  # noqa: E402
import paths  # noqa: E402



def check(folder=paths.BUNDLES, threads=4, game=None):
    names = {(folder / n).as_posix(): n for n in sorted(paths.walk(folder).keys() - bundles.Store.OWN)}
    r = subprocess.run([str(paths.CONVERTER), "--check", str(threads)], input="".join(f + "\n" for f in names), capture_output=True, text=True, encoding="utf-8")
    if r.returncode:
        raise paths.Stop(f"converter.exe ended with {r.returncode}")
    rows = sorted((names[f], state, detail) for state, f, detail in (x.split("\t") for x in r.stdout.splitlines()))
    count, users = collections.Counter(state for _, state, _ in rows), collections.defaultdict(list)
    for n, state, detail in rows:
        if state == "ok":
            for script in detail.split("; ", 2)[2].split(" ")[1:]:
                users[script].append(n)
    print(f"{len(rows)} bundles:", ", ".join(f"{k} {v}" for k, v in count.most_common()))
    if game:
        r = subprocess.run([str(paths.PATCHER), "--scripts", str(game / "AzurLane_Data/Managed")], input="\n".join(users), capture_output=True, text=True, encoding="utf-8", check=True)
        lost = r.stdout.split()
        print(f"{len(users)} C# scripts named; {len(lost)} are not in the game", *(f"{s}: {len(users[s])} bundles, {users[s][:3]}" for s in lost), sep="\n  ")
    failed = [(n, d) for n, state, d in rows if state == "fail"]
    print(f"{len(failed)} failed", *(f"{n}: {d}" for n, d in failed[:40]), sep="\n  ")
    return len(failed) + (len(rows) != len(names))


def main(argv=None):
    p = argparse.ArgumentParser(description="Opens every converted bundle, without Unity.")
    p.add_argument("folder", type=Path, nargs="?", default=paths.BUNDLES)
    p.add_argument("--threads", type=int, default=min(os.cpu_count() or 4, 8))
    p.add_argument("--game", type=Path)
    a = p.parse_args(argv)
    return 1 if check(a.folder, a.threads, a.game) else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except paths.Stop as x:
        raise SystemExit(str(x)) from None
