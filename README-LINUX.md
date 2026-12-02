# Zelda 3 HD — Linux x86_64 build

Build of **ghost19880/zelda3** (HD fork of `snesrev/zelda3`) for Linux x86_64,
with the Spanish dialogue assets from the repack. The game code is the same as the
Windows build; only the binary is Linux.

Repo: https://github.com/arcadematicas/zelda3 (rama `linux-hd`).

## Requirements

- A clean **US ROM** named `zelda3.sfc`
  (sha256 `66871d66be19ad2c34c927d6b14cd8eb6fc3181965b6e517cb361f7316009cfb`).
- Assets from your package: `zelda3_assets.dat`, `assets/dialogue_es.txt`,
  `spanish.sfc`, and `zelda3.ini` (or the `zelda3.ini` included here).
- Runtime: `libsdl2`, Mesa/OpenGL, glibc 2.38+.
- To rebuild: `gcc`, `make`, `python3` + Pillow + PyYAML.

## Run

Copy `zelda3` next to `zelda3_assets.dat`, `zelda3.sfc`, the `assets/` folder and
`zelda3.ini`; run `./zelda3`.

- **Spanish:** `Language = es` in `zelda3.ini` (the included one already has it).
- **HD effects:** `NewRenderer = 1`; without it the lighting/continuous-world/
  fast-transition effects stay off.
- If the game says `Unable to find language 'es'`, your `zelda3_assets.dat` is the
  US-only one; use the repack's 744 KB `zelda3_assets.dat`, which includes the
  Spanish dialogue.

## Rebuild

`./build-linux.sh` from the source, with the US ROM in place. It does not download
the ROM or the copyrighted assets.

## ARM64

`./build-linux-arm64.sh` builds an aarch64 binary with Docker + qemu
(Debian bookworm, glibc 2.36, SDL2 2.26). Put the US ROM as `zelda3.sfc`
first. The result is `zelda3` (aarch64); use it with the same
`zelda3_assets.dat`, `msu/`, `sprites-gfx/` and `zelda3.ini`.
