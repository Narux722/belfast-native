# Security

## Reporting a vulnerability

Please report security problems in private, through **Security → Report a vulnerability** on this repository, not in a public issue. Say what is affected, how to reproduce it and with which release. You should get a first answer within a few days.

## What this project promises

- **The game doesn't leave the PC**: any connection to somewhere other than `127.0.0.1` is refused before it goes out.
- **It touches nothing outside its folder**: not the registry, not `AppData`, not the system. It never asks for administrator rights.
- **`Azur Lane.exe` opens and closes only its own server**, never another one that is running.
- **`setup` downloads from the game's official file servers and nowhere else**, and checks each file with its sum.

A way around any of those is in scope. So is a file of the client, of the client pack or of a save that makes the converter, the sound library or the Lua library run something it shouldn't.

Out of scope: the game itself, Unity, Live2D, and the server, which has [its own page](https://github.com/Narux722/belfast-chronicle/security).

## Is what I downloaded the real one?

The releases of this repository are the only place this comes from. Each one brings `SHA256SUMS.txt`, and after it is published a check compiles the same commit here and compares it with the `.zip`, file by file: its result is in the **Actions** tab, under *Release check*. It names three libraries it can't compile, for they need the game's own files.

## Supported versions

Only the latest release gets fixes.
