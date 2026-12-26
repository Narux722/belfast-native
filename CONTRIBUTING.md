# Contributing

Thanks for taking the time. How the code is laid out, how it is built and its rules are in [docs/DEVELOPING.md](docs/DEVELOPING.md); how the port works, in [docs/DESIGN.md](docs/DESIGN.md).

## Where each thing goes

- **It also happens with the game on Android**: it is of the server or of its client pack, in [Belfast Chronicle](https://github.com/Narux722/belfast-chronicle/issues).
- **It happens only here**, or it is about installing: here, with one of the forms.
- **A security problem**: in private, as [SECURITY.md](SECURITY.md) says.

## What never comes in

- Files or code of the game, of Unity or of Live2D, in any form: not in the code, not in an issue, not as an attachment. Nor links to copies of them.
- Anything to play on the official servers, or to let the game reach the internet.
- A program that downloads Unity's or Live2D's things for the person: each one reads their terms and downloads them.

## A pull request

1. Fork, branch from `main`, and open it against `main`. One subject in each one.
2. The checks compile everything that doesn't need the game's files and run the tests. `Native.dll`, `Sound.dll` and `Yongshi.BLRP.Editor.dll` need them: say in the pull request that you compiled them.
3. It is squashed into one commit with the title as its message, and you stay its author. In English, as the code.

By contributing you agree that your work goes under the project's license, the [GPL-3.0](LICENSE) with its [permission to link](LICENSE.exception).
