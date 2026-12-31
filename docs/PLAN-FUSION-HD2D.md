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

### Fase 1 — avance (widescreen/>60 Hz)

Objetivo: llevar a `hd2d-merge` la relación de aspecto ancha y el funcionamiento por encima de 60 Hz del fork `ghost19880/zelda3` (`75e5a0c`), sin arrastrar su renderer 2D (`hd_*`) y con diffs mínimos sobre el renderer 3D de HD-2D.

#### Implementación exacta en ghost (referencia)

- **Widescreen**: clave `ExtendedAspectRatio` en `src/config.c`/`src/config.h` (4:3, 16:9, 16:10, 18:9, modificadores `extend_y`, `unchanged_sprites`, `no_visual_fixes`), opción `IgnoreAspectRatio`, bits `kFeatures0_ExtendScreen64` (1) y `kFeatures0_WidescreenVisualFixes` (1024) en `src/features.h`; menú «Relación de aspecto» en `src/hd_menu.c` (4:3→16:9→18:9 + aviso «Reinicia el juego para aplicar el aspecto»); crop 3:2 (`view_w`/`view_h`) en `src/hd_view.c` y bandas en `snes/ppu.c`. Commits: `572f8dd7`, `e6fb7c20`, `d0fb78b5`, `96c72a0e`, `2fa9a5d0`.
- **>60 Hz**: `HighRefreshInterpolation` / `g_config.high_refresh` (default 0) en `src/config.h:101`, `src/config.c:358` (`a64d6a78`); `UpdateDisplayRefresh()` y `HighRefreshActive()` en `src/main.c:174-182` (activo si `refresh > 62`); bucle alternativo en `src/main.c:1183-1223` (acumulador de tiempo real a 60 Hz, cap 4/60 s, hasta 3 pasos de simulación por refresco, dibujo por refresco y pacing manual si VSync no funciona); `g_interp_alpha` para interpolar el scroll entre pasos de 60 Hz en `src/zelda_rtl.c`, `src/sprite.c`, `src/glsl_shader.c`, `src/hd_fx.h`, `src/hd_triforce.c`; `MotionClarityActive()` (BLUR BUSTERS, OpenGL ≥100 Hz + VSync) en `src/main.c:189-192`; menú en `src/hd_menu.c:2289,2696` («Fluidità oltre i 60 Hz», «Mostra FPS», «VSync») y `AddIni` en `:1941`.

#### Qué ya cubría HD-2D

- `ExtendedAspectRatio` ya se parseaba en `src/config.c:478-505` (16:9/16:10/18:9/4:3 + `extend_y`, `unchanged_sprites`, `no_visual_fixes`) y se aplicaba en `src/main.c:392-394` (`g_zenv.ppu->extraLeftRight`, `g_snes_width/height`); `IgnoreAspectRatio` en `src/opengl.c:214`, `kPpuExtraLeftRight = 96` en `src/types.h:12`, `ConfigurePpuSideSpace()` por frame en `src/zelda_rtl.c:143`.
- El renderer 3D ya deriva el aspecto del buffer (`hd2d/renderer.cpp:2397`) y usa `ppu->extraLeftRight` (`hd2d/scene.c:1431,1534`).
- VSync (`g_hd2d_prefs.vsync` → `SDL_GL_SetSwapInterval` en `src/opengl.c:44-47`, menú `kVsync`), mostrar FPS (`kFps`), tamaño de ventana 16:9 (`kWindow`, `Hd2dWindow_Size/Step`), forma de tubo 4:3 vs imagen completa (`kTubeShape`) y relojes/partículas 3D con `steady_clock`/`dt` por dibujo.
- Bucle fijo a 60 Hz con `delays[3] = {17,17,16}` en `src/main.c:645`.

#### Decisiones

