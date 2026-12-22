r"""The bundles that depend on what the server is running and not on the game's version: the art of the active rotation.
The game looks at them before the common ones, so changing the rotation converts a few files and touches nothing else.

  python -I tools\overlay.py [--game <folder>]

They go to game\user\overlay, with the paths of AssetBundles; the game keeps the server's tables there too.
"""
import argparse
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import bundles  # noqa: E402
import paths  # noqa: E402
from paths import Stop  # noqa: E402


class Sources(bundles.Sources):
    def everything(self, only=None):
        return self.rotation


def update(game, say):
    """The active rotation and the errors, by name."""
    with bundles.Store(game / "user/overlay").opened() as store:
        sources = Sources(paths.cdn_config(), paths.SERVER_DATA / "event_rotation.json")
        return sources.active, bundles.update(store, sources, threads=4, say=say)


def main(argv=None):
    p = argparse.ArgumentParser(description="The art of the rotation the server is running, converted.")
    p.add_argument("--game", type=Path, default=paths.GAME)
    start = time.time()
    try:
        active, errors = update(p.parse_args(argv).game, lambda x: print(x, flush=True))
    except bundles.DiskFull:
        raise Stop("the disk is full") from None
    print(f"overlay: rotation {active or '-'}; {len(errors)} failed; {time.time() - start:.1f} s")
    return 1 if errors else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        print(x)
        raise SystemExit(1) from None
