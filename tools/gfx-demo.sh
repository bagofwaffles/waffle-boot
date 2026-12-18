#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Draws the drawing layer's sheets (tools/gfx_demo.c), one for each color
# scheme and font, as PNG files, to check the faces, icons and corners by
# eye. Not tracked: the default directory is under the build directory.
#
# Usage: tools/gfx-demo.sh [output directory]   (default $BUILD/gfx-demo)
#
# Builds the host library (make BUILD=$BUILD, default build), so it runs
# where `make check` does. Needs python3 (standard library only).
set -euo pipefail
cd "$(dirname "$0")/.."
build=${BUILD:-build}
out=${1:-$build/gfx-demo}
make -s BUILD="$build" "$build/host/libwaffle.a"
raw="$build/gfx-demo-raw"
rm -rf "$raw"
mkdir -p "$raw" "$out"
${CC:-cc} -std=c11 -O2 -Isrc -Isrc/include tools/gfx_demo.c "$build/host/libwaffle.a" -o "$raw/gfx-demo"
"$raw/gfx-demo" "$raw"
python3 -I -B -c '
import os, sys
sys.path.insert(0, "tools")
import ui_shots
src, out = sys.argv[1], sys.argv[2]
for name in sorted(os.listdir(src)):
    if name.endswith(".raw"):
        ui_shots.convert(os.path.join(src, name), os.path.join(out, name[:-4] + ".png"), None)
' "$raw" "$out"
