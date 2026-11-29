#!/usr/bin/env bash
# Próxima versão a publicar, a partir do CMakeLists.txt e das tags v* do repositório.
#  - Se a versão do CMakeLists.txt (ex.: 1.1.0) ainda não tem tag, é ela.
#  - Senão, é o próximo patch depois da maior tag com o mesmo X.Y (1.1.0 -> 1.1.1 -> 1.1.2...).
# Para começar uma versão nova (1.2.0, 2.0.0), basta mudar project(Milion VERSION ...).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BASE="$(sed -n 's/^project(Milion VERSION \([0-9]*\.[0-9]*\.[0-9]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[ -n "$BASE" ] || { echo "versão não encontrada no CMakeLists.txt" >&2; exit 1; }
cd "$ROOT"
if ! git rev-parse -q --verify "refs/tags/v$BASE" > /dev/null; then
    echo "$BASE"
    exit 0
fi
MM="${BASE%.*}"
ULTIMO="$(git tag --list "v$MM.*" | sed "s/^v$MM\.//" | grep -E '^[0-9]+$' | sort -n | tail -n1)"
echo "$MM.$((ULTIMO + 1))"
