#!/usr/bin/env bash
# Builds the VorteX FPS Decky plugin and packs VorteX-FPS.zip (Decky → Developer → Install plugin from ZIP).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/decky/vortex-fps"
OUT="$(realpath -m "${OUT:-$ROOT/VorteX-FPS.zip}")"
(cd "$SRC" && npm ci --no-audit --no-fund --silent && npm run build --silent)
TMP="$(mktemp -d)"
mkdir -p "$TMP/vortex-fps/dist"
cp "$SRC/dist/index.js" "$TMP/vortex-fps/dist/"
cp "$SRC/main.py" "$SRC/plugin.json" "$SRC/package.json" "$SRC/LICENSE" "$SRC/README.md" "$TMP/vortex-fps/"
rm -f "$OUT"
(cd "$TMP" && python3 -c "
import zipfile, os, sys
z = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED)
for d, _, fs in os.walk('vortex-fps'):
    for f in sorted(fs):
        z.write(os.path.join(d, f))
z.close()" "$OUT")
rm -rf "$TMP"
echo "-> $OUT"
