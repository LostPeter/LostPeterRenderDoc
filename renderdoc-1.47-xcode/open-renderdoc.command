#!/bin/bash
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
exec "${RENDERDOC_LAUNCH_PYTHON:-python3}" "$PROJECT_DIR/scripts/run-renderdoc.py" --gui "$@"
