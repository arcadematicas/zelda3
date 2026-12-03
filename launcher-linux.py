#!/usr/bin/env python3
"""Launcher Linux mínimo para Zelda 3 HD (CalvOS).
Edita zelda3.ini sin perder comentarios y lanza ./zelda3.
"""
import os
import shutil
import subprocess
import tkinter as tk
from pathlib import Path
from tkinter import messagebox, ttk

ROOT = Path(__file__).resolve().parent
INI = ROOT / "zelda3.ini"
GAME = ROOT / "zelda3"
SAVES = ROOT / "saves"
BADGES = SAVES / "badges"

ASPECTS = ["4:3", "16:9", "18:9"]
ASPECT_VALUES = {"4:3": "4:3", "16:9": "16:9, unchanged_sprites, extend_y", "18:9": "18:9, unchanged_sprites, extend_y"}
SHADERS = ["None", "Four Swords", "CRT MIT", "Custom"]
SHADER_VALUES = {
    "None": "",
    "Four Swords": "shaders/foursword/foursword.glslp",
    "CRT MIT": "shaders/crt-mit/crt-mit.glslp",
}
LANGUAGES = ["es", "it", "en"]
SPRITE_DIR = ROOT / "sprites-gfx/snes/zelda3/link/sheets"
SPRITES = ["Original"] + sorted(
    str(p.relative_to(ROOT)) for p in SPRITE_DIR.glob("*.zspr")
) if SPRITE_DIR.is_dir() else ["Original"]


def read_ini():
    if not INI.exists():
        return []
    return INI.read_text(encoding="utf-8", errors="replace").splitlines()


def get_value(lines, section, key, default=""):
    in_section = False
    for line in lines:
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            in_section = s[1:-1].lower() == section.lower()
            continue
        if in_section and "=" in line and not s.startswith("#"):
            k, v = line.split("=", 1)
            if k.strip().lower() == key.lower():
                return v.strip()
    return default


def set_value(lines, section, key, value):
    out, in_section, done = [], False, False
    for line in lines:
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            if in_section and not done:
                out.append(f"{key} = {value}")
                done = True
            in_section = s[1:-1].lower() == section.lower()
            out.append(line)
            continue
        if in_section and "=" in line and not s.startswith("#"):
            k = line.split("=", 1)[0].strip()
            if k.lower() == key.lower():
                out.append(f"{key} = {value}")
                done = True
                continue
        out.append(line)
    if not done:
        out.append("")
        out.append(f"[{section}]")
        out.append(f"{key} = {value}")
    return out


def remove_value(lines, section, key):
    out, in_section = [], False
    for line in lines:
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            in_section = s[1:-1].lower() == section.lower()
            out.append(line)
            continue
        if in_section and "=" in line and not s.startswith("#"):
            k = line.split("=", 1)[0].strip()
            if k.lower() == key.lower():
                continue
        out.append(line)
    return out


