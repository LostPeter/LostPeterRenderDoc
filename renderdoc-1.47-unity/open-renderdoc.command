#!/bin/bash
# Primary Release GUI with GL, Vulkan and native Metal capture.
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
export RENDERDOC_BUILD_DIR="${RENDERDOC_BUILD_DIR:-$PROJECT_DIR/build/macos-${RENDERDOC_ARCH:-$(uname -m)}-make-release}"
if [ ! -x "$RENDERDOC_BUILD_DIR/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc" ]; then
  echo "Build this Release GUI with ./build-renderdoc-macos.sh first." >&2
  echo "The separate Debug GUI is available via ./open-metal-internal.command." >&2
  exit 2
fi
exec "${RENDERDOC_LAUNCH_PYTHON:-python3}" "$PROJECT_DIR/scripts/run-renderdoc.py" --gui "$@"
