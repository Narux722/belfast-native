# Mono class libraries

The 27 base C# libraries that the game needs on Windows, so that nobody has to download the 3.7 GB Unity editor for them.

They are from Mono, not from Unity's engine: Unity builds them from its public fork, https://github.com/Unity-Technologies/mono (branch `unity-2022.3-mbe`), and ships them in the editor under `MonoBleedingEdge`. `Resources/legal.txt` in the Unity 2022.3.62f3 installer lists them as "MonoBleedingEdge | MIT X11 License". That is where these files were taken from, unmodified:

- `Editor/Data/MonoBleedingEdge/lib/mono/unityjit-win32/` for all of them except
- `netstandard.dll`, from its `Facades/` folder.

`SHA256SUMS` has their checksums. No `UnityEngine.*.dll` or any other file of the Unity player is here: those come from Unity, on each computer.

Licenses: `LICENSE` (Mono, MIT), and `LICENSE.referencesource` and `LICENSE.corefx` (also MIT) for the code that Mono takes from Microsoft's .NET.
