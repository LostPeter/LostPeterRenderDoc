#!/bin/bash
# Build the local RenderDoc 1.47 with GL, Vulkan and native Metal using Homebrew dependencies.
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$PROJECT_DIR"
TARGET_ARCH="${RENDERDOC_ARCH:-$(uname -m)}"
BREW_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix)"
QT_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix qt@5)"
PYTHON_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix python@3.11)"
PCRE_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix pcre)"
MOLTENVK_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix molten-vk)"
VULKAN_LOADER_PREFIX="$(env HOMEBREW_NO_AUTO_UPDATE=1 brew --prefix vulkan-loader)"
export PATH="$QT_PREFIX/bin:$PYTHON_PREFIX/libexec/bin:$BREW_PREFIX/bin:$PATH"

for tool in cmake qmake python3.11 autoconf automake pcre-config; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Missing $tool. Install dependencies: brew install qt@5 python@3.11 autoconf automake pcre molten-vk vulkan-loader" >&2
    exit 1
  fi
done

BUILD_DIR="$PROJECT_DIR/build/macos-$TARGET_ARCH-make-release"
SWIG_ARCHIVE="$PROJECT_DIR/build/deps/swig-renderdoc-modified-7.zip"
mkdir -p "$PROJECT_DIR/build/deps" "$PROJECT_DIR/doc/logs"
if [ ! -f "$SWIG_ARCHIVE" ]; then
  curl -fL --connect-timeout 30 \
    https://github.com/baldurk/swig/archive/renderdoc-modified-7.zip \
    -o "$SWIG_ARCHIVE"
fi
# Pin the upstream archive used for this verified local build.
printf '%s  %s\n' 9d7e5013ada6c42ec95ab167a34db52c1cc8c09b89c8e9373631b1f10596c648 "$SWIG_ARCHIVE" | shasum -a 256 -c -

RUN_ID="$(TZ=Asia/Shanghai date +%Y-%m-%d-%H%M%S)"
# The development tree contains unfinished v10 native work. Release keeps the
# documented v11 GUI/v9 SDK baseline in an independent, verified source copy.
RELEASE_SOURCE_DIR="$("$PYTHON_PREFIX/bin/python3.11" scripts/prepare-release-source.py)"
cmake -S "$RELEASE_SOURCE_DIR" -B "$BUILD_DIR" \
  -G "Unix Makefiles" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="$TARGET_ARCH" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="${RENDERDOC_MIN_MACOS:-26.0}" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DENABLE_METAL=ON -DENABLE_GL=ON -DENABLE_VULKAN=ON \
  -DQMAKE_QT5_COMMAND="$QT_PREFIX/bin/qmake" \
  -DPython3_EXECUTABLE="$PYTHON_PREFIX/bin/python3.11" \
  -DRENDERDOC_SWIG_PACKAGE="$SWIG_ARCHIVE" \
  -DCMAKE_REQUIRED_INCLUDES="$PCRE_PREFIX/include" \
  2>&1 | tee "$PROJECT_DIR/doc/logs/$RUN_ID-configure.log"
cmake --build "$BUILD_DIR" --parallel "${RENDERDOC_BUILD_JOBS:-8}" \
  2>&1 | tee "$PROJECT_DIR/doc/logs/$RUN_ID-build.log"
"$PYTHON_PREFIX/bin/python3.11" scripts/prepare-macos-runtime.py \
  "$BUILD_DIR" "$MOLTENVK_PREFIX" "$VULKAN_LOADER_PREFIX"
printf 'Application: %s\n' "$BUILD_DIR/bin/qrenderdoc.app"