| Pieza | Decisión | Motivo |
|---|---|---|
| Menú de relación de aspecto (4:3/16:9/16:10/18:9) aplicable en caliente | **Portado** | HD-2D ya tenía la infraestructura PPU/config pero no opción en su menú; `extraLeftRight` y `g_snes_width` se reconfiguran por frame sin tocar el renderer. |
| Detección de refresco + bucle >60 Hz (simulación 60 Hz, dibujo al refresco del monitor) | **Portado (adaptado)** | Mismo patrón de acumulador que ghost, respetando los hooks HD-2D (`HdAchievements_OnFrame`, `Hd2dDrama_Frame`, `Hd2dSound_Frame`, rumble) y con pacing manual si VSync está apagado. |
| Parseo `ExtendedAspectRatio`, `IgnoreAspectRatio`, VSync, FPS, ventana 16:9 | **Ya cubierto** | Presente en HD-2D desde la base `1f12899`; no se duplica. |
| Interpolación de scroll (`g_interp_alpha`) | **No portable** | Vive en el renderer 2D y toca ~10 ficheros (`zelda_rtl.c`, `sprite.c`, `glsl_shader.c`, `hd_fx.h`, `hd_triforce.c`...); HD-2D usa renderer 3D con cámara/animaciones propias en `dt`, no scroll SNES interpolado. |
| `MotionClarityActive()` (BLUR BUSTERS) | **No portable** | Es un efecto del pipeline 2D/OpenGL de ghost ligado a `g_config.motion_clarity` y `OpenGLRenderer_MotionPresent`; no existe en HD-2D. |
| Crop 3:2 de `src/hd_view.c` | **No portable** | `hd_view.c` no existe en HD-2D y no hay `view_w`/`view_h`; el encuadre 3D se deriva directamente del aspecto del buffer. |
| Aviso «Reinicia el juego para aplicar el aspecto» | **No portable** | Innecesario: el aspecto se aplica en caliente (`Hd2dAspect_Apply` actualiza PPU, features y tamaño de ventana). |

#### Cambios en `~/zelda3-hd2d` (rama `hd2d-merge`)

- `hd2d/settings.h`: `Hd2dPrefs.aspect` (0=4:3, 1=16:9, 2=16:10, 3=18:9) y `Hd2dPrefs.high_refresh`; declaraciones `Hd2dAspect_Apply()` y `Hd2dHighRefresh_Reset()`.
- `hd2d/settings.cpp`: 2 entradas nuevas en gráficos (`SEITENVERH[LTNIS`/`ASPECT RATIO`/`RELACION DE ASPECTO` y `FL]SSIGKEIT [BER 60 HZ`/`SMOOTHNESS ABOVE 60 HZ`/`FLUIDEZ SOBRE 60 HZ`, ASCII `T(de,en,es)` para la fuente 6x7), `ValueOf`/`Change`, carga/guardado en `saves/hd2d_settings.txt` (`aspect`, `high_refresh`; sin clave `aspect` deriva el valor inicial de `g_config.extended_aspect_ratio`), `kDefaults` preserva ambas preferencias de pantalla.
- `src/main.c`: `Hd2dAspect_Apply()` calcula `extraLeftRight` (clamp `kPpuExtraLeftRight`), actualiza `g_config.extended_aspect_ratio`, bits `kFeatures0_ExtendScreen64`/`kFeatures0_WidescreenVisualFixes` y `g_wanted_zelda_features`, `g_zenv.ppu->extraLeftRight`, `g_snes_width/height` y redimensiona la ventana; `UpdateDisplayRefresh()` vía `SDL_GetCurrentDisplayMode` (al crear la ventana, al cambiar pantalla y cada 128 frames), `HighRefreshActive()` y bucle con acumulador 1/60 s (cap 4/60, ≤3 pasos, reset en pausa/menú/turbo), dibujo por refresco y pacing sin VSync.

#### Verificación, commits y push

