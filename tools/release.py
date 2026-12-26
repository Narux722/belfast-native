r"""Puts a release together: what the last commit has, what this project compiles, and python.org's Python, in one .zip that is unpacked
where the game is going to be. For whoever publishes; docs\DEVELOPING.md says what goes before.

  python -I tools\release.py <version> [--out <folder>]

It refuses to include anything that isn't on its list: nothing of the game, of Unity or of Live2D can slip in. The same
files always give the same .zip. Beside it, SHA256SUMS.txt, with the sum of the .zip and of each program.
"""
import argparse
import hashlib
import io
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import game  # noqa: E402
import paths  # noqa: E402
import versions  # noqa: E402
from paths import Stop, shown  # noqa: E402

FOREIGN = ("downloads/", "client/", "server/", "build/", "game/")


def contents():
    """name in the .zip -> its bytes."""
    root = paths.ROOT
    if pending := subprocess.run(["git", "-C", str(root), "status", "--porcelain"], capture_output=True, check=True).stdout.decode().splitlines():
        raise Stop(f"there are changes without a commit, and a release is made from one: {pending[:5]}")
    # from the commit and not from the folder, whose line endings can be others
    tree = subprocess.run(["git", "-C", str(root), "archive", "--format=tar", "HEAD"], capture_output=True, check=True).stdout
    with tarfile.open(fileobj=io.BytesIO(tree)) as t:
        files = {m.name: t.extractfile(m).read() for m in t if m.isfile()}
    if bad := [n for n in files if n.startswith((*FOREIGN, "bin/"))]:
        raise Stop(f"git has files that are never published: {bad[:5]}")
    ours = [*game.compiled(), root / "Azur Lane.exe"]
    if missing := [shown(f) for f in ours if not f.is_file()]:
        raise Stop("not compiled: " + ", ".join(missing))
    files.update({f.relative_to(root).as_posix(): f.read_bytes() for f in ours})
    python = paths.DOWNLOADS / versions.PYTHON["file"]
    if not python.is_file() or hashlib.sha256(python.read_bytes()).hexdigest() != versions.PYTHON["sha256"]:
        raise Stop(f"{shown(python)} is missing, or isn't the expected one: {versions.PYTHON['url']}")
    with zipfile.ZipFile(python) as z:
        files.update({"bin/python/" + n: z.read(n) for n in z.namelist()})
    return files


def sum_of(b):
    return hashlib.sha256(b).hexdigest()


def main():
    p = argparse.ArgumentParser(description="Puts a release together.")
    p.add_argument("version", help="for example v2027.01.0")
    p.add_argument("--out", type=Path, default=paths.BUILD / "release")
    a = p.parse_args()
    files = contents()
    a.out.mkdir(parents=True, exist_ok=True)
    package = a.out / f"belfast-native-{a.version}.zip"
    with zipfile.ZipFile(package, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for n, b in sorted(files.items()):
            i = zipfile.ZipInfo(n)  # with its fixed date
            i.compress_type, i.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            z.writestr(i, b)
    programs = {Path(n).name: b for n, b in files.items() if n == "Azur Lane.exe" or n.startswith("bin/") and "/" not in n[4:]}
    sums = {package.name: package.read_bytes(), **dict(sorted(programs.items()))}
    paths.write(a.out / "SHA256SUMS.txt", "".join(f"{sum_of(b)}  {n}\n" for n, b in sums.items()).encode())
    print(f"{package}: {len(files)} files, {package.stat().st_size / 1e6:.1f} MB")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        raise SystemExit(str(x)) from None
