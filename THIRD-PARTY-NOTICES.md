# Third-party notices

This repository carries, under `third_party/`, the parts of other free projects that it needs, so that nobody has to download them one by one. Their files are unmodified: the build applies the few changes it needs to copies in `build/native/` (`src/tolua/patch_sources.py`, `src/audio/mpeg_dc11.py`). Each project keeps its own license, which is next to it and applies to it instead of the license of this repository.

## Compiled into the programs of this port

| Project | Version | Used in | License | Text |
|---|---|---|---|---|
| [bc7e](https://github.com/BinomialLLC/bc7e), © 2018-2020 Binomial LLC | `792797d6` | `converter.exe` | Apache-2.0 | `bc7e/LICENSE` |
| [LZ4](https://github.com/lz4/lz4) library (`lib/` only), © 2011-2020 Yann Collet | `401e54b2` | `converter.exe` | BSD-2-Clause | `lz4/lib/LICENSE` |
| [texture2ddecoder](https://github.com/K0lb3/texture2ddecoder), © 2020 K0lb3 | `3ebc3b75` | `converter.exe` | MIT | `texture2ddecoder/LICENSE` |
| — from [AssetStudio](https://github.com/Perfare/AssetStudio), © 2016 Radu, © 2016-2020 Perfare | | | MIT | `texture2ddecoder/LICENSE.AssetStudio` |
| — ASTC and ETC decoders from [mikunyan](https://github.com/Ishotihadus/mikunyan), © 2017 Ishotihadus | | | MIT | `texture2ddecoder/LICENSE.mikunyan` |
| — [FP16](https://github.com/Maratyszcza/FP16), © 2017 Facebook Inc., Georgia Institute of Technology, © 2019 Google LLC; `endianness.h`, by jtbr | | | MIT | in `fp16.h` and `endianness.h` |
| [LuaJIT](https://luajit.org) 2.1.0-beta3, © 2005-2017 Mike Pall; includes Lua, © 1994-2012 Lua.org, PUC-Rio, and dlmalloc (public domain) | `8271c643` | `tolua.dll` | MIT | `luajit/COPYRIGHT` |
| [tolua_runtime](https://github.com/topameng/tolua_runtime), © 2015-2016 topameng | `654e0da6` | `tolua.dll` | MIT | `tolua_runtime/LICENSE` |
| — [LPeg](https://www.inf.puc-rio.br/~roberto/lpeg/) 0.10, © Lua.org, PUC-Rio | | | MIT | `tolua_runtime/LICENSE.lpeg` |
| — [struct](https://www.inf.puc-rio.br/~roberto/struct/), © 2010-2012 Lua.org, PUC-Rio | | | MIT | `tolua_runtime/LICENSE.struct` |
| — [Lua CJSON](https://github.com/mpx/lua-cjson), © 2010-2012 Mark Pulford | | | MIT | `tolua_runtime/LICENSE.lua-cjson` |
| — `pb.c` of [protoc-gen-lua](https://github.com/sean-lin/protoc-gen-lua), © 2010 Zhuoyi Lin | | | BSD-3-Clause | `tolua_runtime/LICENSE.protoc-gen-lua` |
| clHCA, from [vgmstream](https://github.com/vgmstream/vgmstream) r2168, © 2008-2025 Adam Gashlin, bnnm, Christopher Snowhill and others | r2168 | `cri_ware_unity.dll` | ISC | `clhca/COPYING` |
| — based on [HCADecoder](https://github.com/Nyagamon/HCADecoder), © 2017 Nyaga; checked against [VGAudio](https://github.com/Thealexbarney/VGAudio), © 2016, by Thealexbarney | | | MIT | `clhca/LICENSE.HCADecoder`, `clhca/LICENSE.VGAudio` |
| [miniaudio](https://miniaud.io), by David Reid | 0.11.26 | `cri_ware_unity.dll` | public domain or MIT-0 | `miniaudio/LICENSE` |
| [pl_mpeg](https://github.com/phoboslab/pl_mpeg), by Dominic Szablewski | `c871f2be` | `cri_ware_unity.dll` | MIT | `pl_mpeg/LICENSE` |
| [Mono.Cecil](https://github.com/jbevain/cecil), © 2008-2015 Jb Evain, © 2008-2011 Novell, Inc. | 0.11.4 | `patcher.exe` | MIT | `mono.cecil/LICENSE` |

Every compiled program also carries small parts of the toolchain that built it:

- the programs and libraries in C and C++: the MinGW-w64 runtime (ZPL-2.1 and public domain, `toolchain/LICENSE.mingw-w64`), compiler-rt and libc++ (Apache-2.0 with LLVM exceptions, `toolchain/LICENSE.llvm`) and Zig's own runtime (MIT, `toolchain/LICENSE.zig`); in `converter.exe`, through `bc7e.obj`, also the standard library of ISPC (BSD-3-Clause, `toolchain/LICENSE.ispc`);
- `patcher.exe`: the .NET 8 runtime, © .NET Foundation and Contributors (MIT, `toolchain/LICENSE.dotnet`), with the notices of what it includes in turn (`toolchain/NOTICES.dotnet`).

## Copied into the game as they are

| Project | Version | License | Text |
|---|---|---|---|
| [Mono](https://github.com/Unity-Technologies/mono) class libraries, © Various Mono authors: 27 DLLs, unmodified. Unity builds them from its public fork of Mono and declares them "MIT X11 License" in `Resources/legal.txt` of its editor. Where they come from and their checksums: `mono/README.md` | the ones in Unity 2022.3.62f3 | MIT | `mono/LICENSE` |
| — code of the .NET Framework reference source and of .NET Core that Mono includes, © Microsoft Corporation, © .NET Foundation and Contributors | | MIT | `mono/LICENSE.referencesource`, `mono/LICENSE.corefx` |

## Not here: each user gets it from its owner

The Unity player and its libraries (Unity Technologies), Live2D Cubism Core (Live2D Inc.) and everything that belongs to the game (Manjuu, Yongshi, Yostar) are not in this repository, and no license over them is granted here. Whoever installs the port downloads them from their owners, and using them means accepting their terms:

- Unity: https://unity.com/legal/terms-of-service and https://unity.com/legal/editor-terms-of-service/software
- Live2D Cubism Core: https://www.live2d.com/eula/live2d-proprietary-software-license-agreement_en.html

This project is not affiliated with or endorsed by any of them. CRIWARE is a trademark of CRI Middleware; `cri_ware_unity.dll` is an independent implementation, made without CRI's SDK.
