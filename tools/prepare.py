r"""What has to be ready before the game opens. Azur Lane.exe runs it; by hand it does the same. The lines that begin with
"* " are shown in its window, and when something is wrong the last one says what.

  python -I tools\prepare.py files [--game <folder>]                 the bundles, up to date with the server's
  python -I tools\prepare.py ports <port> [--game <folder>]          the server's local CDN, on ports of its own
"""
import _winapi
import argparse
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import bundles  # noqa: E402
import overlay  # noqa: E402
import paths  # noqa: E402
import versions  # noqa: E402
from paths import Stop  # noqa: E402


def ports(game, port):
    """With `port` in launcher.txt, the server's three ports move together: the game's, the back-office (port + 1) and the
    files (port + 10). The last one is written in the client pack's configuration: this leaves a copy with it changed,
    and the pack as it was."""
    d = paths.read_cdn(paths.cdn_config())
    d.update(listen=f"127.0.0.1:{port + 10}", public_url=f"http://10.0.2.2:{port + 10}")
    paths.write(game / "user/local_cdn.json", json.dumps(d, ensure_ascii=False, indent=1).encode())


def connect(game, store=paths.BUNDLES):
    """The folder the game looks for its bundles in is a link to the converted ones. A link keeps the whole path: if the
    installation was moved, or copied with the first one still there, it is made again."""
    here = game / "user/data/AssetBundles"
    if os.path.lexists(here):
        if os.path.exists(here) and os.path.samefile(here, store):
            return
        if not os.path.isjunction(here):
            raise Stop(f"{paths.shown(here)} has to be a link that this program makes, and it is a folder: move it somewhere else")
        os.rmdir(here)  # the link, never what it leads to
    here.parent.mkdir(parents=True, exist_ok=True)
    store.mkdir(parents=True, exist_ok=True)
    _winapi.CreateJunction(str(store), str(here))


def same_version():
    """The server says which version of the game it is for; the converted files have to be of that one."""
    if why := paths.not_a_server_folder(paths.SERVER):
        raise Stop(why)
    pin = paths.SERVER_DATA / "version_pin.json"
    if not pin.is_file():
        raise Stop(f"the server is not in {paths.shown(paths.SERVER)}: see INSTALL.md, step 3")
    asks = versions.of_lists(versions.pinned_lists(json.loads(pin.read_text(encoding="utf-8"))))
    if asks and asks != versions.CLIENT:
        raise Stop(f"the server is for version {asks} of the game and this installation is for {versions.CLIENT}. Update both: INSTALL.md, \"Updating\"")


def files(game):
    same_version()
    connect(game)
    r = bundles.main(["--fast"])
    if r == 2:
        print("* Converting the game's files. It is only this once, and it takes from one to three hours...", flush=True)
        r = bundles.main([])
    return r or overlay.main(["--game", str(game)])


def main(argv=None):
    p = argparse.ArgumentParser()
    p.add_argument("what", choices=("files", "ports"))
    p.add_argument("port", type=int, nargs="?")
    p.add_argument("--game", type=Path, default=paths.GAME)
    a = p.parse_args(argv)
    if a.what == "ports":
        ports(a.game, a.port)
        return 0
    return files(a.game)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        print(x)
        raise SystemExit(1) from None
