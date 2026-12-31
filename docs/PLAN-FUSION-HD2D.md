# Plan — una versión con lo mejor de Zelda3 HD y Zelda 3 HD-2D

Fecha: 31/12/2026 · Estado: plan (no ejecutado)

## Idea

Combinar en una sola versión dos forks de `snesrev/zelda3` que han crecido en paralelo:

- **Zelda3 HD** (`ghost19880/zelda3` + nuestro fork `arcadematicas/zelda3`, rama `linux-hd-ra-local`): mejoras "HD" 2D sobre el port C.
- **Zelda 3 HD-2D** (`promptnpray/zelda-a-link-to-the-past-3d-remaster`): mundo 3D real con personajes pixel art.

## Comparativa (31/12/2026)

Ambos nacen de `snesrev/zelda3` (2022) por separado (el HD-2D no menciona a ghost19880).

- 230 ficheros comunes: **157 idénticos, 73 distintos**
  (`src/main.c`, `src/zelda_rtl.c`, `src/opengl.c`, `src/sprite.c`, `src/config.c`,
  `src/hud.c`, `src/overlord.c`, `src/player.c`, `src/select_file.c`, ...).
- Módulos propios sin solape entre sí:
  - ghost19880: 56 ficheros `src/hd_*.c` (luz, cuevas, HUD, objetos, logros, rewind, rumble...).
  - HD-2D: `hd2d/` (54 ficheros: `renderer.cpp`, `scene.c`, `rooms.cpp`,
    `stage.c`, cámara, filtros, estaciones/clima, `language.c`, `settings.cpp`...).
- Licencia: MIT ambos (LICENSE.txt de snesrev / elzo_d).

### Zelda3 HD (ghost19880 + nuestro fork)

- Iluminación dinámica, agua/cascadas/calor/rayos, lluvia/niebla, la sala de abajo
  en las fosas, sombras y desenfoque tras los menús.
- Shader Four Swords, Trifuerza y cristales 3D, >60 Hz, pantalla ancha.
- HUD moderno o GBA, menú de objetos moderno, mapa de mazmorra moderno con mini
  mapa, mapa del mundo mejorado, nombres de mazmorra, texto nítido/moderno.
- Transiciones rápidas y **mundo continuo** (áreas vecinas vivas).
- Contenido GBA: Palacio de la Cuarta Espada, Hurricane Spin, tiendas del Mundo
  Oscuro, Palacio de Hielo, rocas encantadas; medicina dorada de BS Zelda; mapa
  estilo A Link Between Worlds.
- Hero Mode, logros, rumble, rewind (M), cheats, grupos de arreglos de bugs.
- Idiomas: diálogos de todas las versiones originales; menús/HUD/final en
  EN/IT/FR/DE/ES.
- Nuestro fork añade: RA locales (rcheevos, 109 logros), i18n ES de menús/HUD/
  inventario, selector de shaders GLSL, VSync, fix de audio MSU, intro FMV MSU,
  rumble, launcher Linux, selector de sprites `.zspr`.

### Zelda 3 HD-2D (promptnpray)

- Mundo **3D real** con cámara 3D (ángulo/altura/pared), modelos 3D, personajes
  pixel art, salto 2D↔3D con H.
- Filtros de imagen (HQ2x..HQ4x, CRT, scanlines, TV, gris), resolución 3D.
- Estaciones, clima, día/noche, suelo vivo (huellas, hierba, arena), figuras
  propias de Link.
- Mundo continuo propio (seamless), cámara de jefe.
- Su propio menú (Esc), mandos configurables, tamaño de ventana.
- Idiomas de los diálogos por el mecanismo oficial (fichero `.sfc` →
  `zelda3_language_<code>.dat`); su menú está en EN/DE.
- NO tiene: logros, rewind, contenido GBA, i18n de menú.

## Estrategia propuesta

**Base: HD-2D** (el renderer 3D es lo caro e irrepetible) y **portar por piezas**
lo de `arcadematicas/linux-hd-ra-local` (ghost19880 + nuestro), sin reescribir
historia: rama propia (p. ej. `hd2d-merge`).

| Pieza | Origen | Dificultad |
|---|---|---|
| RA locales (rcheevos + página + toasts + save) | nuestro fork | media-baja |
| i18n español del menú | nuestro fork | baja-media |
| opciones de gameplay GBA (items X/L/R, 6 columnas, ...) | ghost | media |
| contenido GBA (Palacio Cuarta Espada, Hurricane Spin, ...) | ghost | alta |
| logros ghost (HdAch) | ghost | media |
| rewind, cheats, Hero Mode | ghost | media |
| HUD / menú de objetos / mapa modernos | ghost | media-alta |
| widescreen / >60 Hz | ghost | media |
| iluminación HD 2D de ghost | ghost | descartable (HD-2D tiene la suya) |
| mundo continuo de ghost | ghost | elegir uno (HD-2D ya tiene) |
| shaders GLSL de ghost | nuestro fork | descartable (filtros propios HD-2D) |

### Fases

- **Fase 0 (spike)**: RA locales + i18n ES del menú sobre HD-2D. Medir cuánto tira.
- **Fase 1**: gameplay/GBA pequeño (items X/L/R, 6 columnas), rewind, cheats.
- **Fase 2**: logros ghost, Hero Mode, HUD/menú de objetos.
- **Fase 3**: contenido GBA grande (Palacio Cuarta Espada, Hurricane Spin...).
- **Fase 4**: pulido, builds x86_64/ARM64, pruebas.

### Riesgos

- Divergencia en ficheros núcleo (73) → cada port toca `zelda_rtl.c`, `main.c`, etc.
- Sin tests automáticos: pruebas manuales/frames.
- Doble renderer: mantener el HD-2D y no arrastrar el de ghost.
- No es un merge de git.

## Datos de referencia

- ghost19880/zelda3: `75e5a0c` (31/12/2026).
- promptnpray/zelda-a-link-to-the-past-3d-remaster: v1.4.1 = `1f128999` (31/12/2026).
- Nuestro fork: `arcadematicas/zelda3`, rama `linux-hd-ra-local` (`ea9a29f`).
- HD-2D instalado en el PC:
  `/run/media/fransis/ROMS16TB/decomps/zelda/The legend of Zelda A link to the past HD/ALTTPHD2D/Zelda3-HD2D-Linux-x86_64`.

## Preguntas abiertas

- Qué es "lo mejor" para Fransis: ¿GBA/logros/rewind? ¿español/RA? ¿solo el 3D del HD-2D con el resto de ghost?
