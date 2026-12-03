#!/usr/bin/env bash
# Builds the Linux aarch64 binary using an arm64 Debian container (qemu).
# Requirements: docker with binfmt_misc (qemu-aarch64-static) and a US ROM
# named zelda3.sfc. The result is ./zelda3 (aarch64).
set -euo pipefail
cd "$(dirname "$0")"
if [ ! -f zelda3.sfc ]; then
  echo "falta zelda3.sfc (ROM US, sha256 66871d66be19ad2c34c927d6b14cd8eb6fc3181965b6e517cb361f7316009cfb)" >&2
  exit 1
fi
docker build --platform linux/arm64 -t zelda3-arm64-build -f Dockerfile.arm64 .
docker run --rm --platform linux/arm64 --user "$(id -u):$(id -g)" \
  -v "$PWD:/work" -w /work zelda3-arm64-build bash -lc '
    make clean_obj
    python3 assets/restool.py --extract-from-rom
    make -j4 CFLAGS="-O2 -I . $(sdl2-config --cflags) -Wno-error"
    file zelda3
  '
