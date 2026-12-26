"""The version of the game this release is made for, in one place. The patches, the sums and the lists of files are of
exactly these files: with others, setup.py stops instead of building something that half works."""
import re

CLIENT = "9.4.88"   # the content, which the server pins
GAME = "9.4.3"      # the APK and the OBB
UNITY = "2022.3.62f3"

# the Python a release brings inside, as python.org gives it
PYTHON = {"file": "python-3.14.7-embed-amd64.zip", "sha256": "d297e5ff019966817ad8502465176139f2d3d840fa4ed84b13bed399a6ab1f15",
          "url": "https://www.python.org/ftp/python/3.14.7/python-3.14.7-embed-amd64.zip"}

OBB_ENTRY = "assets/AssetBundles/"

# What the person downloads, from each owner. `page` is where its terms are; `url`, the file itself.
DOWNLOADS = (
    {
        "id": "obb", "what": f"the game {GAME}: its OBB",
        "file": "main.94003.com.YoStarEN.AzurLane.obb", "size": 1895523709,
        "sha256": "3b4a593d49afde7e988efd10491ad5c150707029e70cfdeda7bbd598f7462f2b",
        "how": "from the store, with a phone or an emulator: INSTALL.md, step 4",
    },
    {
        "id": "apk", "what": f"the game {GAME}: its APK",
        "file": "base.apk", "size": 73676447,
        "sha256": "fe203986f023ac6bebf5523a4d762e284ca07fff012508b440bc0f8c255c53f7",
        "how": "from the store, with a phone or an emulator: INSTALL.md, step 4",
    },
    {
        "id": "unity", "what": f"Unity {UNITY}: the Windows player (Windows Build Support, Mono)",
        "file": f"UnitySetup-Windows-Mono-Support-for-Editor-{UNITY}.pkg", "size": 182450174,
        "sha256": "2e787bf853c8be6aa8bc19b66e8bae13e23b56d276d08a435814fdcc17070a08",
        "page": "https://unity.com/legal",
        "url": "https://download.unity3d.com/download_unity/96770f904ca7/MacEditorTargetInstaller/"
               f"UnitySetup-Windows-Mono-Support-for-Editor-{UNITY}.pkg",
    },
    {
        "id": "live2d", "what": "Live2D Cubism SDK for Native 5-r.4.1",
        "file": "CubismSdkForNative-5-r.4.1.zip", "size": 25546774,
        "sha256": "b71ec6bafc6578cce3b4cbbaa42a1cb51ae6eb477557932b02d22af957e733c7",
        "page": "https://www.live2d.com/eula/live2d-proprietary-software-license-agreement_en.html",
        "url": "https://cubism.live2d.com/sdk-native/bin/CubismSdkForNative-5-r.4.1.zip",
    },
)


def pinned_lists(pin):
    """The hash lists of the version the server pins, in order and without repeats."""
    if not pin.get("pin"):
        return []
    return list(dict.fromkeys(x for r in pin.get("replies", {}).values() for x in r["version"] if x.startswith("$")))


def of_lists(lists):
    """The client version those lists belong to, or None."""
    m = next(filter(None, (re.match(r"\$azhash\$(\d+)\$(\d+)\$(\d+)\$", x) for x in lists)), None)
    return m and ".".join(m.groups())
