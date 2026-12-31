#!/usr/bin/env bash
# Compila zelda3 (HD-2D) para Linux aarch64 (ARM64) en un contenedor Debian arm64.
# Requisitos: Docker con qemu-user-static/binfmt (si el host no es ARM64) y la ROM US
# nombrada zelda3.sfc en esta carpeta. Genera ./zelda3 (aarch64) y zelda3_assets.dat.
set -euo pipefail
cd "$(dirname "$0")"
if [ ! -f zelda3.sfc ]; then
  echo "Falta zelda3.sfc: coloca la ROM US aquí (ver README)" >&2
  exit 1
fi
# El Dockerfile no copia nada: sin contexto de build, la ROM nunca entra en la imagen.
docker build --platform linux/arm64 -t zelda3-hd2d-arm64-build - < Dockerfile.arm64
# Se limpian objetos de otra build antes; CFLAGS desde el entorno:
# el Makefile añade -I . y las flags de SDL encima.
docker run --rm --platform linux/arm64 --user "$(id -u):$(id -g)" \
  -v "$PWD:/work" -w /work zelda3-hd2d-arm64-build \
  bash -c 'make clean_obj && CFLAGS="-O2 -Wno-error" make -j"$(nproc)"'
echo "Listo: ./zelda3 (aarch64)"
