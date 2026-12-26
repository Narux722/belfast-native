r"""Builds the C# of the port, from src\managed and src\patcher, into bin\. Only for development: a release brings it built.

  python tools\build_managed.py                 everything
  python tools\build_managed.py managed         Native.dll, Sound.dll and Yongshi.BLRP.Editor.dll
  python tools\build_managed.py patcher         patcher.exe, a single file that needs no .NET installed

It needs the .NET 8 SDK (https://dotnet.microsoft.com/download/dotnet/8.0). The three DLLs are compiled against the
game's and Unity's, which are never in the repository: build\dll and build\unity, where tools\setup.py leaves them. The
first time, building patcher.exe makes .NET download its own runtime from nuget.org. Everything .NET keeps goes to
build\dotnet\, not to the user's folder.

The same sources, with the same SDK and the same version of the game, always give the same files, from any folder: at
the end it prints their SHA-256, to compare them with the ones of a release.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build/dotnet"
ENV = dict(os.environ, NUGET_PACKAGES=str(WORK / "nuget"), NUGET_HTTP_CACHE_PATH=str(WORK / "http"), NUGET_SCRATCH=str(WORK / "scratch"), DOTNET_CLI_HOME=str(WORK / "home"), DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1",
           DOTNET_CLI_UI_LANGUAGE="en", DOTNET_SKIP_FIRST_TIME_EXPERIENCE="1", DOTNET_ADD_GLOBAL_TOOLS_TO_PATH="0", DOTNET_GENERATE_ASPNET_CERTIFICATE="0",
           MSBUILDDISABLENODEREUSE="1")  # and no process of its own stays open

SDK = "8.0.425"  # the releases': another one puts another .NET inside patcher.exe
UNITY = ("UnityEngine.dll", "UnityEngine.*Module.dll")
LIBRARIES = ("mscorlib", "netstandard", "System", "System.Core")
GAME = ("assembly-csharp", "azurlane.references", "yongshi.blhotupdate.runtime", "crimw.criware.runtime", "azurlane.tolua.main", "azurlane.unitythreading",
        "unityengine.ui", "unity.renderpipelines.universal.runtime", "unity.renderpipelines.core.runtime", "unity.inputsystem", "unity.timeline",
        "unity.scriptablebuildpipeline", "live2d.cubism")
HOTFIX = ("azurlane.hotfix", "azurlane.timeline", "azurlane.tolua.hotfix", "azurlane.island")
# the other two are also compiled against Native.dll and the studio's render pipeline
ASSEMBLIES = (("Native", ()), ("Sound", ("yongshi.blrp.runtime",)), ("Yongshi.BLRP.Editor", ("yongshi.blrp.runtime",)))


class Missing(SystemExit):
    def __init__(self, text):
        super().__init__(f"build_managed: {text}")


def run(*command, cwd=None):
    r = subprocess.run([str(x) for x in command], cwd=cwd, env=ENV)
    if r.returncode:
        raise Missing(f"this step failed with code {r.returncode}:\n  {subprocess.list2cmdline([str(x) for x in command])}")


def find_sdk():
    """dotnet.exe and the folder of its .NET 8 SDK: the releases' one, or the newest."""
    dotnet = shutil.which("dotnet") or Path(os.environ.get("ProgramFiles", r"C:\Program Files"), "dotnet/dotnet.exe")
    found = []
    if Path(dotnet).is_file():
        listed = subprocess.run([str(dotnet), "--list-sdks"], capture_output=True, text=True, env=ENV).stdout
        found = [(tuple(map(int, m[1].split("."))), Path(m[2], m[1])) for m in re.finditer(r"^(8\.0\.\d+) \[(.+)\]", listed, re.M)]
    if not found:
        raise Missing("the .NET 8 SDK was not found. It is at https://dotnet.microsoft.com/download/dotnet/8.0")
    best = max(found, key=lambda x: (x[1].name == SDK, x[0]))[1]
    if best.name != SDK:
        print(f"with the .NET SDK {best.name}: patcher.exe won't be the one of a release, which is made with {SDK}")
    return Path(dotnet), best


