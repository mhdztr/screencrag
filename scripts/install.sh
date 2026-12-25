#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN_DIR="${PREFIX:-$HOME/.local}/bin"

if [[ ! -x "$ROOT/screencrag" ]]; then
    "$ROOT/scripts/build.sh"
fi

mkdir -p "$BIN_DIR"
install -m 755 "$ROOT/screencrag" "$BIN_DIR/screencrag"
echo "Installed ScreenCrag to $BIN_DIR/screencrag"
if ! echo ":$PATH:" | grep -q ":$BIN_DIR:"; then
    echo "Note: add $BIN_DIR to your PATH to run 'screencrag' from anywhere."
fi