- `make -j4` en `~/zelda3-hd2d`: **OK** (ambos commits, sin errores).
- Smoke: `SDL_AUDIODRIVER=dummy xvfb-run -a timeout 12 ./zelda3` → **EXIT=124** y `HdAchievements: 109 definiciones, 109 activadas, 0 ya desbloqueadas` (también con `aspect 3` + `high_refresh 1` en `saves/hd2d_settings.txt`; archivo restaurado después).
- Commits en `hd2d-merge`: `1e68f9c1fbc082c41690b0bf7e7f533b3a502efa` («Fase 1: anade relacion de aspecto ancha al menu HD-2D») y `047d9c755f8e9b690a9ffd1f243757ffd214834b` («Fase 1: anade soporte de mas de 60 Hz en el menu HD-2D»).
- Push: `git push fork hd2d-merge` → `3e7e494..047d9c7` a `https://github.com/arcadematicas/zelda3.git` (sin force).

### Fase 1 — avance (toast de logros)

Sustituye la caja de toast de 48 chars en mayúsculas (`Hd2d_ShowText`) por
un banner dedicado en el centro de la pantalla: cabecera localizada por el
idioma del menú, puntos en dorado y el título en hasta dos líneas con la
fuente VWF del diálogo SNES.

#### Decisiones

| Pieza | Decisión | Motivo |
|---|---|---|
| Fuente del texto del banner | **Fuente VWF del diálogo** (`g_zenv.dialogue_font_blk`) | Es la misma fuente que usan los diálogos del juego (16 filas, 2 planos, alfabeto por los 11 idiomas); sin assets nuevos y sin portar el `hd_menu` 2D. |
| Datos de glyphs | `FindIndexInMemblk(blk, 0)` para el arte y `FindIndexInMemblk(blk, 1)` para anchuras | El MemBlk del fuente es `[tabla de 4 bytes][4096 B de glyphs][99 B de anchuras]`: leer `blk.ptr` directo desplazaba todo 4 bytes (líneas de guiones en la primera captura, corregido en este bloque); es el puntero que usa `VWF_RenderSingle`. |
| Caracteres fuera del alfabeto | base sin acentos vía NFKD (`kAchPlain`) y si acaso el 6x7 `kFont` con línea base en fila +6 | Cada idioma recorta el alfabeto (en=102, es/pl/nl/redux=99, de/fr/fr-c=112, pt=121 de 112+): los acentos y símbolos caen a la letra base o a la fuente 6x7 de los avisos, sin inventar glyphs. |
| Cabecera y puntos | idioma del menú (`g_hd2d_prefs.german`): EN/DE/ES; `+%d` dorado `0xf8d858` alineado a la derecha | El logro se desbloquea en el idioma del menú, no el del juego. |
| Corte de líneas | ≤2 líneas cortadas por espacios, elipsis si pasa `min(width-28,232)` | Los títulos llegan a 60 chars y la caja debe caber centrada en el HUD. |
| Prioridad y duración | el banner manda sobre los avisos normales en `Hd2d_DrawNotice`; 5000 ms; `Hd2d_NoNotice` limpia los dos estados | Un toast no puede ser tragado por un aviso ni quedar tras cerrar el menú. |
| Sonido al desbloquear | `sound_effect_1 = Link_CalculateSfxPan() \| 0x1b` | Es el sonido nativo de logro; no se añade audio nuevo. |
| Hook de prueba | `HD2D_RA_TEST_UNLOCK=<idx>` solo con `HD2D_RA_DEBUG`, dispara en el frame 45 con un `rc_runtime_event_t` | Ejercita la ruta real (deduplicación + guardado + toast) sin RT ni ROM modificada. |

#### Cambios en `~/zelda3-hd2d` (rama `hd2d-merge`)

- `hd2d/hd2d.h`: prototipo de `void Hd2d_ShowAchievement(const char *title, int points)`.
- `hd2d/notice.cpp` (+327/−1): tablas `kAchAscii[11][128]`, `kAchExtra` (cp→glyph por idioma) y `kAchPlain`; `AchChar`/`AchFind`/`AchBanner`; globales `g_ach_title`/`g_ach_points`/`g_ach_until`; hooks en `Hd2d_NoNotice`/`Hd2d_DrawNotice`; `Hd2d_ShowAchievement`.
- `src/hd_achievements.c`: al desbloquear, SFX + `Hd2d_ShowAchievement` (reemplaza la caja de 40 chars en mayúsculas); hook de prueba por variable de entorno.

