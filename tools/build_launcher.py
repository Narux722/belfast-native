r"""Compiles "Azur Lane.exe": for the .NET Framework every Windows 10 and 11 brings, with the C# compiler of the .NET 8 SDK.

  python -I tools\build_launcher.py

The same code and the same SDK always give the same file.
"""
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import paths  # noqa: E402
from build_managed import ENV, find_sdk  # noqa: E402

FRAMEWORK = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319"
REFERENCES = ("mscorlib", "System", "System.Core", "System.Drawing", "System.Windows.Forms")


def build(out=paths.ROOT / "Azur Lane.exe", src=paths.LAUNCHER_SRC):
    icon, (dotnet, sdk) = src / "icon.ico", find_sdk()
    subprocess.run([str(dotnet), str(sdk / "Roslyn/bincore/csc.dll"), "-nologo", "-nostdlib", "-noconfig", "-target:winexe", "-platform:x64", "-optimize+", "-deterministic+",
                    f"-pathmap:{src}=/launcher", "-nowarn:0649,0169", "-langversion:9", *(f"-r:{FRAMEWORK / r}.dll" for r in REFERENCES),
                    f"-win32icon:{icon}", f"-resource:{icon},icon", f"-win32manifest:{src / 'app.manifest'}", f"-out:{out}",
                    *map(str, sorted(src.glob("*.cs")))], env=ENV, check=True)
    return out


if __name__ == "__main__":
    try:
        print(paths.shown(build()))
    except subprocess.CalledProcessError:
        raise SystemExit(1) from None
