#!/usr/bin/env python3
"""Generate src/hd_achievements_data.h from an authenticated RA patch JSON.

The patch comes from RetroAchievements' dorequest.php?r=patch endpoint for
game 355 (A Link to the Past). The Web API key alone is not enough: RA returns
the achievement logic hashed through API_GetGameExtended.
"""
import argparse
import json
from pathlib import Path


def cstr(value):
    s = str(value)
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\r", "").replace("\n", "\\n") + '"'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("patch", help="ra-altp-patch.json")
    ap.add_argument("output", nargs="?", default="src/hd_achievements_data.h")
    args = ap.parse_args()

    data = json.loads(Path(args.patch).read_text(encoding="utf-8"))
    patch = data.get("PatchData") or data
    achievements = patch.get("Achievements")
    if isinstance(achievements, dict):
        achievements = list(achievements.values())

    # RA appends a synthetic entry to patch responses.
    achievements = [a for a in achievements if not str(a.get("Title", "")).startswith("Warning: Unknown Emulator")]
    ids = [int(a["ID"]) for a in achievements]
    if len(ids) != len(set(ids)):
        raise SystemExit("duplicate achievement IDs")
    for a in achievements:
        if not a.get("MemAddr") or not a.get("Title"):
            raise SystemExit(f"incomplete achievement {a.get('ID')}")

    lines = [
        "/* Generated from RetroAchievements patch for game 355 (A Link to the Past).",
        " * Definitions are from RetroAchievements; regenerate with",
        " * tools/ra/generate_achievements.py. Do not edit by hand. */",
        "#ifndef HD_ACHIEVEMENTS_DATA_H",
        "#define HD_ACHIEVEMENTS_DATA_H",
        "",
        "#include <stdint.h>",
        "",
        "typedef struct HdAchievementDef {",
        "  uint32_t id;",
        "  const char *title;",
        "  const char *description;",
        "  const char *memaddr;",
        "  uint16_t points;",
        "  const char *type;",
        "} HdAchievementDef;",
        "",
        "static const HdAchievementDef kHdAchievementDefs[] = {",
    ]
    for a in achievements:
        lines.append("  { %d, %s, %s, %s, %d, %s }," % (
            int(a["ID"]), cstr(a.get("Title", "")), cstr(a.get("Description", "")),
            cstr(a.get("MemAddr", "")), int(a.get("Points", 0)), cstr(a.get("Type", "")),
        ))
    lines += [
        "};",
        "",
        "#define kHdAchievementCount (sizeof(kHdAchievementDefs) / sizeof(kHdAchievementDefs[0]))",
        "",
        "#endif",
        "",
    ]
    Path(args.output).write_text("\n".join(lines), encoding="utf-8")
    print(f"{args.output}: {len(achievements)} achievements")


if __name__ == "__main__":
    main()
