#!/usr/bin/env bash
# Builds and runs PS2Recomp's tests on Linux (no game, no GPU, no X11 or OpenGL headers needed).
# Usage: scripts/linux-tests.sh [workdir]   (default /tmp/mksm-linux; first run about 12 minutes on 2 cores)
# See docs/CLOUD_TASKS.md, "Building the tests on Linux". Needs: git, cmake >= 3.21, ninja, g++ (C++20), make, python3.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
work=${1:-/tmp/mksm-linux}
jobs=${JOBS:-$(nproc)}
mkdir -p "$work"
rec=$repo/PS2Recomp

# 1. the submodule at the pinned commit, with every patch applied (the same as scripts\build.ps1)
pinned=$(sed -n "s/^\$PS2RecompCommit *= *'\([0-9a-f]*\)'.*/\1/p" "$repo/scripts/common.ps1")
git -C "$repo" submodule update --init PS2Recomp
git -C "$rec" checkout -qf "$pinned"
git -C "$rec" clean -fdq -e out
for p in "$repo"/patches/*.patch; do git -C "$rec" apply --ignore-whitespace "$p" || { echo "patch does not apply: $p" >&2; exit 1; }; done

# 2. raylib 5.5 without its X11 requirement: the tests open no window, GLFW's null platform is enough
if [ ! -d "$work/raylib" ]; then
  git clone -q --depth 1 --branch 5.5 https://github.com/raysan5/raylib.git "$work/raylib"
  sed -i 's/MESSAGE(FATAL_ERROR "Cannot disable both Wayland and X11")/MESSAGE(STATUS "headless: null GLFW platform")/' "$work/raylib/CMakeLists.txt"
fi

# 3. FFmpeg (libav*) when the system has no development package; a static, minimal build
if ! pkg-config --exists libavcodec libavformat libavutil libswresample libswscale 2>/dev/null; then
  if [ ! -f "$work/ffinst/lib/pkgconfig/libavcodec.pc" ]; then
    git clone -q --depth 1 --branch n7.1 https://github.com/FFmpeg/FFmpeg.git "$work/ffmpeg"
    (cd "$work/ffmpeg" && ./configure --prefix="$work/ffinst" --disable-programs --disable-doc --disable-autodetect \
       --disable-x86asm --disable-network --enable-static --disable-shared --enable-pic >/dev/null &&
     make -j"$jobs" >/dev/null && make install >/dev/null)
  fi
  export PKG_CONFIG_PATH=$work/ffinst/lib/pkgconfig
fi

# 4. an empty libGL and OpenGL include dir stand in for the missing development files (raylib loads GL itself)
mkdir -p "$work/stub/inc" "$work/stub/lib"
[ -f "$work/stub/lib/libGL.so" ] || echo "" | gcc -shared -x c - -o "$work/stub/lib/libGL.so"

# 5. configure (CPU GS backend: no Vulkan, no paraLLEl-GS) and build the test targets; -msse4.1 because MSVC needs no flag
bld=$work/build
cmake -S "$rec" -B "$bld" -G Ninja -DCMAKE_BUILD_TYPE=Release -DPS2X_BUILD_STUDIO=OFF -DPS2X_ENABLE_SCCACHE=OFF \
  -DPS2X_ENABLE_LTO=OFF -DPS2X_GS_BACKEND=CPU -DPS2X_IOP_BUILD_TESTS=ON \
  -DGLFW_BUILD_X11=OFF -DGLFW_BUILD_WAYLAND=OFF -DFETCHCONTENT_SOURCE_DIR_RAYLIB="$work/raylib" \
  -DOPENGL_INCLUDE_DIR="$work/stub/inc" -DCMAKE_CXX_FLAGS=-msse4.1 -DCMAKE_C_FLAGS=-msse4.1 \
  -DCMAKE_EXE_LINKER_FLAGS="-L$work/stub/lib"
cmake --build "$bld" -j"$jobs" --target ps2x_tests ps2_iop_emulator_tests ps2_iop_import_tests ps2_iop_spu2_tests

# 6. run: ps2x_tests must run from the PS2Recomp directory (one test reads a header by relative path)
status=0
for t in ps2xIOP/ps2_iop_emulator_tests ps2xIOP/ps2_iop_import_tests ps2xIOP/ps2_iop_spu2_tests; do
  "$bld/$t" >"$work/$(basename "$t").log" 2>&1 && echo "PASS $t" || { echo "FAIL $t"; status=1; }
done
(cd "$rec" && "$bld/ps2xTest/ps2x_tests" >"$work/ps2x_tests.log" 2>&1) || true
tail -5 "$work/ps2x_tests.log" | grep -E "Passed|Failed" || true
grep -a "Failed\]" "$work/ps2x_tests.log" || true
exit $status
