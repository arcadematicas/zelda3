#!/usr/bin/env bash
# Instala los shaders GLSL (.glslp) que usa el menu del juego.
# El pack RetroCrisis es .slangp (Vulkan) y no lo carga este motor;
# aqui se instalan los equivalentes GLSL (Gizmo CRT y Guest Advanced NTSC).
set -euo pipefail
cd "$(dirname "$0")"
DEST=shaders/retroarch
if [ ! -d "$DEST/crt" ]; then
  git clone --depth 1 https://github.com/libretro/glsl-shaders "$DEST"
  rm -rf "$DEST/.git"
fi
# Gizmo: quitar el conflicto gl_FragColor/FragColor y registrar parametros
sed -i 's/gl_FragColor = vec4(0.0);/FragColor = vec4(0.0);/' \
  "$DEST/crt/shaders/gizmo-crt.glsl"
sed -i 's/^parameters = .*/parameters = "BRIGHTNESS;HORIZONTAL_BLUR;VERTICAL_BLUR;BLUR_OFFSET;BGR_LCD_PATTERN;SHRINK;CURVATURE_X;CURVATURE_Y;SNR"/' \
  "$DEST/presets/gizmo-crt/gizmo-crt-snes-4k.glslp"
echo "Shaders instalados en $DEST"
