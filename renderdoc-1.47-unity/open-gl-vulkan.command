#!/bin/bash
# Compatibility entry for the primary Release GUI (now also includes native Metal).
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
export RENDERDOC_BUILD_DIR="$PROJECT_DIR/build/macos-${RENDERDOC_ARCH:-$(uname -m)}-make-release"
exec "${RENDERDOC_LAUNCH_PYTHON:-python3}" "$PROJECT_DIR/scripts/run-renderdoc.py" --gui "$@"