#### Verificación, commits y push

- `make -j4`: **OK** con `-Werror`.
- Smoke: `SDL_AUDIODRIVER=dummy xvfb-run -a timeout 12 ./zelda3` → **EXIT=124** y `HdAchievements: 109 definiciones, 109 activadas, 0 ya desbloqueadas`.
- Visual (Xvfb 1024x768 + `import -window root`): banner con glyphs VWF limpios, corte en dos líneas, cabecera ES y «+10» dorado; el toast desaparece a los 5 s. La primera captura tenía líneas de guiones sobre y bajo cada línea de texto: se diagnosticó con el fuente extraído de `zelda3_assets.dat` (asset 95) y se arregló con el puntero correcto de los glyphs.
- Deduplicación: rerun con `saves/achievements.dat` existente → sin re-desbloqueo ni re-toast; `saves/hd2d_settings.txt` sin cambios; el `dat` de prueba se borró después.
- Commit `68d62ab` («Fase 1: toast de logros dedicado con la fuente VWF del diálogo»): 3 ficheros, +346/−18.
- Push: `git push fork hd2d-merge` → `047d9c7..68d62ab` a `https://github.com/arcadematicas/zelda3.git` (sin force); confirmado con `git ls-remote`.
### Fase 1 — avance (opciones gameplay GBA)

Inventario de las opciones de gameplay de ghost19880 (rama
`linux-hd-ra-local`) y veredicto por una. Criterio: solo las opciones
«pequeñas» que caben en el núcleo HD-2D sin arrastrar el renderer 2D de
ghost (`hd_hud.c`, `hd_inv.c`, `hd_menu.c`); el contenido de mazmorras y
los sistemas GBA quedan para la Fase 3.

| Opción (ghost) | Veredicto | Motivo |
|---|---|---|
| `ItemOnX` / `ItemOnLR` | **Portada** (commit `b8724b0`) | Asignar objetos a las teclas X y L/R; los NPC que esperaban el objeto de Y pasan a esperar el de cualquier tecla. |
| `ExtendedInventory` | **Portada** (commit `21afcb5`) | Inventario de 6 columnas y 24 objetos; HD-2D ya tenía el código muerto (`kNewStyleInventory = 0`). |
| `ItemSwitchLR` / `ItemSwitchLRLimit` | Ya cubierta | El pref `item_switch` de HD-2D activa `kFeatures0_SwitchLR` (cambio rápido con L/R) y el código usa `kFeatures0_SwitchLRLimit`. |
| `Rumble` | Ya cubierta | HD-2D tiene su pref `rumble` propio (menú TON y CONTROLS). |
| `TextSpeed` | Descartada | Atada al render de texto 2D de ghost (`hd_menu.c`, `messaging.c`); HD-2D usa el texto SNES. |
| `HeroMode` | Descartada | Contenido «modo heroico» (sprites y mazmorras de ghost); Fase 3. |
| `FsaItems` | Descartada | Las herramientas FSA van con el HUD 2D y los logros de ghost (`hd_achieve.c`, `hd_fx.c`). |
| `HurricaneSpin` | Descartada | El giro de la espada GBA (`hd_lumber.c`); contenido GBA = Fase 3. |
| `GbaDamage` | Descartada | El daño de enemigos GBA; contenido GBA = Fase 3. |
| `StuckArrows` | Descartada | Las flechas que se quedan GBA (`hd_world.c`); contenido GBA = Fase 3. |

Tampoco se portan `GbaHud` (el HUD 2D de ghost), `EnchantedRocks`,
`LakeClearing`, `FourSwordsPalace` e `ImprovedWorldMap`: son contenido de
mazmorras/mundo (Fase 3) o piezas del renderer 2D.

#### Cambios en `~/zelda3-hd2d` (rama `hd2d-merge`)

