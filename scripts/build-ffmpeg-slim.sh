#!/bin/sh
# Builds the slim FFmpeg that ships with pcsplay on Windows: only what the app uses.
#  - streaming: H.264/H.265 decode, GPU decode via D3D11VA, DXVA2, D3D12VA, Vulkan, CUDA (NVDEC)
#  - capture card viewer: DirectShow input + common capture formats (raw, MJPEG, H.264/H.265, PCM audio)
#  - instant replay: Matroska writer (stream copy, no encoders)
# Result is LGPL 2.1 or later (no --enable-gpl, no --enable-version3).
#
# pcsplay 1.0.0 used FFmpeg commit 21223b93cf (snapshot N-130009-g21223b93cf).
#
# Run from an MSYS2 MINGW64 shell with gcc, make, nasm and mingw-w64-x86_64-ffnvcodec-headers installed:
#   FFMPEG_SRC=/path/to/ffmpeg PREFIX=/path/to/install sh scripts/build-ffmpeg-slim.sh
# Then copy $PREFIX/bin/*.dll next to pcsplay.exe.
set -e
SRC=${FFMPEG_SRC:?set FFMPEG_SRC to the FFmpeg source folder}
PREFIX=${PREFIX:-$PWD/ffmpeg-slim}
BUILD=${BUILD_DIR:-$PWD/ffmpeg-build}
mkdir -p "$BUILD"
cd "$BUILD"
"$SRC/configure" \
  --prefix="$PREFIX" \
  --enable-shared --disable-static \
  --disable-programs --disable-doc --disable-debug \
  --disable-everything \
  --disable-avfilter --disable-network --disable-autodetect \
  --enable-w32threads \
  --enable-d3d11va --enable-dxva2 --enable-d3d12va \
  --enable-vulkan \
  --enable-ffnvcodec --enable-nvdec \
  --enable-decoder=h264,hevc,mjpeg,rawvideo,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8 \
  --enable-hwaccel=h264_d3d11va,h264_d3d11va2,hevc_d3d11va,hevc_d3d11va2,h264_dxva2,hevc_dxva2,h264_d3d12va,hevc_d3d12va,h264_vulkan,hevc_vulkan,h264_nvdec,hevc_nvdec,mjpeg_nvdec \
  --enable-parser=h264,hevc,mjpeg \
  --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,extract_extradata \
  --enable-demuxer=rawvideo,mjpeg,h264,hevc \
  --enable-muxer=matroska \
  --enable-indev=dshow \
  --enable-protocol=file \
  --enable-swscale --enable-swresample \
  --extra-cflags="-O2"
make -j"$(nproc)"
make install
