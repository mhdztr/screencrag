#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OS="$(uname -s)"

case "$OS" in
    Linux)
        make -C "$ROOT/linux"
        echo "Built $ROOT/screencrag (Linux)"
        ;;
    Darwin)
        make -C "$ROOT/macos"
        echo "Built $ROOT/screencrag (macOS)"
        ;;
    *)
        echo "Unsupported shell OS '$OS'. On Windows run: powershell -ExecutionPolicy Bypass -File .\\build.ps1" >&2
        exit 1
        ;;
esac