def references():
    """The DLLs to compile against. Says everything that is missing at once, before starting."""
    unity, mono, base, hotfix = ROOT / "build/unity/Data/Managed", ROOT / "third_party/mono", ROOT / "build/dll/base", ROOT / "build/dll/hotfix"
    files = [mono / f"{n}.dll" for n in LIBRARIES] + [f for x in UNITY for f in sorted(unity.glob(x)) or [unity / x]]
    files += [base / f"{n}.dll" for n in GAME] + [hotfix / f"{n}.dll" for n in HOTFIX]
    pipeline = hotfix / "yongshi.blrp.runtime.dll"
    gone = [f for f in (*files, pipeline) if not f.is_file()]
    if gone:
        raise Missing("missing (tools\\setup.py leaves the game's and Unity's in build\\):\n  " + "\n  ".join(str(f.relative_to(ROOT)) for f in gone))
    return files, {"yongshi.blrp.runtime": pipeline}


def put(built, target):
    """Into place, unless the same one is already there: the antivirus checks every new file whole."""
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.is_file() and target.read_bytes() == built.read_bytes():
        built.unlink()
    else:
        shutil.move(built, target)


def managed(dotnet, sdk, out):
    files, extra = references()
    WORK.mkdir(parents=True, exist_ok=True)
    for name, needs in ASSEMBLIES:
        refs = [*files, *(extra[n] for n in needs), *([out / "Native.dll"] if name != "Native" else [])]
        built, order = WORK / f"{name}.dll", WORK / f"{name}.rsp"
        sources = sorted((ROOT / "src/managed" / name).glob("*.cs"), key=lambda f: f.name)
        order.write_text("".join(f'-r:"{f}"\n' for f in refs) + "".join(f'"{f}"\n' for f in sources), encoding="utf-8")
        run(dotnet, sdk / "Roslyn/bincore/csc.dll", "-noconfig", "-nologo", "-nostdlib", "-target:library", "-optimize+", "-deterministic+", "-unsafe",
            "-nowarn:1701,1702,0649,0169", "-langversion:9", f"-out:{built}", f"@{order}")
        order.unlink()
        put(built, out / f"{name}.dll")


def patcher(dotnet, sdk, out):
    if not (ROOT / "third_party/mono.cecil/Mono.Cecil.dll").is_file():
        raise Missing(r"missing from the repository: third_party\mono.cecil\Mono.Cecil.dll")
    publish = WORK / "publish"
    shutil.rmtree(publish, ignore_errors=True)
    publish.mkdir(parents=True)
    (WORK / "global.json").write_text(f'{{"sdk": {{"version": "{sdk.name}", "rollForward": "disable"}}}}\n', encoding="utf-8")
    run(dotnet, "publish", ROOT / "src/patcher/patcher.csproj", "-c", "Release", "-r", "win-x64", "-o", publish, "-v", "q", "--nologo",
        "-p:UseSharedCompilation=false", f"-p:BaseIntermediateOutputPath={WORK.as_posix()}/obj/", f"-p:BaseOutputPath={WORK.as_posix()}/bin/", cwd=WORK)
    put(publish / "patcher.exe", out / "patcher.exe")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("parts", nargs="*", metavar="part", help="managed, patcher; without any, both")
    p.add_argument("--out", type=Path, default=ROOT / "bin")
    a = p.parse_args()
    if unknown := set(a.parts) - {"managed", "patcher"}:
        p.error(f"there is no {', '.join(sorted(unknown))}: it is managed or patcher")
    out, parts = a.out.resolve(), a.parts or ["managed", "patcher"]
    dotnet, sdk = find_sdk()
    made = []
    if "patcher" in parts:
        patcher(dotnet, sdk, out)
        made.append("patcher.exe")
    if "managed" in parts:
        managed(dotnet, sdk, out)
        made += [f"{n}.dll" for n, _ in ASSEMBLIES]
    for n in made:
        print(f"{hashlib.sha256((out / n).read_bytes()).hexdigest()}  {n}")


if __name__ == "__main__":
    main()
