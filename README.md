# Zelda3 HD

<img width="500" height="281" alt="1" src="https://github.com/user-attachments/assets/19eab9e1-434d-43e4-90c5-94d5687f567f" /><img width="500" height="281" alt="2" src="https://github.com/user-attachments/assets/21cb7b08-5f86-418b-8358-69e9ede154ad" />
<img width="500" height="281" alt="3" src="https://github.com/user-attachments/assets/3ec82cdd-2d1d-4b87-9434-9c76fadb321a" /><img width="500" height="281" alt="4" src="https://github.com/user-attachments/assets/6c454737-e0ee-4412-bda1-60fc1925549a" />

> 🇮🇹 *Versione italiana più sotto.*

A fork of [snesrev/zelda3](https://github.com/snesrev/zelda3), the C reimplementation of *A Link to the Past*, with "HD" improvements inspired by *Link's Awakening* (Switch), *Four Swords Adventures* and the GBA version.

Every improvement is optional and off by default: turn it on from the [launcher](https://github.com/ghost19880/Zelda-3-Launcher-HD) or from the in-game options menu (**Esc** or right stick click). The HD effects, smoothness above 60 Hz, dynamic lighting, the continuous world and fast transitions need the optimized PPU (`NewRenderer = 1`).

## What's new

**Look**
- Dynamic lighting, realistic water and waterfalls, heat and flames, light rays, improved rain and fog, the room below in pits, soft shadows and blur behind menus.
- *Four Swords Adventures* shader (`shaders/foursword`), 3D Triforce and crystals, smoothness above 60 Hz.
- Wide screen (16:9, 16:10, 3:2, 18:9), also in special areas; fewer flashes like the 3DS Virtual Console or like the GBA.

**Interface**
- Modern HUD or GBA HUD, modern item menu, modern dungeon map with a mini map in the bottom right corner, improved and progressive world map, dungeon names, sharp or modern dialogue text, button hints.
- In-game options menu grouped like the launcher, with keyboard and controller remapping and quick saves.

**Gameplay**
- Fast transitions and the **continuous world**: outdoors you see the neighbouring areas and the whole world stays active.
- Items on X, L and R; extended inventory (6 columns as on GBA); sword and items as on GBA; items as in *Four Swords Adventures*; fire and ice on grass and bushes.
- From the GBA version: the **Palace of the Four Sword**, Hurricane Spin, enchanted rocks, the Dark World shops and the Ice Palace; also the Gold Medicine of *BS Zelda* and the map like *A Link Between Worlds*.
- Hero Mode, achievements, controller rumble, rewind (M) and cheats.
- Bug fixes in three groups, minor, game changing and GBA: [list on the wiki](https://github.com/ghost19880/zelda3/wiki/Bug-fixes).

**Languages**
- Dialogues in every language of the original releases. Menus, HUD and ending in English, Italian, French, German and Spanish.
- Italian: fan translation from the Japanese text in [zelda3-italiano](https://github.com/ghost19880/zelda3-italiano), downloaded by the launcher.

## Getting started

Download the [launcher](https://github.com/ghost19880/Zelda-3-Launcher-HD/releases/latest), point it to your US ROM and it does the rest. Choose the improvements in **Settings**.

To build by hand use `build_msvc.bat` (Visual Studio Build Tools) or the steps of [snesrev/zelda3](https://github.com/snesrev/zelda3#building). Every option is described in `zelda3.ini`.

**Keys:** Esc options menu, M rewind (while held), + and - zoom of the map (while held, with the continuous world), Tab turbo, Shift+F1-F10 save and F1-F10 load a snapshot, Alt+Enter full screen. All of them can be changed in the launcher or in `zelda3.ini`.

You need your own US ROM: this repository contains no game data. Licensed under the MIT license (see `LICENSE.txt`), like snesrev/zelda3.

---

## Versione italiana

Fork di [snesrev/zelda3](https://github.com/snesrev/zelda3), la reimplementazione in C di *A Link to the Past*, con migliorie "HD" ispirate a *Link's Awakening* per Switch, a *Four Swords Adventures* e alla versione GBA.

Ogni miglioria è facoltativa e spenta di base: la accendi dal [launcher](https://github.com/ghost19880/Zelda-3-Launcher-HD) o dal menu opzioni nel gioco (**Esc** o clic della levetta destra). Effetti HD, fluidità oltre i 60 Hz, illuminazione dinamica, mondo continuo e transizioni rapide richiedono la PPU ottimizzata (`NewRenderer = 1`).

## Novità

**Aspetto**
- Illuminazione dinamica, acqua e cascate realistiche, calore e fiamme, raggi di luce, pioggia e nebbia migliorate, la stanza di sotto nelle buche, ombre morbide e sfocatura dietro i menu.
- Shader *Four Swords Adventures* (`shaders/foursword`), Triforza e cristalli in 3D, fluidità oltre i 60 Hz.
- Schermo largo (16:9, 16:10, 3:2, 18:9), anche nelle aree speciali; meno flash come la Virtual Console 3DS o come la GBA.

**Interfaccia**
- HUD moderno o HUD GBA, menu strumenti moderno, mappa dei labirinti moderna con una mini mappa in basso a destra, mappa del mondo migliorata e progressiva, nomi dei labirinti, testo dei dialoghi nitido o moderno, suggerimenti dei tasti.
- Menu opzioni nel gioco diviso come il launcher, con rimappatura di tastiera e controller e salvataggi rapidi.

**Gioco**
- Transizioni rapide e **mondo continuo**: all'aperto si vedono le aree vicine e tutto il mondo resta attivo.
- Strumenti su X, L e R; inventario esteso (6 colonne come su GBA); spada e strumenti come su GBA; strumenti come in *Four Swords Adventures*; fuoco e ghiaccio su erba e cespugli.
- Dalla versione GBA: il **Palazzo Quadrispada**, la Giravolta Tornado, le rocce incantate, i negozi del Mondo delle Tenebre e il Forte Ghiaccio; in più la Pozione d'oro di *BS Zelda* e la mappa come *A Link Between Worlds*.
- Modalità eroica, obiettivi, vibrazione del controller, riavvolgimento (M) e trucchi.
- Correzioni in tre gruppi, minori, che cambiano il gioco e GBA: [elenco sul wiki](https://github.com/ghost19880/zelda3/wiki/Bug-fixes#italiano).

**Lingue**
- Dialoghi in tutte le lingue delle edizioni originali. Menu, HUD e finale in inglese, italiano, francese, tedesco e spagnolo.
- Italiano: traduzione amatoriale dal testo giapponese in [zelda3-italiano](https://github.com/ghost19880/zelda3-italiano), scaricata dal launcher.

## Per cominciare

Scarica il [launcher](https://github.com/ghost19880/Zelda-3-Launcher-HD/releases/latest), indica la ROM americana e al resto pensa lui. Le migliorie si scelgono in **Impostazioni**.

Per compilare a mano usa `build_msvc.bat` (Visual Studio Build Tools) o i passi di [snesrev/zelda3](https://github.com/snesrev/zelda3#building). Ogni opzione è spiegata in `zelda3.ini`.

**Tasti:** Esc menu opzioni, M riavvolgi (tenuto premuto), Tab turbo, Maiusc+F1-F10 salva e F1-F10 carica uno stato, Alt+Invio schermo intero. Si cambiano tutti dal launcher o in `zelda3.ini`.

Serve una tua ROM americana: questo repository non contiene dati del gioco. Licenza MIT (vedi `LICENSE.txt`), come snesrev/zelda3.
