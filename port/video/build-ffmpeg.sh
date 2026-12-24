#!/usr/bin/env bash
# build-ffmpeg.sh v2 (VID1, docs/PORT_VIDEO.md): the FFmpeg that pb_video links: 7.1, LGPL 2.1 or later, ONLY the Indeo 5 decoder, static.
#   port/video/build-ffmpeg.sh TARBALL PREFIX [JOBS]          for Android too: ANDROID_NDK=folder ANDROID_ABI=arm64-v8a|x86_64 in front
# TARBALL = ffmpeg-7.1.tar.xz (https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz; this script downloads nothing). PREFIX is made new: include, lib,
# COPYING.LGPLv2.1. Then: python -I port/build.py ... with PB_FFMPEG=PREFIX, or PREFIX = <main folder>/third_party/ffmpeg (found by itself).
# Windows: from any bash; it runs itself again in MSYS2's MINGW64 shell (MSYS2_ROOT, default C:/msys64). Linux, macOS: untested.
set -e
[ $# -ge 2 ] || { sed -n 2,6p "$0"; exit 2; }
SHA=40973d44970dbc83ef302b0609f2e74982be2d85916dd2ee7472d30678a7abe6
JOBS="${3:-3}"
SYSTEM=()
case "$(uname -s)" in
MINGW*|MSYS*|CYGWIN*)
    TAR="$(cygpath -am "$1")"; PRE="$(cygpath -am "$2")"
    if [ -z "$PB_FFMPEG_INNER" ]; then
        # (the settings as arguments: the environment does not get from Git's bash into MSYS2's)
        exec env MSYSTEM=MINGW64 CHERE_INVOKING=1 "${MSYS2_ROOT:-/c/msys64}/usr/bin/bash.exe" -lc 'PB_FFMPEG_INNER=1 ANDROID_NDK="$4" ANDROID_ABI="$5" "$0" "$@"' \
            "$(cygpath -am "$0")" "$TAR" "$PRE" "$JOBS" "$ANDROID_NDK" "$ANDROID_ABI"
    fi
    SYSTEM=(--arch=x86_64 --target-os=mingw32 --disable-pthreads --enable-w32threads) ;;
*) TAR="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; mkdir -p "$2"; PRE="$(cd "$2" && pwd)"; SYSTEM=(--enable-pic) ;;
esac
if [ -n "$ANDROID_ABI" ]; then   # AND1 (docs/PORT_ANDROID.md): the NDK's clang, Android 8 (API 26)
    case "$ANDROID_ABI" in
    arm64-v8a) ARCH=aarch64 ;;
    x86_64) ARCH=x86_64 ;;
    *) echo "ANDROID_ABI: arm64-v8a or x86_64"; exit 2 ;;
    esac
    NDK="$(command -v cygpath >/dev/null && cygpath -u "$ANDROID_NDK" || echo "$ANDROID_NDK")"
    BIN="$(echo "$NDK"/toolchains/llvm/prebuilt/*/bin)"
    [ -e "$BIN/$ARCH-linux-android26-clang" ] || { echo "no NDK at ANDROID_NDK=$ANDROID_NDK"; exit 2; }
    SYSTEM=(--enable-cross-compile --target-os=android --arch=$ARCH --cc="$BIN/$ARCH-linux-android26-clang" --cross-prefix="$BIN/llvm-" --host-cc=gcc --enable-pic)
fi
[ "$(sha256sum < "$TAR" | cut -c1-64)" = "$SHA" ] || { echo "not the FFmpeg 7.1 source: $TAR"; exit 1; }
# (FFmpeg's own build breaks on a path with a space in it: it is built in a temporary folder and copied)
B="$(mktemp -d /tmp/pbff.XXXXXX)"
trap 'rm -rf "$B"' EXIT
tar -xf "$(command -v cygpath >/dev/null && cygpath -u "$TAR" || echo "$TAR")" -C "$B"
cd "$B/ffmpeg-7.1"
# no --enable-gpl, no --enable-nonfree, no --enable-version3: the result stays LGPL 2.1 or later
./configure "${SYSTEM[@]}" --disable-everything --enable-decoder=indeo5 --disable-programs --disable-doc --disable-avdevice \
    --disable-avformat --disable-swscale --disable-swresample --disable-avfilter --disable-network --disable-autodetect --disable-x86asm \
    --enable-static --disable-shared --enable-small --prefix="$B/ff"
grep -q '^#define FFMPEG_LICENSE "LGPL version 2.1 or later"' config.h || { echo "not an LGPL 2.1 build"; exit 1; }
# (the library carries this line inside: the folders of the machine that built it are nobody's business)
sed -E -i '/^#define FFMPEG_CONFIGURATION/ s#(--(cc|cross-prefix|prefix)=)[^ "]*/#\1#g' config.h
make -j"$JOBS"
make install
mkdir -p "$PRE"
rm -rf "$PRE/include" "$PRE/lib"
cp -r "$B/ff/include" "$B/ff/lib" "$PRE/"
cp COPYING.LGPLv2.1 "$PRE/"
echo "FFmpeg 7.1 (indeo5, LGPL 2.1+) is in $PRE"
