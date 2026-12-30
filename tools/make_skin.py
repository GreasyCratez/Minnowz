#!/usr/bin/env python3
"""Minnowz skin: the Q-Link panel (vertical columns of four, one cell for every knob) on weathered blue metal, with six
mode tabs, the shoal as its live picture, and the family's BENT board.
    python tools/make_skin.py             the live skin over the finished plates (seconds)
    python tools/make_skin.py --render    print and 3D plates first (Blender 5.1, minutes); needed after a change to layout.py
panel/Minnowz/layout.py = pages, columns, colours; panel/Minnowz/art.py = the metal and the live picture; panel/kit = print,
bake and skin (Moorz's copy of the study kit). Writes skins/ and docs/skin-preview/. The Greasy.wtf mark is printed with
panel/kit/gc_mark.py; the BENT board is bent_board.py + bent_spec.py. MIT, (c) 2026 GreasyCratez."""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
root, panel = here.parent, here / "panel"
mine = panel / "Minnowz"

data = json.loads((root / "build/params.json").read_text(encoding="utf8"))
(mine / "params.json").write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf8", newline="\n")
env = dict(os.environ, STUDY="Minnowz", PYTHONUTF8="1", PYTHONDONTWRITEBYTECODE="1", MPC_SDK=os.environ.get("MPC_SDK", str(root.parents[1])))
if "--render" in sys.argv:
    blender = os.environ.get("BLENDER", r"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe")
    subprocess.run([sys.executable, "kit/paint.py"], cwd=panel, env=env, check=True)
    draft = ["--draft"] if "--draft" in sys.argv else []
    subprocess.run([blender, "-b", "--python-exit-code", "1", "-P", "kit/bake.py", "--", "--all"] + draft, cwd=panel, env=env, check=True,
                   stdout=subprocess.DEVNULL)
subprocess.run([sys.executable, "kit/skin.py"], cwd=panel, env=env, check=True)
for made, to in (("skins", root / "skins"), ("preview", root / "docs/skin-preview")):
    shutil.rmtree(to, ignore_errors=True)
    shutil.copytree(mine / made, to)
    shutil.rmtree(mine / made)
