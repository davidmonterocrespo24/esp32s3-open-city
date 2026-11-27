#!/usr/bin/env python3
"""Bake the people sprites (open_city/person_sprites.h).

1. Downloads the CC0 Universal Animation Library (Quaternius) from
   OpenGameArt into assets/third_party/ if it is not there yet.
2. Builds tools/sprite_baker/baker with g++.
3. Runs it on the pack's glTF mannequin.

    python tools/bake_people.py [--preview out.ppm]
"""
import os
import subprocess
import sys
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
THIRD = os.path.join(ROOT, "assets", "third_party")
ZIP = os.path.join(THIRD, "ual_standard.zip")
URL = "https://opengameart.org/sites/default/files/universal_animation_librarystandard.zip"
MEMBER = "Animation Library[Standard]/Godot/AnimationLibrary_Godot_Standard.glb"
GLB = os.path.join(THIRD, MEMBER)
BAKER_DIR = os.path.join(ROOT, "tools", "sprite_baker")
BAKER = os.path.join(BAKER_DIR, "baker.exe" if os.name == "nt" else "baker")
OUT = os.path.join(ROOT, "open_city", "person_sprites.h")


def main():
    os.makedirs(THIRD, exist_ok=True)
    if not os.path.exists(GLB):
        if not os.path.exists(ZIP):
            print("downloading", URL)
            urllib.request.urlretrieve(URL, ZIP)
        with zipfile.ZipFile(ZIP) as z:
            z.extract(MEMBER, THIRD)
            z.extract("Animation Library[Standard]/License.txt", THIRD)
    src = os.path.join(BAKER_DIR, "baker.cpp")
    if not os.path.exists(BAKER) or os.path.getmtime(BAKER) < os.path.getmtime(src):
        subprocess.check_call(["g++", "-O2", "-std=c++17", src, "-o", BAKER])
    args = [BAKER, GLB, OUT]
    if "--preview" in sys.argv:
        args.append(sys.argv[sys.argv.index("--preview") + 1])
    subprocess.check_call(args)


if __name__ == "__main__":
    main()
