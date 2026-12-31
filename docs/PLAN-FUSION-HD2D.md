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


## Fase 0 — resultado (31/12/2026)

**Estado: completada (spike).** Rama `hd2d-merge` creada en `~/zelda3-hd2d` desde `1f12899` (v1.4.1) y publicada en `arcadematicas/zelda3` (rama nueva `hd2d-merge`, sin force; el remoto `origin` del clon apuntaba a promptnpray, así que el push se hizo explícito a `https://github.com/arcadematicas/zelda3.git`).

### Qué se portó

- RetroAchievements local (rcheevos) desde `arcadematicas/zelda3` `linux-hd-ra-local` (`887721a`): `src/hd_achievements.c/h`, `src/hd_achievements_data.h` (109 logros ALTTP / 355 defs), `third_party/rcheevos/` (runtime+util, licencia incluida) y `tools/ra/generate_achievements.py`.
- Sin login/servidor, sin red: evaluación local por frame. Progreso guardado en `saves/progress.ra` (mismo formato).

### Adaptaciones (no copia ciega)

- `hd_achievements.c`: eliminado `hd_menu.h`/`HdMenu_ShowRAAchievement` (HD-2D no tiene `hd_menu`); el toast usa `Hd2d_ShowText()` (API C ya exportada por `hd2d/notice.cpp`) con texto ASCII en mayúsculas `"LOGRO: <titulo>"` (truncado a 48 chars, fuente 6x7 mayúsculas) + `fprintf` a stderr. Respeta `g_hd2d_prefs.achievements` (si está desactivado no evalúa; init siempre se ejecuta para poder reactivar en caliente).
- Hook en `src/main.c` (bucle HD-2D): `HdAchievements_Init()` tras `ZeldaReadSram()` y `HdAchievements_OnFrame()` tras `ZeldaRunFrame(inputs)`. No se portó `hd_achieve` (HdAch de ghost) ni `hd_menu`.
- Toggle de logros: `Hd2dPrefs.achievements` (por defecto 1) cargado/guardado en `hd2d/settings.{h,cpp}` y expuesto en la página de idioma del menú (`LANGUAGE/IDIOMA`, 4 ítems: idioma del juego, idioma del menú, logros, volver).
- i18n del menú HD-2D: el campo `german` se reutiliza como idioma de menú de 3 valores (0=EN,1=DE,2=ES; se acepta también la clave `menu_language` al cargar; se guarda como `german` por compatibilidad). `T()` pasa a 3 argumentos; cadenas del menú/avisos/primera puesta en marcha ampliadas a ES (ASCII sin acentos, por la fuente 6x7). No se toca el texto del juego (ROM): HD-2D ya lo soporta vía `hd2d/language.c`/`zelda3_language_es.dat`.
- `Makefile`: compila rcheevos (`third_party/rcheevos/src/runtime/*.c` + `util/*.c`) con `-Ithird_party/rcheevos/include -Ithird_party/rcheevos/src` (patrón del fork).

### Compilación y smoke test (x86_64)

- Build nativo: `make -j4` en PC (x86_64, GCC) **OK**; genera `zelda3`. Aviso preexistente (no nuestro): `SyntaxWarning` en `assets/tables.py`.
- Smoke test: `SDL_AUDIODRIVER=dummy xvfb-run -a timeout 12 ./zelda3` (bajo Xvfb, con ROM `zelda3.sfc` ignorada por git) → salió por `timeout` con **EXIT=124** (ejecución estable hasta el kill) y emitió la línea de init: `HdAchievements: 109 definiciones, 109 activadas, 0 ya desbloqueadas`. Con `SDL_VIDEODRIVER=dummy` falla por falta de OpenGL (esperado en HD-2D).
- aarch64: **no intentado** en esta fase (no bloqueante; queda para Fase 4). Patrón de referencia: `~/zelda3-build/build-linux-arm64.sh` + `Dockerfile.arm64` (docker 29.10.2 + qemu-aarch64-static disponibles en el PC).

### Commits / push

- `~/zelda3-hd2d` (`hd2d-merge`): `8ca3d08` — "Fase 0: porta RA local y añade ES al menú HD-2D". Push OK a `arcadematicas/zelda3` (`hd2d-merge`).
- `~/zelda3-build` (`linux-hd-ra-local`): este documento actualizado y commiteado (ver commit de esta entrada).

### Limitaciones / pendiente (para fases 1-4)

- Toast de logro en mayúsculas ASCII (sin acentos/ñ) y limitado a 48 chars por la fuente/notice de HD-2D; suficiente como aviso, mejorable con un overlay propio.
- Solo validado por smoke test corto (init + bucle vivo); falta prueba manual in-game de desbloqueo real y de persistencia en `saves/progress.ra`.
- Toggle de logros vive en la página de idioma (sitio simple); podría moverse a una página propia si el menú crece.
- `german` conserva nombre de campo por diff mínimo pero ahora significa idioma de menú 0/1/2 (deuda cosmética).
- No se portó `hd_achieve` (ghost), ni rewind, ni cheats, ni contenido GBA, ni HUD/menú moderno (fases siguientes).
- Build aarch64 pendiente de adaptar/probar (Dockerfile del fork no sirve tal cual para HD-2D; revisar deps OpenGL/SDL).
