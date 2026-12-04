#!/usr/bin/env bash
# Empaqueta los binarios en dist/<nombre>.{zip|tar.gz} con LICENSE, README e instrucciones.
# Uso: package.sh <carpeta de artefactos> <nombre>
set -euo pipefail
ART="$1"; NAME="$2"
OUT="dist/$NAME"
rm -rf dist && mkdir -p "$OUT"
case "$RUNNER_OS" in
  Linux)   cp "$ART/Standalone/Lauki" "$OUT/" ;;
  Windows) cp "$ART/Standalone/Lauki.exe" "$OUT/" ;;
  macOS)   cp -R "$ART/Standalone/Lauki.app" "$OUT/" ;;
esac
cp -R "$ART/VST3/Lauki.vst3" "$ART/LV2/Lauki.lv2" "$OUT/"
cp LICENSE README.md "$OUT/"
cp "packaging/INSTALL-$RUNNER_OS.txt" "$OUT/INSTALL.txt"
cd dist
case "$RUNNER_OS" in
  Linux)   tar czf "$NAME.tar.gz" "$NAME" ;;          # conserva los permisos de ejecución
  Windows) 7z a -tzip -bso0 "$NAME.zip" "$NAME" ;;
  macOS)   ditto -c -k --keepParent "$NAME" "$NAME.zip" ;;  # conserva firmas y enlaces
esac
rm -rf "$NAME"
ls -l