class Launcher(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Zelda 3 HD - Launcher Linux")
        self.geometry("620x520")
        self.lines = read_ini()
        self.vars = {}
        self._build()

    def _combo(self, parent, label, values, key, section, default):
        frame = ttk.Frame(parent)
        frame.pack(fill="x", pady=3)
        ttk.Label(frame, text=label, width=24).pack(side="left")
        var = tk.StringVar(value=get_value(self.lines, section, key, default))
        combo = ttk.Combobox(frame, textvariable=var, values=values, state="readonly")
        combo.pack(side="left", fill="x", expand=True)
        self.vars[key] = (section, var)
        return var

    def _check(self, parent, label, key, section, default="1"):
        frame = ttk.Frame(parent)
        frame.pack(fill="x", pady=3)
        var = tk.BooleanVar(value=get_value(self.lines, section, key, default).lower() not in ("0", "false", "no", ""))
        ttk.Checkbutton(frame, text=label, variable=var).pack(side="left")
        self.vars[key] = (section, var)
        return var

    def _build(self):
        pad = ttk.Frame(self, padding=12)
        pad.pack(fill="both", expand=True)
        ttk.Label(pad, text="Pantalla y rendimiento", font=("TkDefaultFont", 11, "bold")).pack(anchor="w")
        self._combo(pad, "Modo de pantalla", ["0 - Ventana", "1 - Borderless", "2 - Exclusivo"], "Fullscreen", "Graphics", "2")
        self._combo(pad, "Escala de ventana", [str(i) for i in range(0, 11)], "WindowScale", "Graphics", "0")
        self._combo(pad, "Relación de aspecto", ASPECTS, "ExtendedAspectRatio", "Graphics", "18:9")
        self._combo(pad, "Renderer", ["SDL", "OpenGL"], "OutputMethod", "Graphics", "OpenGL")
        self._check(pad, "Filtro lineal/CRT", "LinearFiltering", "Graphics", "0")
        self._check(pad, "PPU optimizada", "NewRenderer", "Graphics", "1")
        self._check(pad, "Disable frame delay", "DisableFrameDelay", "Graphics", "1")

        ttk.Separator(pad).pack(fill="x", pady=8)
        ttk.Label(pad, text="Audio, shader e idioma", font=("TkDefaultFont", 11, "bold")).pack(anchor="w")
        self._check(pad, "MSU activado", "EnableMSU", "Sound", "true")
        self._combo(pad, "Shader", SHADERS, "Shader", "Graphics", "Four Swords")
        self._combo(pad, "Idioma", LANGUAGES, "Language", "General", "es")
        self._combo(pad, "Sprite de Link", SPRITES, "LinkGraphics", "Graphics", "Original")

        ttk.Separator(pad).pack(fill="x", pady=8)
        info = ttk.Label(pad, text="", justify="left")
        info.pack(anchor="w")
        def refresh_info():
            rom = ROOT / "zelda3.sfc"
            assets = ROOT / "zelda3_assets.dat"
            info.config(text=f"ROM: {'OK' if rom.exists() else 'FALTA'}   assets: {'OK' if assets.exists() else 'FALTA'}\n"
                             f"MSU: {'OK' if (ROOT/'msu').is_dir() else 'FALTA'}   badges: {len(list(BADGES.glob('*.png'))) if BADGES.is_dir() else 0}")
        refresh_info()

        buttons = ttk.Frame(pad)
        buttons.pack(fill="x", pady=10)
        ttk.Button(buttons, text="Guardar", command=self.save).pack(side="left", padx=4)
        ttk.Button(buttons, text="Backup saves", command=self.backup).pack(side="left", padx=4)
        ttk.Button(buttons, text="Lanzar Zelda 3", command=self.launch).pack(side="right", padx=4)
        ttk.Button(buttons, text="Salir", command=self.destroy).pack(side="right", padx=4)

    def save(self):
        lines = self.lines
        for key, (section, var) in self.vars.items():
            val = var.get()
            if key == "Fullscreen":
                val = val.split(" ")[0]
            elif key == "ExtendedAspectRatio":
                val = ASPECT_VALUES.get(val, val)
            elif key == "Shader":
                val = SHADER_VALUES.get(val, get_value(self.lines, "Graphics", "ShaderCustom", ""))
                if val == "" and self.vars["Shader"][1].get() == "None":
                    val = "none"
            elif key == "LinkGraphics":
                if val == "Original":
                    lines = remove_value(lines, section, key)
                    continue
            elif key in ("LinearFiltering", "NewRenderer", "DisableFrameDelay", "EnableMSU"):
                val = "1" if bool(var.get()) else ("false" if key == "EnableMSU" else "0")
            lines = set_value(lines, section, key, val)
        INI.write_text("\n".join(lines) + "\n", encoding="utf-8")
        self.lines = lines
        messagebox.showinfo("Zelda 3 HD", "Opciones guardadas.\nReinicia el juego si cambias pantalla/renderer.")

    def backup(self):
        if not SAVES.is_dir():
            messagebox.showwarning("Zelda 3 HD", "No hay carpeta saves.")
            return
        dest = ROOT / "backup-saves-launcher"
        n = 1
        while dest.exists():
            n += 1
            dest = ROOT / f"backup-saves-launcher-{n}"
        shutil.copytree(SAVES, dest)
        messagebox.showinfo("Zelda 3 HD", f"Backup creado en {dest.name}")

    def launch(self):
        if not GAME.exists():
            messagebox.showerror("Zelda 3 HD", "No encuentro ./zelda3")
            return
        self.save()
        subprocess.Popen([str(GAME)], cwd=str(ROOT))


if __name__ == "__main__":
    Launcher().mainloop()
