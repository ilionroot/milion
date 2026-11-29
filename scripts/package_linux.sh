#!/usr/bin/env bash
# Gera dist/Milion-<versão>-Linux-x86_64.tar.gz com o VST3, o app Standalone e um instalador simples.
# Uso: scripts/package_linux.sh [pasta_do_build]   (padrão: build)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$ROOT/build}"
ART="$BUILD/Milion_artefacts/Release"
VERSION="$(sed -n 's/^project(Milion VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
ARCH="$(uname -m)"
NAME="Milion-$VERSION-Linux-$ARCH"
OUT="$ROOT/dist"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

for f in "$ART/VST3/Milion.vst3" "$ART/Standalone/Milion"; do
    [ -e "$f" ] || { echo "Faltando: $f (compile antes: cmake --build build)"; exit 1; }
done

mkdir -p "$WORK/$NAME" "$OUT"
cp -R "$ART/VST3/Milion.vst3" "$WORK/$NAME/"
cp "$ART/Standalone/Milion" "$WORK/$NAME/"
strip "$WORK/$NAME/Milion" "$WORK/$NAME/Milion.vst3/Contents/$ARCH-linux/Milion.so" 2>/dev/null || true
cp "$ROOT/installer/linux/instalar.sh" "$ROOT/installer/linux/LEIA-ME.txt" "$WORK/$NAME/"
cp "$ROOT/LICENSE" "$WORK/$NAME/LICENSE.txt"
chmod +x "$WORK/$NAME/instalar.sh" "$WORK/$NAME/Milion"

tar -C "$WORK" -czf "$OUT/$NAME.tar.gz" "$NAME"
echo "Pacote criado: $OUT/$NAME.tar.gz"
