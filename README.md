# Row Shift

<img src="itch/cover.png" alt="Row Shift gameplay" width="240">

[![Web Build](https://github.com/panoskalf/RowShift/actions/workflows/web-build.yml/badge.svg)](https://github.com/panoskalf/RowShift/actions/workflows/web-build.yml)

A block shifting and matching game in C++ and raylib, built with Emscripten.

My first game, made for [Game Off 2026](https://itch.io/jam/game-off-2026). Theme was `SHIFT`.

## Build and launch

Requires Git, Python 3, CMake 3.24+, Ninja, and
[Emscripten](https://emscripten.org/docs/getting_started/downloads.html).

Activate Emscripten in each new terminal. For example, if it is installed in
`.tools/emsdk`, run from the project directory:

| Terminal | Command |
| --- | --- |
| Windows PowerShell | `. .\.tools\emsdk\emsdk_env.ps1` |
| Linux Bash | `source .tools/emsdk/emsdk_env.sh` |

Build from the project directory:

```sh
emcmake cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The first build downloads raylib automatically. After editing, run
`cmake --build build` again and refresh the browser.

Serve the game:

```sh
cd build
python -m http.server 8000 --bind 127.0.0.1 --directory web
```

Open **http://localhost:8000**. Stop with **Ctrl+C**, then run `cd ..` to
return to the project directory.

## Package for itch.io

From the project directory, run:

```sh
cmake --build build --target package_web
```

This builds the game and creates `dist/game.zip` and `dist/RowShift.html`.

## Build for desktop

```sh
cmake -S . -B build-desktop
cmake --build build-desktop
```

## Credits

- Music: ["Leap"](https://opengameart.org/content/leap-8bit) by Nene, CC0
- Font: [Departure Mono](https://departuremono.com) by Helena Zhang, SIL Open Font License 1.1
- Sound effects created with [sfxr.me](https://sfxr.me/).