#!/usr/bin/env bash
set -euo pipefail

BIN_DIR="${PREFIX:-$HOME/.local}/bin"

if command -v screencrag >/dev/null 2>&1; then
    screencrag --stop || true
elif [[ -x "$BIN_DIR/screencrag" ]]; then
    "$BIN_DIR/screencrag" --stop || true
fi

rm -f "$BIN_DIR/screencrag"
rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/screencrag.desktop"
rm -f "$HOME/Library/LaunchAgents/com.screencrag.agent.plist"

echo "ScreenCrag stopped and uninstalled."
