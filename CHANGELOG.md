# Changelog — Zelda 3 HD (arcadematicas)

## 2026.12.05 — Linux x86_64 / ARM64 + Windows

Release con los tres binarios del fork, construidos desde `linux-hd-ra-local`
(`fd02e6f` y siguientes).

### Rumble

- Rumble base con los momentos del juego y del port: golpes, caídas,
  bombas, super bombas, Hookshot, rocas, hielo, terremotos, aperturas de
  dungeon, jefes, estatuas, pájaro del veleta y medallones.
- Añadidos pulsos para **golpe a enemigo**, **muerte de enemigo**,
  **recibir objeto/cofre** y **espejo/teletransporte**.
- El **latido de vida baja** sale exactamente cuando suena el aviso de vida
  baja, no antes; si el aviso está desactivado, no vibra.
- Añadidos pulsos de **carga de espada**, **carga completa** y **liberación
  del ataque circular** (incluida la Giravolta Tornado).
- En mandos de dos motores se usa también el motor ligero; los de un solo
  motor lo ignoran.
- Niveles de vibración: 0 apagado, 1 ligero, 2 medio, 3 fuerte.

### Audio

- Nuevo **volumen independiente para la música MSU1**:
  `Audio → Música MSU → Volumen MSU`, de 0 a 100 % en pasos del 5 %.
- Se guarda como `MSUVolume` en `[Sound]` y solo afecta a las pistas MSU; el
  volumen general (`Volume`) sigue afectando a todo.
- La opción **“Música como A Link Between Worlds”** sigue cambiando solo las
  canciones SPC 13 y 25; con MSU activo, el MSU tiene prioridad y la opción no
  tiene efecto. Para oírla hay que desactivar MSU o usar un pack MSU que ya
  incluya esas versiones.

### Incluido de versiones anteriores

- Logros locales de RetroAchievements (109 definiciones), sin ROM ni datos
  del set en el binario.
- Menús, opciones, HUD y avisos en español; selector de sprites `.zspr`.
- Menú moderno de objetos/equipo, shaders CRT MIT y opciones de pantalla,
  VSync y renderizado.
- Launcher Linux y soporte de MSU/MSU Deluxe/OPUZ.
- Builds Linux x86_64, Linux ARM64 y Windows x86_64.

### Notas

- Los binarios no incluyen la ROM ni `zelda3_assets.dat`; se generan a partir
  de la ROM USA propia.
- Windows se ha probado con Wine; la vibración física depende del mando y del
  sistema.
- ARM64 está compilado en contenedor Debian arm64; probar en la Odin antes de
  darlo por validado en hardware.
