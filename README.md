# Row Shift

![gameplay](itch/rowshift.gif)

**[Play on itch.io](https://panoskalf.itch.io/row-shift)** · made for [Game Off 2026](https://itch.io/jam/game-off-2026) (theme: `SHIFT`)

[![Web Build](https://github.com/panoskalf/RowShift/actions/workflows/web-build.yml/badge.svg)](https://github.com/panoskalf/RowShift/actions/workflows/web-build.yml)

_You can shift everything. Except for FF._

## How to play

- **Control the whole row.** Shift every block in it. Matching 3 is the easy part.
- **FF is the problem.** It never matches or changes color. The only way out is over the edge, and that costs a push.
- **Pushes are your resource.** Match 4+ to earn them. Try to earn enough for later. You are going to need them.
- **Reach row 256 to win.**

## Controls

| | Keyboard | Mouse or touch |
| --- | --- | --- |
| Pick a row | ↑ ↓ or W S | point or touch |
| Shift position | Shift + ← → or A D | drag sideways |
| Shift color | Shift + ↑ ↓ or W S | drag up or down |
| Push FF out | ← → or A D | tap FF in an edge column |
| Pause | P or Esc | pause button |
| Mute | M music N sounds | music / sound buttons |

## About

This is my first complete game and my first game jam. It was a learning project: I wanted to understand every part, so I wrote the code myself and used AI as a tutor rather than letting it build the game. I enjoyed it a lot.

Written in C++ with [raylib](https://www.raylib.com), built for the web with Emscripten.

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
- Made with [raylib](https://www.raylib.com), zlib license

## License

Code: [MIT](LICENSE). The music, font and raylib keep their own licenses, listed in Credits.