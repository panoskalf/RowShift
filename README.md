# SHIFT starter

A minimal C++ and raylib browser demo, built with Emscripten.

## Build and launch

Requires Git, Python 3, CMake 3.24+, Ninja, and
[Emscripten](https://emscripten.org/docs/getting_started/downloads.html)
installed in the project's `.tools` directory, in a folder named `emsdk`.
Install tools separately on each machine; tools and build output are ignored by Git.

From the project directory, enable Emscripten in each new terminal:

| Terminal | Command |
| --- | --- |
| Windows PowerShell | `. .\.tools\emsdk\emsdk_env.ps1` |
| Linux Bash | `source .tools/emsdk/emsdk_env.sh` |

Build (same commands on both systems):

```sh
emcmake cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The first build downloads raylib automatically.

Launch (on Linux, use `python3` instead of `python`):

```sh
cd build
python -m http.server 8000 --bind 127.0.0.1 --directory web
```

Open **http://localhost:8000**. Stop the server with **Ctrl+C**, then run
`cd ..` to return to the project directory.

## Build for desktop

```sh
cmake -S . -B build-desktop
cmake --build build-desktop
```

## After editing

With Emscripten enabled, rebuild from the project directory and refresh the browser:

```sh
cmake --build build
```

## Package for itch.io

Run from the project directory on Windows or Linux:

```sh
cmake --build build --target package_web
```

This builds the game first, then creates or replaces `dist/game.zip`.

Files in `assets/` are preloaded into the web build as `index.data` (included in
the zip) and copied next to the desktop executable. Load them as `assets/<name>`.

## Credits

- Font: [Departure Mono](https://departuremono.com) by Helena Zhang, SIL Open Font License 1.1
- Sound effects created with [sfxr.me](https://sfxr.me/).
