#!/bin/bash
# Local Windows build of this chiaki-ng fork (MSYS2 mingw64 shell).
# Mirrors .github/workflows/build-msys2.yml. Run scripts/local-msys2-setup.sh first.
#   STAGE=deps   -> build/download libplacebo, ffmpeg, SDL2-compat, hidapi (once)
#   STAGE=build  -> configure + build chiaki.exe
#   STAGE=deploy -> copy exe + DLLs + Qt plugins into ../chiaki-ng-ui-build/chiaki-ng-Win
set -e
cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$(pwd)"
DEPS_REL="../chiaki-ng-ui-deps"
mkdir -p "$DEPS_REL"
DEPS="$(cd "$DEPS_REL" && pwd)"
STAGE="${STAGE:-all}"

if [[ "$STAGE" == "deps" || "$STAGE" == "all" ]]; then
	pip install protobuf --break-system-packages >/dev/null 2>&1 || true
	if [ ! -f /mingw64/lib/pkgconfig/libplacebo.pc ]; then
		LIBPLACEBO_VERSION=3be579e6c7f6b421d9ac3ab4860edc437c50b3eb scripts/build-libplacebo-windows.sh "$DEPS_REL"
	fi
	if [ ! -f /mingw64/include/libavformat/avformat.h ] || ! ls /mingw64/bin/avformat-*.dll >/dev/null 2>&1; then
		cd "$DEPS"
		F=ffmpeg-n9.0-latest-win64-gpl-shared-9.0
		[ -f $F.zip ] || curl -fL -o $F.zip https://github.com/streetpea/FFmpeg-Builds/releases/download/latest/$F.zip
		rm -rf $F && unzip -q $F.zip
		cp -a "$F/bin/." /mingw64/bin
		cp -a "$F/include/." /mingw64/include
		cp -a "$F/lib/." /mingw64/lib
		cd "$REPO"
	fi
	if [ ! -f /mingw64/lib/pkgconfig/sdl2.pc ]; then
		INSTALL_PREFIX=/mingw64 scripts/build-sdl2-compat.sh "$DEPS_REL"
		INSTALL_PREFIX=/mingw64 scripts/build-hidapi.sh "$DEPS_REL"
		cp /mingw64/lib/pkgconfig/sdl2-compat.pc /mingw64/lib/pkgconfig/sdl2.pc
	fi
	echo "DEPS_DONE"
fi

if [[ "$STAGE" == "build" || "$STAGE" == "all" ]]; then
	[ -f build/build.ninja ] || cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCHIAKI_ENABLE_CLI=OFF -DCHIAKI_ENABLE_TESTS=OFF
	cmake --build build --config Release --target chiaki
	echo "BUILD_DONE"
fi

if [[ "$STAGE" == "deploy" || "$STAGE" == "all" ]]; then
	OUT="$(cd .. && pwd)/chiaki-ng-ui-build"
	mkdir -p "$OUT"
	cd "$OUT"
	rm -rf pcsplay
	"$REPO/scripts/deploy-windows-msys2.sh" pcsplay "$REPO/build/gui/pcsplay.exe" "$REPO/build/third-party/cpp-steam-tools" /mingw64 "$REPO/gui/src/qml"
	FFX_DIR="$(cd .. && pwd)/chiaki-ng-ui-deps/fidelityfx"
	if [ -f "$FFX_DIR/amd_fidelityfx_loader_vk.dll" ]; then
		cp "$FFX_DIR/amd_fidelityfx_loader_vk.dll" "$FFX_DIR/amd_fidelityfx_framegeneration_vk.dll" pcsplay/
		cp "$FFX_DIR/license.md" pcsplay/AMD-FidelityFX-LICENSE.md
		echo "AMD FSR runtime copied"
	fi
	VFX_DIR="$(cd .. && pwd)/chiaki-ng-ui-deps/nvidia-vfx/extracted/nvvfx/libs"
	if [ -f "$VFX_DIR/NVVideoEffects.dll" ]; then
		mkdir -p pcsplay/nvidia-vfx
		for f in "$VFX_DIR"/*.dll; do
			case "$(basename "$f")" in
				nvngx_truehdr.dll|nvngx_vsr.dll|nvVFXTrueHDR.dll|nvVFXVideoSuperRes.dll) ;;   # other effects, not needed
				*) cp "$f" pcsplay/nvidia-vfx/ ;;
			esac
		done
		cp "$(dirname "$VFX_DIR")/../nvidia_vfx-0.2.0.0.dist-info/licenses/packaging/"*.pdf pcsplay/nvidia-vfx/ 2>/dev/null || true
		echo "NVIDIA VFG runtime copied"
	fi
	echo "DEPLOY_DONE -> $OUT/pcsplay"
fi
