#!/usr/bin/env bash
# Builds the ghost19880/zelda3 HD fork on Linux x86_64.
# Deps: gcc make sdl2 (libsdl2-dev) python3 python-pillow python-yaml.
# Put a clean US ROM as zelda3.sfc (sha256 66871d66be19ad2c34c927d6b14cd8eb6fc3181965b6e517cb361f7316009cfb).
# For Spanish: keep the repack's assets/dialogue_es.txt and its zelda3_assets.dat,
# or restore that zelda3_assets.dat after the asset extraction; set Language = es.
set -euo pipefail
cd "$(dirname "$0")"

python3 -m ensurepip >/dev/null 2>&1 || true
python3 -m pip install --user -r requirements.txt

# Generates snes/*.h and zelda3_assets.dat from your US ROM.
python3 assets/restool.py --extract-from-rom

# If you have the repack's Spanish zelda3_assets.dat, restore it here:
# cp /path/to/repack/zelda3_assets.dat .

make -j"$(nproc)" CFLAGS="-O2 -I . $(sdl2-config --cflags) -Wno-error"
echo "OK: ./zelda3  (set NewRenderer = 1 in zelda3.ini for HD; Language = es for Spanish)"
