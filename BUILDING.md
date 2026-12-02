# Building Open It UP: The Collection Reimplementation

You only need this if you want to modify the game or prefer to compile it yourself. To just play, see the [README](README.md).

Download this repository and open a terminal in its folder. Then run the script for your platform. On macOS and Windows, the result is saved in a folder on your **Desktop**, and the script tells you where it went.

| Version | Command | Output |
|---|---|---|
| Web | `sh run-web.sh` | `build-web/`, served on `localhost:8000` |
| macOS | `sh run-mac.sh` | `Desktop/Open It UP Collection/` |
| Windows, from a PC | `run-windows.bat` | `Desktop\Open It UP Collection\` |
| Windows, from macOS or Linux | `sh run-windows.sh` | `Desktop/Open It UP Collection (Windows)/` |

Building downloads [libchdr](https://github.com/rtissera/libchdr) (BSD-3) and, on macOS and Windows, [SDL2](https://github.com/libsdl-org/SDL) (zlib) and [minimp3](https://github.com/lieff/minimp3) (CC0, to play the MP3 music), all pinned to an exact commit. The web version plays the music with the browser. The first build takes a few minutes.

Rebuilding only replaces the program, so the `Data` folder next to it is kept.

## Web

**Requirements:** [Emscripten](https://emscripten.org), CMake 3.20 or newer, Git and Python 3.10 or newer. On macOS: `brew install emscripten cmake git python`. On Windows, use WSL.

```sh
sh run-web.sh
```

The game reads its files from the browser while it runs, so it is built with Asyncify (Emscripten 3.1 or newer). The script builds the game and starts a local server. Leave it running and open <http://localhost:8000/piu.html>. Press `Ctrl+C` to stop it.

To distribute it, you need these six files from `build-web/`:

- `piu.html`, `piu.js`, `piu.wasm`
- `piu_extract.js`, `piu_extract.wasm`, `extract_worker.js`

## macOS

**Requirements:** macOS 11 or newer, Apple's command line tools (`xcode-select --install`), CMake 3.20 or newer and Git. With Homebrew: `brew install cmake git`.

```sh
sh run-mac.sh
```

The app is saved in `Desktop/Open It UP Collection/` and opens by itself. If a copy was already open, the script closes it first. macOS may ask for permission to use the Desktop: accept it. Build details are written to `build-mac.log`.

## Windows

The Windows version of The Collection has not been tested on a Windows PC yet.

**From a Windows PC.** Requirements: Windows 10 or newer, [CMake](https://cmake.org/download/) 3.20 or newer, [Git](https://git-scm.com/download/win) and Visual Studio with the **Desktop development with C++** workload. Double-click `run-windows.bat` or run it in a terminal.

```bat
run-windows.bat
```

The game is saved in `Desktop\Open It UP Collection\` and opens by itself. Build details are written to `build-windows.log`.

**From macOS or Linux.** Requirements: CMake, Git and mingw-w64. On macOS: `brew install cmake git mingw-w64`.

```sh
sh run-windows.sh
```

The game is saved in `Desktop/Open It UP Collection (Windows)/`. Copy that folder to a Windows PC and open `Open It UP Collection.exe`. Nothing else needs to be installed.

## Packaging a release

On a Mac with all the requirements above installed, run:

```sh
sh package-release.sh
```

It builds the three versions and leaves these files in `release/`, ready to upload to a GitHub release:

- `OpenItUPCollection-Windows.exe`
- `OpenItUPCollection-macOS.zip`, with the `.app`
- `OpenItUPCollection-Web.zip`, with the six web files

The script stops without packing anything if a program contains the path of the account that built it.

## Tests

The tests do not need any game files.

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## The 60 FPS limit

The game is limited to 60 frames per second because that is how it was made, and some things depend on the frames drawn. To see what happens without the limit, uncomment `#define PIU_UNLOCK_FPS` in `src/core/frame_limiter.h`. Do it at your own risk.

## Project structure

| Folder | Contents |
|---|---|
| `src/core` | Game rules, screens and clock, independent of the platform |
| `src/render` | OpenGL drawing |
| `src/extractor` | CHD reading (the data track, in the disc's second session) and conversion of The Collection's formats |
| `src/platform` | Web and desktop adapters |
| `assets/icons` | Game icon |
| `cmake` | Building for Windows from macOS or Linux |
| `web` | Launcher of the browser version and the extraction worker |
| `tests` | Engine tests |
| `tools` | Generates the font data of the setup screens and the icon |

## How The Collection's files are read

All of this was read from The Collection's own program and checked against every file of the disc. The formats are the SE's; the layout and `STAGE.CFG` are new.

- **Data folder.** The data track keeps one copy of the game data, in `PIU` itself (the SE had `DATA1` and `DATA2`).
- **Resource files** (`BGA/*.DAT`, `3D/TEX1.DAT`): a 24-byte header, with an Adler-32 checksum of the contents and of each file inside. Textures are PNG.
- **Music** (`AUDIO/*.AUD`) and **title pictures** (`TITLE/*.PNZ`): a 4-byte Adler-32, then the data with each byte bit-reversed and XORed with a 1 KB table, starting at the checksum. The table is read from the game program on the user's own disc; it is not in this repository. Inside are MP3s and 640×480 PNGs. Files are named by song: `101`-`119` the 1st, `201`-`225` the 2nd, `301`-`327` the 3rd, `401`-`415` the SE; `001`-`003` the intro, selection and how-to-play music; `D101` and so on the previews.
- **Steps** (`STEP/<song>_<chart>.NOT`): the SE's format. `E1`/`E2` Easy, `H1`/`H2` Hard and Remix, `H3`/`H4` Crazy, `DB` Double (1 for one player, 2 for two).
- **`STAGE.CFG`**: text. `T song:bpm:title` lines, then `MODE <name>` sections of `S level song` lines, up to `MODE END`: Easy, Hard, Double, Remix, Remix Double, Crazy and Remix Crazy.
- **The tunnel** (`3D/T01`-`T19.3DM`, `TUNNEL.CAM`): the 1st's model and camera formats. The program gives each model's parts their textures by order, not by the names in the files. The 2nd's dancer (`RAGE`, `Bnn.MCF/SKI`, `TEX2.DAT`) is on the disc but never used.
- **Jackets** (`BGA/90.DAT`): `CD01`-`CD21`, four songs each.

The library the extractor writes: `stage.cfg`, `piu.bin`, `png/` (textures, the tunnel's in `png/tex1/` and the title pictures in `png/title/`), `spr/`, `bga/`, `charts/`, `mp3/` and `model/tunnel.json`.
