#!/bin/bash
# SPDX-License-Identifier: MIT
# Builds the plug-in as it's published, into dist/: its programs, their licenses and plugin.json, which lists them.
set -euo pipefail
cd "$(dirname "$0")/.."
CACHE="${XTREME360_CACHE:-$HOME/.cache/xtreme360}"
VERSION=$(sed -n 's/^project(xtreme360-emulators VERSION \([0-9.]*\) .*/\1/p' CMakeLists.txt)
DEV="${DEV:-OFF}" tools/build.sh
rm -rf dist
mkdir dist
cp build-xbox/{nes,snes,megadrive,ps1,gameboy,gba}.xex assets/{cover,background}.png dist/
{
	cat THIRD_PARTY_NOTICES.md
	for license in "Xtreme360 Emulators:LICENSE" "FCEUmm:third_party/libretro-fceumm/Copying" "Gambatte:third_party/gambatte-libretro/COPYING" \
		"mGBA:third_party/mgba/LICENSE" \
		"Supafaust:third_party/supafaust/COPYING" "ClownMDEmu:third_party/clownmdemu-libretro/LICENCE.txt" \
		"SwanStation:third_party/swanstation/LICENSE" "xsdk:third_party/xsdk/LICENSE" "Dear ImGui:third_party/imgui-xenon/LICENSE.txt" "Red Hat fonts:assets/OFL.txt"; do
		printf '\n\n======== %s ========\n\n' "${license%%:*}"
		cat "${license#*:}"
	done
	printf '\n\n======== newlib ========\n\n'
	cat "$CACHE"/work/src/newlib-*/COPYING.NEWLIB
} > dist/LICENSES.txt
python3 - "$VERSION" <<'PY'
import hashlib, json, pathlib, sys
about = json.loads(pathlib.Path("plugin.json").read_text().replace("@VERSION@", sys.argv[1]))
about["files"] = [{"name": f.name, "size": f.stat().st_size, "sha256": hashlib.sha256(f.read_bytes()).hexdigest()}
	for f in sorted(pathlib.Path("dist").iterdir())]
pathlib.Path("dist/plugin.json").write_text(json.dumps(about, ensure_ascii=False, indent="\t") + "\n")
PY
cat dist/plugin.json
# For who downloads them from the page. It isn't one of the plug-in's own, so plugin.json doesn't list it.
(cd dist && sha256sum -- * > ../SHA256SUMS.txt && mv ../SHA256SUMS.txt . && cat SHA256SUMS.txt)
