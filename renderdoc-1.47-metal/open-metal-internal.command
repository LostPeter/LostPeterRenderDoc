#!/bin/bash
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
export RENDERDOC_BUILD_DIR="$PROJECT_DIR/build/macos-${RENDERDOC_ARCH:-$(uname -m)}-metal-internal-debug"
exec "${RENDERDOC_LAUNCH_PYTHON:-python3}" "$PROJECT_DIR/scripts/run-renderdoc.py" --gui "$@"