**Commit `b8724b0` — items en botones X, L y R**

- `hd2d/settings.h`: campos `item_on_x`, `item_on_lr` en `Hd2dPrefs`.
- `hd2d/settings.cpp`: entradas `kItemOnX`/`kItemOnLR` en el menú CONTROLS
  («X key for items» / «L and R keys for items», DE/EN/ES con `T()`);
  prefs `items_x`/`items_lr` en `saves/hd2d_settings.txt`. Por defecto
  siguen a `item_switch` (retrocompatibilidad: las teclas heredan el cambio
  rápido L/R que ya existía).
- `src/hud.h` / `src/hud.c`: `Hud_ItemOnX`, `Hud_ItemOnLR`,
  `Hud_ButtonTakesItems`, `Hud_ItemOnOtherButton`,
  `Hud_RemoveDuplicateButtonItems`, `Hud_ItemOnSpecialButton` y
  `Hud_ItemButtonDown` (la regla única de quién espera un objeto: mientras
  la tecla del objeto está dada, o solo al pulsarla con `pressed`).
  `GetCurrentItemButtonIndex` depende ya de las opciones y no de
  `kFeatures0_SwitchLR`; nuevas constantes `kHudItem_CaneOfByrna` (18) y
  `kHudItem_Cape` (19). En el menú de objetos se limpian los duplicados
  antes de mover el círculo; L/R solo desplazan los objetos de Y cuando no
  tienen objeto asignado, y se saltan los ya asignados a X/L/R.
- `src/sprite_main.c`: la bruja (hongo), las dos tablillas del libro
  (Mudora; Bombos y Éter), el flautista que espera la música, su padre y
  el herrero (martillo, vía `current_item_active == 4`) pasan a
  `Hud_ItemButtonDown`: en X, L o R el objeto ya no queda muerto.
- `src/ancilla.c`: la capa de Byrna: con la caña en X/L/R las chispas ya no
  se apagan al momento, y la tecla las corta (`Hud_ItemButtonDown`).
- `src/player.c`: la capa en X/L/R queda puesta al soltar la tecla (como en
  Y), consume magia como en Y, y el contador de la transformación en conejo
  ya no cuenta antes de tiempo.

**Commit `21afcb5` — inventario extendido**

- `src/features.h`: `kFeatures0_ExtendedInventory = 1 << 24`.
- `src/hud.c`: `kNewStyleInventory` deja de estar clavado a 0 y depende del
  bit (todo el código de 6 columnas ya existía y estaba muerto);
  `Hud_ConvertItem` (migra los objetos entre las dos disposiciones: la
  botella 16 ↔ las 21-24, la flauta ↔ la pala), `Hud_RedrawOpenMenu` (redibuja
  el menú abierto al cambiar el estilo) y `Hud_ChangeInventoryStyle`.
- `src/zelda_rtl.c`: al cambiar `kFeatures0_ExtendedInventory` en
  `enhanced_features0` llama a `Hud_ChangeInventoryStyle` (cambio a partida
  en curso, como lo hace ghost).
- `hd2d/settings.h` / `hd2d/settings.cpp`: pref `extended_inventory`
  («Extended inventory», ayuda «24 objetos en seis columnas») leído y
  escrito en `saves/hd2d_settings.txt`; `ApplyItems` pone y quita el bit.
- `src/hud.h`: declara `Hud_ChangeInventoryStyle`.

#### Verificación, commits y push

- `make -j4`: **OK** con `-Werror` (los dos commits).
- Smoke sin los prefs nuevos: `SDL_AUDIODRIVER=dummy xvfb-run -a timeout 12 ./zelda3`
  → **EXIT=124** y `HdAchievements: 109 definiciones, 109 activadas, 0 ya desbloqueadas`.
- Smoke con `items_x 1`, `items_lr 1` y `extended_inventory 1` en
  `saves/hd2d_settings.txt`: mismo resultado, sin errores ni asserts en el
  log; el archivo se restauró después (los tres prefs quedan en su valor
  por defecto: `item_switch` manda en X/L/R y el inventario original).
