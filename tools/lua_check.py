r"""Tells when the game changed a function of its Lua that src\lua replaces, wraps or uses: what fingerprints.json is for
the C#. Only for development, after a new version of the game or of the client pack: ours may no longer fit.

  python tools\lua_check.py                compares with lua_check.json; ends with 1 if any changed. New ones are added
  python tools\lua_check.py --accept       after looking at them: writes down today's
  python tools\lua_check.py --source <folder>    where the game's Lua is, decompiled; build\lua-source if it isn't said
  python tools\lua_check.py --mods <folder>      scripts that go on top of those, under the same paths: the client pack's

The repository doesn't have the game's Lua nor a way to get it: without it, this says so and ends well.

It looks at every function named like something one of our files names, in the script of every class that file names and
in those of the classes it inherits from. A script is called like its class (view/battle/battlescene.lua).
"""
import argparse
import hashlib
import json
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OURS, SOURCE, LIST = ROOT / "src/lua", ROOT / "build/lua-source", Path(__file__).with_suffix(".json")
TABLES = ("sharecfg", "gamecfg", "framework/tolua")  # no classes there


def scripts(*folders):
    """script -> its file. The first folder that has it wins. Decompilers add their own .lua to the script's."""
    r = {}
    for folder in folders:
        for here, inside, files in os.walk(folder):
            short = Path(here).relative_to(folder).as_posix()
            if short.startswith(TABLES):
                inside[:] = []
                continue
            for f in files:
                if f.endswith(".lua"):
                    name = f.removesuffix(".lua").removesuffix(".lua") + ".lua"
                    r.setdefault(("" if short == "." else short + "/") + name, Path(here, f))
    return r


def functions(text):
    """name -> fingerprint. The names a decompiler invents carry the number of the function: that it shifts isn't a change."""
    text = re.sub(r"\b(arg|var|iter)_\d+_(\d+)", r"\1_\2", text)
    return {m[1]: hashlib.sha256(m[0].encode()).hexdigest()[:16] for m in re.finditer(r"^(?:local )?function (?:[\w.]+[.:])?(\w+)\(.*?^end$", text, re.M | re.S)}


def fingerprints(source=SOURCE, mods=None):
    """"script: function" -> its fingerprint and which of our files name it."""
    files, classes, r, read = scripts(*([mods] if mods else []), source), {}, {}, {}
    for s in files:
        classes.setdefault(Path(s).stem, []).append(s)

    def text(s):
        if s not in read:
            read[s] = files[s].read_text(encoding="utf-8-sig").replace("\r\n", "\n")
        return read[s]

    def lineage(s):
        while s:
            yield s
            parent = re.search(r'class\("[^"]+", import\("(?:.*[./])?(\w+)"\)', text(s))
            s = parent and classes.get(parent[1].lower(), [None])[0]

    for f in sorted(OURS.glob("*.lua")):
        named = set(re.findall(r"[A-Za-z_]\w+", re.sub(r"--.*", "", f.read_text(encoding="utf-8"))))
        # the game's loose functions are in main and in its helpers
        for name in sorted(n for n in named if n[0].isupper()) + ["main", "m02"]:
            for s in {x for s in classes.get(name.lower(), []) for x in lineage(s)}:
                for n, h in functions(text(s)).items():
                    if n in named and f.name not in (who := r.setdefault(f"{s}: {n}", {"fingerprint": h, "in": []})["in"]):
                        who.append(f.name)
    return r


def changed(now, before):
    """The ones that are different from what was written down. One that is gone and that ours still names is a change too."""
    ours = {f.name: f.read_text(encoding="utf-8") for f in OURS.glob("*.lua")}
    r = [f"{n} (src/lua/{', '.join(x['in'])})" for n, x in before.items() if n in now and now[n]["fingerprint"] != x["fingerprint"]]
    r += [f"{n}, which is gone (src/lua/{', '.join(x['in'])})" for n, x in before.items()
          if n not in now and any(re.search(rf"\b{n.split(': ')[1]}\b", ours.get(f, "")) and re.search(rf"\b{Path(n.split(':')[0]).stem}\b", ours.get(f, ""), re.I) for f in x["in"])]
    return r


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--source", type=Path, default=SOURCE)
    p.add_argument("--mods", type=Path)
    p.add_argument("--accept", action="store_true")
    a = p.parse_args()
    for s in (sys.stdout, sys.stderr):
        s.reconfigure(encoding="utf-8")
    if "main.lua" not in scripts(a.source):
        print(f"the game's decompiled Lua isn't in {a.source}: its functions are not checked")
        return 0
    now, before = fingerprints(a.source, a.mods), json.loads(LIST.read_text(encoding="utf-8")) if LIST.is_file() else {}
    different = changed(now, before)
    if different and not a.accept:
        print(*(f"CHANGED the original of {x}" for x in different), sep="\n")
        print(r"look at whether ours still fits; if it does: python tools\lua_check.py --accept")
        return 1
    if now != before:
        LIST.write_text(json.dumps(now, ensure_ascii=False, indent=1, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
        for n in sorted(now.keys() - before.keys()):
            print(f"  new fingerprint: {n}")
    print(f"{len(now)} functions of the game's Lua, {len(different)} changed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
