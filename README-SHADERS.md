# Shaders GLSL

El motor del juego carga presets **`.glslp`** (GLSL). El pack **RetroCrisis** se
distribuye como **`.slangp`** (Vulkan/RetroArch) y no se puede cargar tal cual.
El menú incluye equivalentes GLSL:

- **SNES CRT** — Gizmo CRT, un solo pase.
- **SNES NTSC** — Guest Advanced / Dr. Venom NTSC, 12 pases; es la base de RetroCrisis.
- **Four Swords** — el shader del fork.

## Instalación

```sh
./install-shaders.sh
```

Luego, en el juego: **Gráficos → Aspecto HD → Shader**.

El script descarga `libretro/glsl-shaders` (GPL) en `shaders/retroarch`; esa
carpeta no se sube al repo (está en `.gitignore`).