- Commits en `hd2d-merge`: `b8724b05c8679ddeda454c8e3c4fd17ff294b503`
  («Fase 1: opciones de items en botones X, L y R (ghost19880)») y
  `21afcb5ca0b03333d6ccf326a7a99703a7a1a90d` («Fase 1: inventario extendido
  a 6 columnas (ghost19880)»).
- Push: `git push fork hd2d-merge` → `68d62ab..21afcb5` a
  `https://github.com/arcadematicas/zelda3.git` (sin force).

### Fase 1 — avance (rewind + cheats)

Cierre de la Fase 1 en la fusión: el rewind y los 10 cheats de
ghost19880/zelda3, portados a `~/zelda3-hd2d` (rama `hd2d-merge`).

El rewind, como en los emuladores: con la tecla sostenida el juego va un
frame de vuelta por cada frame mostrado (tiempo real hacia atrás,
granularidad 1), hasta el último minuto (`kRewindFrames = 60*60`, límite
`kRewindMaxBytes = 256 MiB`); al soltarla, el juego continúa desde allí.
Cada frame se guarda y solo se retienen los bytes cambiados desde el
frame anterior con sus valores viejos (parches incrementales
`Rewind_MakePatch/ApplyPatch/PutVl/GetVl`, portados de ghost: solo
dependen de ByteArray). El primer step es un resync (carga el frame
anterior y reproduce el actual con sus teclas: el emu queda donde
estaba) y cada step posterior va un frame atrás. Solo va atrás el estado
de la SNES (`SaveSnesState`, como un quick save): las pictures del
renderer HD-2D se tiran y crecen desde el estado cargado
(`Hd2dFar_Forget`, `Seamless_Forget`, `LinkFigures_Again`), como al
cargar un estado guardado. Los cheats son los 10 de ghost como página
«TRUCOS» del menú HD-2D, con prefs `cheat_*` en `Hd2dPrefs`
(`saves/hd2d_settings.txt`), todas apagadas por defecto.

#### Decisiones

| Pieza | Decisión | Motivo |
|---|---|---|
| Estáticos de `RewindIO` de ghost | **Excluir** | `g_first_pushable_block`, `g_lamp_cone_idx`, `g_barrier_*`, `g_dw_lightning`, `g_seam_*`, `g_boom_*`, `GbaLightning` no existen en este árbol (base distinta, sin ningún `RewindIO`); el snapshot cubre solo el estado SNES. |
| Estado HD 2D y sonido al revés | Excluir | `HdState_IO`, `HdAnim`, `HdView`, `HdFx`, `ReverseAudio`, `HdMenu_RewindFrame`, `g_hd_loaded_room`, `UpdateSideSpace`, `g_rewind_frame` no existen aquí; el estado HD-2D se reconstruye por step como al cargar un estado. Limitación documentada en el commit. |
| Binding del rewind | `kKeys_Rewind`, tecla por defecto `'q'` (libre aquí) vía nueva `Config_GetKeyForCmd` (primera tecla activa de un comando) | En HD-2D el pad no tiene botón para el rewind (`RemapSdlButton` mapea los shoulders a L1/R1): solo tecla, paridad con «no pad button» de ghost; limitación documentada. |
| `Rewind_Record()` | Dentro de la región con mutex de audio ya sostenida, tras `ZeldaRunFrame` en los dos paths del bucle (HighRefresh y normal), gateado con `RewindBound()` | Como ghost; se descarta el buffer si el juego no ha arrancado (`animated_tile_data_src == 0`) o hay replay (`state_recorder.replay_mode`). |
| Mutex del hold | `SDL_LockMutex(g_audio_mutex)` alrededor de `Rewind_Step()` por step y de `Rewind_End()` por frame sin hold | Estructura de timing de ghost (`main.c` 1105-1127, sin `ReverseAudio` ni `frameCtr++`); los `ZeldaApuLock()` internos quedan anidados = no-op EDEADLK, patrón existente en Linux. |
| `Rewind_Clear()` | `ZeldaReset` (primera línea), `LoadSnesState` (primera línea) y rama `'k'` de `PatchCommand` (antes de `StateRecorder_ClearKeyLog`) | Los frames guardados son del juego viejo / del keylog viejo. |
| Semántica de steps | Portar fiel el off-by-one de ghost (el primer step es resync; el registro pushado en `Record(N)` lleva el keylog de `Record(N-1)`) | Verificado contra el código de ghost; el test dev lo confirma byte a byte. |
| Cheats | Módulo nuevo `src/hd_cheats.c/h` que lee `g_hd2d_prefs` en vez de `g_config.cheats`; teclas gateadas con prefs; nueva tecla `kKeys_CheatKillLink` = Ctrl+K → `Cheats_RequestKill()` | Sin arrastrar el renderer 2D de ghost ni `hd_menu`; diffs mínimos adaptados al estilo HD-2D; `Cheats_BeforeFrame/AfterFrame` en `ZeldaRunFrame`. |
| Exposiciones para el módulo | `saveFunc/loadFunc/LoadFuncState`, `SaveSnesState`, `InternalSaveLoad`, `EmuSynchronizeWholeState` y `StateRecorder` (`state_recorder` pasa a no-static) en `zelda_rtl.h` | El rewind de ghost vive en el mismo TU que el estado; aquí `hd_rewind.c` es un módulo separado. Su estático homónimo de `zelda_cpu_infra.c` pasa a `EmuSyncAll` (colisión de nombre, sin efecto externo). |

