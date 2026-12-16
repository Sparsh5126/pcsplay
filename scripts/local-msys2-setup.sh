#!/bin/bash
# Local dev setup for building chiaki-ng on Windows with MSYS2 (mingw64).
# Mirrors .github/workflows/build-msys2.yml. Run inside D:\msys64 mingw64 shell.
set -e
pacman -Syu --noconfirm || true
pacman -Syu --noconfirm
P=mingw-w64-x86_64
pacman -S --needed --noconfirm git make unzip zip diffutils \
  $P-ca-certificates $P-cc $P-cmake $P-curl $P-fast_float $P-fftw $P-json-c \
  $P-libevent $P-lcms2 $P-libdovi $P-meson $P-miniupnpc $P-gcc $P-nasm $P-ninja \
  $P-openssl $P-opus $P-pkgconf $P-protobuf $P-python $P-python-psutil \
  $P-python-glad $P-python-jinja $P-python-pip $P-python-protobuf \
  $P-qt6-base $P-qt6-declarative $P-qt6-svg $P-shaderc $P-speexdsp \
  $P-spirv-cross $P-vulkan $P-vulkan-headers
echo "PACKAGES_DONE"
