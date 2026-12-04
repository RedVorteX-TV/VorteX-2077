#!/usr/bin/env bash
# Packs build/ into CyberpunkArmada-aarch64.AppImage.
# An AppImage (type 2) is the AppImage runtime for the target CPU followed by a squashfs of the AppDir; this script
# builds it with mksquashfs (squashfs-tools), so no appimagetool is needed. RUNTIME = path of the official aarch64
# runtime (github.com/AppImage/type2-runtime, file runtime-aarch64).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${BUILD:-$ROOT/build}"
OUT="${OUT:-$ROOT/CyberpunkArmada-aarch64.AppImage}"
APPDIR="$BUILD/AppDir"
PKG="$ROOT/linux/packaging"
SYSLIB="${SYSLIB:-/usr/lib/aarch64-linux-gnu}"
RUNTIME="${RUNTIME:?set RUNTIME to the aarch64 AppImage runtime file}"

rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib/sdl-fallback" "$APPDIR/usr/share/doc/cyberpunk-armada"
cp "$BUILD/cyberpunk-armada" "$APPDIR/usr/bin/"
cp "$BUILD/libcyp_lsfg.so" "$APPDIR/usr/lib/"
STRIP="$(command -v llvm-strip-18 || command -v llvm-strip || true)"
[ -n "$STRIP" ] && "$STRIP" --strip-debug "$APPDIR/usr/bin/cyberpunk-armada" "$APPDIR/usr/lib/libcyp_lsfg.so"
# Fallback SDL2 (used only when the system has none) and the libraries it needs that a gaming image may lack.
for lib in libSDL2-2.0.so.0 libsamplerate.so.0 libdecor-0.so.0; do
    if [ -e "$SYSLIB/$lib" ]; then cp -L "$SYSLIB/$lib" "$APPDIR/usr/lib/sdl-fallback/"; fi
done
install -m 755 "$PKG/AppRun" "$APPDIR/AppRun"
cp "$PKG/cyberpunk-armada.desktop" "$PKG/cyberpunk-armada.png" "$APPDIR/"
ln -sf cyberpunk-armada.png "$APPDIR/.DirIcon"
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY_NOTICES.md" "$APPDIR/usr/share/doc/cyberpunk-armada/"
[ -e "$ROOT/linux/README.md" ] && cp "$ROOT/linux/README.md" "$APPDIR/usr/share/doc/cyberpunk-armada/"

SQ="$BUILD/appdir.squashfs"
rm -f "$SQ"
mksquashfs "$APPDIR" "$SQ" -root-owned -noappend -comp zstd -quiet
cat "$RUNTIME" "$SQ" > "$OUT"
chmod 755 "$OUT"
rm -f "$SQ"
echo "-> $OUT ($(du -h "$OUT" | cut -f1))"
