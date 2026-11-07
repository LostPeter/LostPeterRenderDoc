#!/bin/bash
# Real GPU integration tests for the experimental internal backend.
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$PROJECT_DIR"
if [ "$#" -ne 1 ] || [ ! -f "$1" ]; then
  echo "Usage: $0 /absolute/path/to/a/macOS/shader.metallib" >&2
  exit 2
fi
TARGET_ARCH="${RENDERDOC_ARCH:-$(uname -m)}"
BUILD_DIR="$PROJECT_DIR/build/macos-$TARGET_ARCH-metal-internal-debug"
if [ ! -x "$BUILD_DIR/bin/renderdoccmd" ]; then
  echo "Run ./build-metal-internal.sh first" >&2
  exit 2
fi
RUN_ID="$(TZ=Asia/Shanghai date +%Y-%m-%d-%H%M%S)"
mkdir -p "$BUILD_DIR/runtime/config" "$BUILD_DIR/runtime/tmp" "$PROJECT_DIR/doc/logs" "$PROJECT_DIR/doc/captures"
env RENDERDOC_CONFIG_DIR="$BUILD_DIR/runtime/config" \
  RENDERDOC_TEMP="$BUILD_DIR/runtime/tmp" \
  RENDERDOC_METAL_TEST_LIBRARY="$1" \
  RENDERDOC_METAL_TEST_CAPTURE="$PROJECT_DIR/doc/captures/$RUN_ID-metal-offscreen" \
  "$BUILD_DIR/bin/renderdoccmd" test unit '[metal]' \
  2>&1 | tee "$PROJECT_DIR/doc/logs/$RUN_ID-metal-internal-tests.log"
