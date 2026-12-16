#!/usr/bin/env bash
# Notas da release em português: texto de docs/releases/vX.Y.Z.md (se existir)
# e a lista de mudanças (títulos dos PRs) desde a tag anterior.
# Uso: scripts/release_notes.sh 1.1.0 [v1.0.0]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSAO="$1"
ANTERIOR="${2:-}"
cd "$ROOT"
REPO="${GITHUB_REPOSITORY:-ilionroot/milion}"

if [ -f "docs/releases/v$VERSAO.md" ]; then
    cat "docs/releases/v$VERSAO.md"
    echo
fi

echo "## Mudanças"
echo
if [ -n "$ANTERIOR" ]; then
    INTERVALO="$ANTERIOR..HEAD"
else
    INTERVALO="HEAD"
fi
git log --no-merges --format='- %s' "$INTERVALO" | sed -E "s|\(#([0-9]+)\)$|([#\1](https://github.com/$REPO/pull/\1))|"
echo
cat <<TXT
## Downloads

| Sistema | Arquivo |
|---|---|
| macOS (Apple Silicon e Intel) | \`Milion-$VERSAO.pkg\`: AU, VST3 e app |
| Windows x64 | \`Milion-$VERSAO-Windows-x64.exe\` (instalador) ou \`.zip\`: VST3 e app |
| Linux x64 | \`Milion-$VERSAO-Linux-x86_64.tar.gz\`: VST3 e app |
| Android (celular) | \`Milion-$VERSAO-Android.apk\`: app para gravar o vídeo e mixar no celular |

Depois de instalar, reinicie a sua DAW. O instalador do macOS ainda não é assinado: na primeira vez, clique com o botão direito no \`.pkg\` e escolha **Abrir**. No Windows, o SmartScreen pode avisar na primeira vez. No Android, abra o \`.apk\` no celular e permita instalar apps desta fonte quando ele pedir.
TXT
if [ -n "$ANTERIOR" ]; then
    echo
    echo "**Comparação completa:** https://github.com/$REPO/compare/$ANTERIOR...v$VERSAO"
fi
