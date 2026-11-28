#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
deps="$root/.deps/native-linux"
mkdir -p "$deps"
archive="$deps/ffmpeg-8.1.3.tar.xz"
if [[ ! -f "$archive" ]]; then
    curl -fL --retry 2 https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz -o "$archive"
fi
printf '%s  %s\n' 7138d28c96d9d3e3af4ee3d8cad72741f8ffb40da90c1112235dea3ecd3178a3 "$archive" | sha256sum -c -
# FFmpeg's makefiles do not support source/build paths containing spaces.
work=$(mktemp -d /tmp/c2-ffmpeg.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
tar -xf "$archive" -C "$work"
cd "$work/ffmpeg-8.1.3"
./configure --prefix="$work/install" --cc=clang --cxx=clang++ --arch=x86_64 \
    --extra-cflags=-march=x86-64-v2 --enable-shared --disable-static \
    --disable-autodetect --disable-everything --disable-programs --disable-doc \
    --disable-avdevice --disable-avformat --disable-avfilter --disable-swscale \
    --disable-swresample --disable-network --disable-x86asm --enable-decoder=xma2
make -j"${JOBS:-4}"
make install
mkdir -p "$deps/ffmpeg"
cp -a "$work/install/." "$deps/ffmpeg/"
cp COPYING.LGPLv2.1 LICENSE.md "$deps/ffmpeg/"
cp ffbuild/config.mak "$deps/ffmpeg/build-config.mak"
