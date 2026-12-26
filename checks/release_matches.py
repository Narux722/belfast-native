r"""Whether a published release is what this code gives: its .zip against the files of git and the programs compiled here.

  python -I checks\release_matches.py <the .zip> <SHA256SUMS.txt>

Run it on the commit of the release, after building it (tools\build_native.py, build_managed.py patcher, build_launcher.py).
Three libraries can't be compiled without the game's own files, which are never here: it names them.
"""
import hashlib
import subprocess
import sys
import urllib.request
import zipfile
import io
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import versions  # noqa: E402

NEED_THE_GAME = {"bin/Native.dll", "bin/Sound.dll", "bin/Yongshi.BLRP.Editor.dll"}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def python_org():
    with urllib.request.urlopen(versions.PYTHON["url"], timeout=60) as r:
        b = r.read()
    if sha(b) != versions.PYTHON["sha256"]:
        raise SystemExit("python.org gave another Python")
    with zipfile.ZipFile(io.BytesIO(b)) as z:
        return {"bin/python/" + n: z.read(n) for n in z.namelist()}


def main(package, sums):
    package = Path(package)
    listed = {n: s for s, n in (x.split("  ", 1) for x in Path(sums).read_text(encoding="utf-8").splitlines() if x)}
    wrong = [] if listed.get(package.name) == sha(package.read_bytes()) else [f"{package.name}: not the one of {Path(sums).name}"]
    with zipfile.ZipFile(package) as z:
        given = {n: z.read(n) for n in z.namelist()}
    names = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z"], capture_output=True, check=True).stdout.decode().split("\0")
    ours = {n: (ROOT / n).read_bytes() for n in names if n} | python_org()
    compiled = [f for f in (ROOT / "bin").iterdir() if f.is_file() and f.suffix in (".exe", ".dll")] + [ROOT / "Azur Lane.exe"]
    ours |= {n: f.read_bytes() for f in compiled if (n := f.relative_to(ROOT).as_posix()) not in NEED_THE_GAME}
    for n in sorted(ours.keys() | given.keys()):
        if n in NEED_THE_GAME:
            print(f"not compared, it needs the game's files to compile: {n}  {sha(given[n]) if n in given else '(missing)'}")
            if n not in given:
                wrong.append(f"{n}: not in the .zip")
        elif n not in given:
            wrong.append(f"{n}: not in the .zip")
        elif n not in ours:
            wrong.append(f"{n}: nothing here gives it")
        elif ours[n] != given[n]:
            wrong.append(f"{n}: different ({sha(ours[n])[:16]} here, {sha(given[n])[:16]} in the .zip)")
    print("\n".join(wrong) if wrong else f"{package.name}: its {len(given) - len(NEED_THE_GAME)} other files are the ones this code gives")
    return bool(wrong)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
