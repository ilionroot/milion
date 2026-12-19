#!/usr/bin/env bash
# Baixa e instala a versão mais recente do Milion no macOS, sem passar pela
# tela "Privacidade e Segurança".
#
# Por que funciona: o macOS só bloqueia arquivos marcados com "quarentena", e
# essa marca é colocada pelo navegador. Um download feito pelo curl não recebe
# a marca, então o instalador roda direto. O Gatekeeper continua ligado para
# todos os outros apps.
#
# Uso:
#   scripts/atualizar_milion_macos.sh            # instala se houver versão nova
#   scripts/atualizar_milion_macos.sh --forcar   # reinstala mesmo se já estiver em dia
#   scripts/atualizar_milion_macos.sh --pkg arquivo.pkg   # instala um .pkg já baixado
#
# Vai pedir a senha do Mac uma vez (é a mesma que você usa para entrar no Mac).
set -euo pipefail

REPO="ilionroot/milion"
AU="/Library/Audio/Plug-Ins/Components/Milion.component"
VST3="/Library/Audio/Plug-Ins/VST3/Milion.vst3"
APP="/Applications/Milion.app"

FORCAR=0
PKG_LOCAL=""
while [ $# -gt 0 ]; do
    case "$1" in
        --forcar) FORCAR=1 ;;
        --pkg) PKG_LOCAL="${2:?faltou o caminho do .pkg}"; shift ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "Opção desconhecida: $1"; exit 1 ;;
    esac
    shift
done

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

instalada="$(pkgutil --pkg-info audio.milion.au 2>/dev/null | sed -n 's/^version: //p' || true)"

if [ -n "$PKG_LOCAL" ]; then
    PKG="$TMP/Milion.pkg"
    cp "$PKG_LOCAL" "$PKG"
    echo "Instalando $PKG_LOCAL"
else
    echo "Procurando a versão mais recente em github.com/$REPO ..."
    json="$(curl -fsSL "https://api.github.com/repos/$REPO/releases/latest")"
    tag="$(printf '%s' "$json" | sed -n 's/.*"tag_name": *"\([^"]*\)".*/\1/p' | head -1)"
    url="$(printf '%s' "$json" | sed -n 's/.*"browser_download_url": *"\([^"]*\.pkg\)".*/\1/p' | head -1)"
    [ -n "$url" ] || { echo "Não achei o .pkg do macOS na release $tag."; exit 1; }
    nova="${tag#v}"
    echo "Versão instalada: ${instalada:-nenhuma}  |  Versão mais recente: $nova"
    if [ "$FORCAR" = 0 ] && [ "$instalada" = "$nova" ]; then
        echo "O Milion já está atualizado. (Use --forcar para reinstalar.)"
        exit 0
    fi
    PKG="$TMP/$(basename "$url")"
    echo "Baixando $(basename "$url") ..."
    curl -fL --progress-bar -o "$PKG" "$url"
fi

# Por garantia, tira qualquer marca de quarentena do pacote.
/usr/bin/xattr -c "$PKG" 2>/dev/null || true

echo
echo "Agora o Mac vai pedir a sua senha (a mesma de entrar no Mac)."
echo "Enquanto você digita, nada aparece na tela. É normal. Digite e aperte Enter."
sudo installer -pkg "$PKG" -target /

# Tira a quarentena dos arquivos instalados e confere a assinatura local.
for b in "$AU" "$VST3" "$APP"; do
    [ -e "$b" ] || continue
    sudo /usr/bin/xattr -dr com.apple.quarantine "$b" 2>/dev/null || true
    if ! codesign --verify --deep "$b" >/dev/null 2>&1; then
        echo "Reassinando localmente: $b"
        sudo codesign --force --deep -s - "$b"
    fi
done

# Faz o macOS reler a lista de plug-ins Audio Unit (GarageBand, Logic).
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true

echo
echo "Conferindo o Audio Unit ..."
if auval -v aufx Mil1 Miln >"$TMP/auval.txt" 2>&1 && grep -q "AU VALIDATION SUCCEEDED" "$TMP/auval.txt"; then
    echo "Pronto! Milion $(pkgutil --pkg-info audio.milion.au | sed -n 's/^version: //p') instalado e validado."
    echo "Feche e abra de novo o GarageBand (ou a sua DAW) para usar a versão nova."
else
    tail -20 "$TMP/auval.txt"
    echo "O Milion foi instalado, mas a validação do Audio Unit falhou (veja acima)."
    exit 1
fi
