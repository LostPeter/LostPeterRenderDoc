#!/bin/bash
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
export RENDERDOC_METAL_BUILD_GUI=ON
exec "$PROJECT_DIR/build-metal-internal.sh" "$@"