#### Cambios en `~/zelda3-hd2d` (rama `hd2d-merge`)

Cheats (`5e6799c`, 12 ficheros, +231/−14):

- `src/hd_cheats.c/h` nuevos (portado de ghost, adaptado a `g_hd2d_prefs`).
- `src/config.h/c`: `kKeys_CheatKillLink` (Ctrl+K).
- `src/main.c`: gates de las teclas con prefs y el caso de la tecla nueva en `HandleCommand_Locked`.
- `src/player.c` (`Link_ControlHandler` kill/vida infinita, `DungeonPitDoDamage`), `src/overworld.c` (`TakeDamageFromPit`), `src/sprite.c` (`Sprite_HitTimer31`, `Sprite_GiveDamage`): hooks.
- `src/zelda_rtl.c`: `Cheats_BeforeFrame/AfterFrame` en `ZeldaRunFrame`.
- `hd2d/settings.h/cpp`: 10 prefs `cheat_*` + página «TRUCOS» (11 kEntries).
- `hd2d/dev.c`: modo `cheats`.

Rewind (`43bb735`, 9 ficheros, +417/−29):

- `src/hd_rewind.c/h` nuevos: el módulo (ring de 60*60 frames, límite 256 MiB, parches incrementales).
- `src/zelda_rtl.h/c`: exposiciones nuevas y `Rewind_Clear()` en los tres puntos.
- `src/config.h/c`: `kKeys_Rewind`, tecla default `'q'`, `Config_GetKeyForCmd`.
- `src/main.c`: `g_rewind_held`, `RewindBound()`, bloque hold (hasta 3 steps por frame mostrado) y `Rewind_Record()` tras `ZeldaRunFrame` en los dos paths.
- `src/zelda_cpu_infra.c`: estático `EmuSynchronizeWholeState` → `EmuSyncAll`.
- `hd2d/dev.c`: modo `rewind <frames> <steps>`.

#### Verificación, commits y push

