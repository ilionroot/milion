#!/usr/bin/env bash
# Instala o Milion para o seu usuário (não precisa de sudo):
#   VST3 em ~/.vst3 e o app em ~/.local/bin, com atalho no menu de aplicativos.
# Para remover: ./instalar.sh --remover
set -euo pipefail
cd "$(dirname "$0")"

VST3_DIR="$HOME/.vst3"
BIN_DIR="$HOME/.local/bin"
APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"

if [ "${1:-}" = "--remover" ]; then
    rm -rf "$VST3_DIR/Milion.vst3" "$BIN_DIR/Milion" "$APPS_DIR/milion.desktop"
    echo "Milion removido. Seus presets em ~/Music/Milion continuam lá."
    exit 0
fi

mkdir -p "$VST3_DIR" "$BIN_DIR" "$APPS_DIR"
rm -rf "$VST3_DIR/Milion.vst3"
cp -R Milion.vst3 "$VST3_DIR/"
install -m 755 Milion "$BIN_DIR/Milion"
cat > "$APPS_DIR/milion.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Milion
Comment=Processador de voz e violão
Exec=$BIN_DIR/Milion
Terminal=false
Categories=AudioVideo;Audio;
DESKTOP

echo "Pronto!"
echo "  VST3: $VST3_DIR/Milion.vst3 (REAPER, Bitwig, Ardour e outros acham sozinhos)"
echo "  App:  $BIN_DIR/Milion (também no menu de aplicativos)"
