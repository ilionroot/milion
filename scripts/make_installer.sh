#!/usr/bin/env bash
# Gera dist/Milion-<versão>.pkg com AU, VST3 e o app Standalone.
# Uso: scripts/make_installer.sh [pasta_do_build]   (padrão: build)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$ROOT/build}"
ART="$BUILD/Milion_artefacts/Release"
VERSION="$(sed -n 's/^project(Milion VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
OUT="$ROOT/dist"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

for f in "$ART/AU/Milion.component" "$ART/VST3/Milion.vst3" "$ART/Standalone/Milion.app"; do
    [ -e "$f" ] || { echo "Faltando: $f (compile antes: cmake --build build)"; exit 1; }
done

mkdir -p "$WORK/au" "$WORK/vst3" "$WORK/app" "$OUT"
cp -R "$ART/AU/Milion.component" "$WORK/au/"
cp -R "$ART/VST3/Milion.vst3" "$WORK/vst3/"
cp -R "$ART/Standalone/Milion.app" "$WORK/app/"

pkgbuild --root "$WORK/au"   --install-location "/Library/Audio/Plug-Ins/Components" \
         --identifier "audio.milion.au"   --version "$VERSION" "$WORK/milion-au.pkg"
pkgbuild --root "$WORK/vst3" --install-location "/Library/Audio/Plug-Ins/VST3" \
         --identifier "audio.milion.vst3" --version "$VERSION" "$WORK/milion-vst3.pkg"
pkgbuild --root "$WORK/app"  --install-location "/Applications" \
         --identifier "audio.milion.app"  --version "$VERSION" "$WORK/milion-app.pkg"

sed "s/@VERSION@/$VERSION/g" "$ROOT/installer/distribution.xml" > "$WORK/distribution.xml"
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" \
             --resources "$ROOT/installer/resources" "$OUT/Milion-$VERSION.pkg"

echo "Instalador criado: $OUT/Milion-$VERSION.pkg"
