#!/usr/bin/env python3
"""Zip libHudKit.so, manifest.json, and icon.png into a .levipack after sanity checks.

Usage: package.py <libHudKit.so> <manifest.json> <icon.png> <out.levipack>
"""
import json
import subprocess
import sys
import zipfile
from pathlib import Path

if len(sys.argv) != 5:
    sys.exit("Usage: package.py <lib.so> <manifest.json> <icon.png> <out.levipack>")

lib, manifest_path, icon_path, out = map(Path, sys.argv[1:5])
manifest = json.loads(manifest_path.read_text())
data = lib.read_bytes()
icon_data = icon_path.read_bytes()

if data[:4] != b"\x7fELF" or int.from_bytes(data[18:20], "little") != 0xB7:
    sys.exit(f"{lib} is not an arm64 ELF library")
if icon_data[:8] != b"\x89PNG\r\n\x1a\n":
    sys.exit(f"{icon_path} is not a valid PNG image")
if manifest.get("type") != "preload-native" or manifest.get("entry") != lib.name:
    sys.exit("manifest.json must have type 'preload-native' and entry matching the library name")
if manifest.get("icon") != "icon.png":
    sys.exit("manifest.json must specify icon 'icon.png'")

symbols = subprocess.run(["readelf", "--dyn-syms", "-W", str(lib)], capture_output=True, text=True, check=True).stdout
if "PLGetModRegistration" not in symbols:
    sys.exit("PLGetModRegistration is not exported; LeviLauncher cannot load this mod")

out.parent.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    z.write(manifest_path, "manifest.json")
    z.write(lib, lib.name)
    z.write(icon_path, "icon.png")

print(f"Packed {out} ({out.stat().st_size} bytes)")
