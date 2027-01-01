#!/bin/bash
# SPDX-License-Identifier: MIT
# Builds the console's .xex files into build-xbox/, in a container. The first run also builds xsdk's compiler.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
CACHE="${XTREME360_CACHE:-$HOME/.cache/xtreme360}"
ENGINE="${ENGINE:-$(command -v podman || command -v docker)}"
IMAGE=xtreme360-build
JOBS="${JOBS:-$(nproc)}"

[ -f third_party/xsdk/Makefile ] || git submodule update --init
# Our changes to xsdk, each applied once.
for patch in third_party/patches/xsdk-*.patch; do
	git -C third_party/xsdk apply --reverse --check "$ROOT/$patch" 2>/dev/null || git -C third_party/xsdk apply "$ROOT/$patch"
done
mkdir -p "$CACHE/toolchain" "$CACHE/work"
"$ENGINE" build -q -t "$IMAGE" -f tools/Containerfile tools >/dev/null

in_container() {
	"$ENGINE" run --rm -v "$ROOT:/src:z" -v "$CACHE/toolchain:/tc:z" -v "$CACHE/work:/work:z" -w /src "$IMAGE" "$@"
}

if [ ! -x "$CACHE/toolchain/bin/powerpc-xsdk-elf-g++" ]; then
	in_container env PREFIX=/tc WORK=/work JOBS="$JOBS" bash third_party/xsdk/tools/toolchain/build.sh
fi
in_container make -s -C third_party/xsdk -j"$JOBS" TOOLCHAIN=/tc/bin/powerpc-xsdk-elf- build/libxsdk.a build/host/libxsc.so
in_container cmake -S . -B build-xbox -G Ninja -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_TOOLCHAIN_FILE=/src/third_party/xsdk/cmake/xsdk.cmake -DXSDK_TOOLCHAIN=/tc -DPLAYER_DEV="${DEV:-OFF}"
in_container cmake --build build-xbox
ls -l build-xbox/*.xex