- `make -j4`: **OK** con `-Werror` (los dos commits).
- Smoke: `SDL_AUDIODRIVER=dummy xvfb-run -a timeout 12 ./zelda3` → **EXIT=124** y `HdAchievements: 109 definiciones, 109 activadas, 0 ya desbloqueadas`.
- Cheats: `./zelda3 --hd2d-dev cheats` → «cheats ok» (getters con las prefs, magia restaurada con cheat on y no con cheat off, cleanup de passa-muri, `RequestKill/TakeKill` una sola vez y solo en módulos 7/9/14, nunca con hearts 0); roundtrip de prefs verificado con `KEEPSETTINGS=1` (Load parsea las 10 líneas y Save las escribe), `saves/hd2d_settings.txt` restaurado después (no tracked).
- Rewind: `./zelda3 --hd2d-dev rewind 3 2` (con `frames == steps+1` se verifica además el agotamiento: sin nada más atrás, `Rewind_Step` devuelve false), `rewind 5 3` y `rewind 4 1` → «rewind ok»: replay de la ref 0 hasta el gameplay, se corta el replay (`StateRecorder_StopReplay`), 10 frames de asentarse, se graban los frames y se compara **byte a byte** el estado SNES tras volver con el estado esperado (`SaveSnesState` de ambos; la primera diferencia se imprime si la hay).
- Nota de proceso: el primer intento del commit de cheats (`854136c`) normalizó 6 ficheros CRLF a LF y contaminó el diff; se descartó con `git reset HEAD~1` y se rehízo como `5e6799c` respetando los line-endings de cada fichero (los edit scripts son line-ending aware con asserts de unicidad).
- Commits: `5e6799c5834fe9e4d04f88d9259170383ab5470e` («Fase 1: los 10 cheats de ghost19880 como opciones del menu HD-2D») y `43bb7359831514780f54f05f6e04b96f40f463af` («Fase 1: el rewind de ghost19880 (un minuto de frames, tecla Q)»).
- Push: `git push fork hd2d-merge` → `21afcb5..43bb735` a `https://github.com/arcadematicas/zelda3.git` (sin force).

### Fase 1 — avance (merge upstream v1.4.2, f4be819)

- Upstream promptnpray pasó de `1f12899` (v1.4.1) a `f4be819` (v1.4.2 + 7 commits): 12 commits, 33 ficheros. Trae: menú de ajustes en 12 idiomas (`hd2d/texts.c/.h`, `menu_font.h`, `tools/menu_font.py`), estados guardados en el menú + quick save/load/reset en el mando (`hd2d/states.*`), página Gameplay para `[Features]`, página de cámara nueva (altura, ángulo, cámara recta), campamento del puente en 3D, mejores formas en casas/mazmorras/exterior, fix del camino al bosque y terreno.
- Merge en `hd2d-merge` (`arcadematicas/zelda3`): `f200a1b` normaliza `src/main.c` a CRLF (la Fase 1 lo había dejado en LF) + `ddb358d` merge (push `fork hd2d-merge` OK, sin force). Conflictos: `.gitignore`, `first_start.c`, `language.c`, `notice.cpp`, `settings.cpp`, `settings.h` (y `src/main.c` se fusionó solo tras la normalización).
- Resolución: se adopta el sistema de 12 idiomas de upstream (`Hd2d_T(de,en)` + tabla `kTexts` + `Entry[2]`/`Say()`); nuestras opciones y etiquetas pasan a ese formato y se añaden 27 entradas a `kTexts` (es + 9 idiomas, incluida la cabecera del banner de logros). Compatibilidad de carga de `german` 0/1/2 -> `menu_language` EN/DE/ES y de nuestras claves (`items_x/lr`, `extended_inventory`, `cheat_*`, `aspect`, `high_refresh`, `achievements`). Banner de logros VWF, hooks de logros/rewind/>60 Hz y `--hd2d-dev cheats|rewind` conservados. `ApplyRules()` ampliado con `kFeatures0_ExtendedInventory`; `kDefaults` conserva aspecto/`high_refresh` y restablece logros=1 e items.
- Verificación: `make -j4` (-Werror) OK; smoke EXIT=124 + `HdAchievements: 109 definiciones, 109 activadas, 0 ya desbloqueadas`; `--hd2d-dev cheats` -> cheats ok; `--hd2d-dev rewind 3 2` y `4 1` -> rewind ok; un settings de usuario anterior carga y se reescribe con `menu_language` y las claves nuevas.
