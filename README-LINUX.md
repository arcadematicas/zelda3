# Linux build

## x86_64

```sh
./build-linux.sh
```

- A clean US ROM named `zelda3.sfc` in the repo root
  (sha256 `66871d66be19ad2c34c927d6b14cd8eb6fc3181965b6e517cb361f7316009cfb`).
- `gcc`, `make`, `sdl2` (SDL2 development files), `python3` + Pillow + PyYAML.
- The script runs `assets/restool.py --extract-from-rom` and `make`; it generates
  `zelda3_assets.dat` and does not download or include the ROM/assets.

## aarch64

```sh
./build-linux-arm64.sh
```

- Requires Docker with `qemu-aarch64-static`/binfmt (Debian bookworm arm64 image).
- Uses the same US ROM and generates an aarch64 `zelda3` next to the assets.
- The resulting binary links against the system `libSDL2-2.0.so.0` and OpenGL/Mesa.

The Linux build uses the same `zelda3.ini` and `zelda3_assets.dat` as the Windows
build; no ROM or assets are included.
