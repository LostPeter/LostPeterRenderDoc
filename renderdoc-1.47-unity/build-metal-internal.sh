#!/bin/bash
# Development-only native Metal backend. Keep the regular GL/Vulkan build intact.
set -euo pipefail
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$PROJECT_DIR"
TARGET_ARCH="${RENDERDOC_ARCH:-$(uname -m)}"
BUILD_DIR="$PROJECT_DIR/build/macos-$TARGET_ARCH-metal-internal-debug"
METAL_GUI="${RENDERDOC_METAL_BUILD_GUI:-OFF}"
EXTRA_CMAKE=("-DCMAKE_EXPORT_COMPILE_COMMANDS=ON")
if [ "$METAL_GUI" = "ON" ]; then
  QT_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix qt@5)"
  PYTHON_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix python@3.11)"
  PCRE_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix pcre)"
  EXTRA_CMAKE+=("-DQMAKE_QT5_COMMAND=$QT_PREFIX/bin/qmake" "-DPython3_EXECUTABLE=$PYTHON_PREFIX/bin/python3.11"
    "-DRENDERDOC_SWIG_PACKAGE=$PROJECT_DIR/build/deps/swig-renderdoc-modified-7.zip" "-DCMAKE_REQUIRED_INCLUDES=$PCRE_PREFIX/include")
fi
RUN_ID="$(TZ=Asia/Shanghai date +%Y-%m-%d-%H%M%S)"
mkdir -p "$PROJECT_DIR/doc/logs"
cmake -S "$PROJECT_DIR/renderdoc-1.47" -B "$BUILD_DIR" \
  -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_OSX_ARCHITECTURES="$TARGET_ARCH" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="${RENDERDOC_MIN_MACOS:-26.0}" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DENABLE_METAL=ON -DENABLE_GL=ON -DENABLE_VULKAN=ON \
  -DENABLE_QRENDERDOC="$METAL_GUI" -DENABLE_PYRENDERDOC="$METAL_GUI" "${EXTRA_CMAKE[@]}" \
  2>&1 | tee "$PROJECT_DIR/doc/logs/$RUN_ID-metal-internal-configure.log"
cmake --build "$BUILD_DIR" --parallel "${RENDERDOC_BUILD_JOBS:-8}" \
  2>&1 | tee "$PROJECT_DIR/doc/logs/$RUN_ID-metal-internal-build.log"
printf 'Internal Metal test CLI: %s\n' "$BUILD_DIR/bin/renderdoccmd"

if [ "$METAL_GUI" = "ON" ]; then
  "$PYTHON_PREFIX/bin/python3.11" scripts/prepare-macos-runtime.py "$BUILD_DIR" \
    "$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix molten-vk)" "$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix vulkan-loader)"
fi
