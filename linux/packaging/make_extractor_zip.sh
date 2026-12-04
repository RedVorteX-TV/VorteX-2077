#!/usr/bin/env bash
# Packs the Windows extractor for players: VorteX2077-Extractor.zip
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$(realpath -m "${OUT:-$ROOT/VorteX2077-Extractor.zip}")"
TMP="$(mktemp -d)"
D="$TMP/VorteX2077-Extractor"
mkdir -p "$D"
cp "$ROOT/linux/tools/windows/EXTRAER-CYBERPUNK.bat" "$ROOT/linux/tools/windows/extractor.ps1" \
   "$ROOT/linux/tools/windows/LEEME.txt" "$ROOT/linux/tools/gog_mac_extract.py" "$D/"
rm -f "$OUT"
(cd "$TMP" && python3 -c "
import zipfile, os, sys
z = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED)
for f in sorted(os.listdir('VorteX2077-Extractor')):
    z.write('VorteX2077-Extractor/' + f)
z.close()" "$OUT")
rm -rf "$TMP"
echo "-> $OUT"
