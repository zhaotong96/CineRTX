# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# 文件路径: cmake/RtxFfmpegScriptZig.cmake
# 功能说明: 写出 Zig 交叉编译支路使用的 build_ffmpeg_static_zig.sh 构建脚本，脚本配方内嵌于本模块的括号正文

include_guard(GLOBAL)

function(rtx_ffmpeg_write_zig_script SCRIPTS_DIR)
    file(WRITE "${SCRIPTS_DIR}/build_ffmpeg_static_zig.sh" [=[#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception

# 功能说明: 零宿主前置假设 (无 MSVC) 下的 FFmpeg 手术刀级静态编译支路：
#           以 `zig cc -target x86_64-windows-gnu` 作为 MinGW-w64 交叉编译器，
#           产出真实 COFF 静态归档 libavformat.a / libavcodec.a /
#           libavutil.a / libswresample.a。
#           MSVC 路径 (build_ffmpeg_static_msvc.sh) 保持原样并在 cl.exe
#           可用时优先；本脚本仅在裸机宿主或显式选择 Zig 时由 build_ffmpeg_static.bat 调用。
set -euo pipefail

SRC_DIR="${1:-./ffmpeg}"
PREFIX_DIR="${2:-$(pwd)/dist/ffmpeg-static-win64-zig}"
BUILD_DIR="${3:-$(pwd)/build_ffmpeg_zig}"

echo "[CineRTX-FFmpeg-Zig] Verifying portable toolchain (zig, nasm, make)..."
ZIG="${RTX_ZIG:-}"
if [[ -z "${ZIG}" ]]; then
    ZIG="$(command -v zig.exe || command -v zig || true)"
fi
[[ -n "${ZIG}" && -x "${ZIG}" ]] || { echo "ERROR: zig not found (set RTX_ZIG)."; exit 1; }
command -v nasm.exe >/dev/null 2>&1 || command -v nasm >/dev/null 2>&1 \
    || { echo "ERROR: nasm not found in PATH (provisioned by RtxFfmpegStatic.cmake)."; exit 1; }
MAKE_BIN="$(command -v make.exe || command -v make || true)"
[[ -n "${MAKE_BIN}" ]] || { echo "ERROR: make not found in PATH."; exit 1; }
echo "  zig : ${ZIG} ($("${ZIG}" version))"
echo "  nasm: $(command -v nasm.exe || command -v nasm)"
echo "  make: ${MAKE_BIN} ($("${MAKE_BIN}" --version | head -1))"

if [[ ! -f "${SRC_DIR}/configure" ]]; then
    echo "ERROR: ${SRC_DIR}/configure not found. Pass the FFmpeg source tree as argv[1]."
    exit 1
fi

rm -rf "${BUILD_DIR}" "${PREFIX_DIR}"
mkdir -p "${BUILD_DIR}" "${PREFIX_DIR}"

CYGPATH="$(command -v cygpath 2>/dev/null || true)"
[[ -n "${CYGPATH}" ]] || CYGPATH=/usr/bin/cygpath.exe
if [[ -x "${CYGPATH}" ]]; then
    SRC_DIR="$("${CYGPATH}" -s -m "${SRC_DIR}")"
    PREFIX_DIR="$("${CYGPATH}" -s -m "${PREFIX_DIR}")"
    BUILD_DIR="$("${CYGPATH}" -s -m "${BUILD_DIR}")"
    case "${SRC_DIR}|${PREFIX_DIR}|${BUILD_DIR}" in
        *[[:blank:]]*)
            echo "ERROR: FFmpeg requires whitespace-free paths; enable 8.3 short names (fsutil 8dot3name set <volume> 0) or move the checkout." >&2
            exit 1 ;;
    esac
fi
cd "${BUILD_DIR}"
mkdir -p "${BUILD_DIR}/tmp"
export TMPDIR="${BUILD_DIR}/tmp"

mkdir -p wrappers
WRAPPER_DIR="$(pwd)/wrappers"

make_wrapper() {
    local name="$1"; shift
    printf '#!/bin/sh\nexec %s "$@"\n' "$*" > "${WRAPPER_DIR}/${name}"
    chmod +x "${WRAPPER_DIR}/${name}"
}
make_cc_wrapper() {
    cat > "${WRAPPER_DIR}/$1" <<EOF
#!/bin/sh
_out=()
for _a in "\$@"; do
    case "\$_a" in *--pic-executable*) ;; *) _out+=("\$_a") ;; esac
done
exec "${ZIG_WIN}" $2 -target x86_64-windows-gnu "\${_out[@]}"
EOF
    chmod +x "${WRAPPER_DIR}/$1"
}
ZIG_WIN="${ZIG//\\//}"

make_cc_wrapper zcc   cc
make_cc_wrapper zcxx  c++
make_wrapper zar      "\"${ZIG_WIN}\" ar"
make_wrapper zranlib  "\"${ZIG_WIN}\" ranlib"
printf '#!/bin/sh\nexit 0\n' > "${WRAPPER_DIR}/znm"
chmod +x "${WRAPPER_DIR}/znm"

export MSYS2_ARG_CONV_EXCL="*"
sed -i 's/\r$//' "${SRC_DIR}/configure" "${SRC_DIR}"/ffbuild/*.sh 2>/dev/null || true

sh "${SRC_DIR}/configure" \
    --prefix="${PREFIX_DIR}" \
    --enable-cross-compile \
    --arch=x86_64 \
    --target-os=mingw32 \
    --cc="${WRAPPER_DIR}/zcc" \
    --cxx="${WRAPPER_DIR}/zcxx" \
    --host-cc="${WRAPPER_DIR}/zcc" \
    --ar="${WRAPPER_DIR}/zar" \
    --ranlib="${WRAPPER_DIR}/zranlib" \
    --nm="${WRAPPER_DIR}/znm" \
    --enable-static \
    --disable-shared \
    --enable-small \
    --enable-asm \
    --enable-x86asm \
    --disable-debug \
    --disable-stripping \
    --disable-doc \
    --disable-programs \
    --disable-ffmpeg \
    --disable-ffplay \
    --disable-ffprobe \
    --disable-avdevice \
    --disable-swscale \
    --disable-avfilter \
    --disable-postproc \
    --disable-network \
    --disable-autodetect \
    --disable-schannel \
    --disable-mediafoundation \
    --disable-d3d11va \
    --disable-dxva2 \
    --disable-vaapi \
    --disable-vdpau \
    --disable-vulkan \
    --disable-cuvid \
    --disable-nvenc \
    --disable-nvdec \
    --disable-ffnvcodec \
    --disable-cuda-llvm \
    --disable-iconv \
    --disable-zlib \
    --disable-bzlib \
    --disable-lzma \
    --disable-everything \
    --enable-avutil \
    --enable-swresample \
    --enable-avcodec \
    --enable-avformat \
    --enable-protocol=file,pipe,data \
    --enable-demuxer=mov,matroska,mpegts,flv,avi,mxf,asf,mpegps,rm,ivf,webm,dv,gif,aac,mp3,flac,ogg,wav,w64 \
    --enable-muxer=mp4,mov,matroska,webm,mpegts,flv,adts,flac,opus,wav,w64,null \
    --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,av1_metadata,extract_extradata,aac_adtstoasc,vp9_superframe,vp9_raw_reorder,null \
    --enable-parser=h264,hevc,av1,vp8,vp9,mpeg4video,mpegvideo,vc1,aac,aac_latm,opus,mpegaudio,flac,ac3,vorbis \
    --enable-decoder=h264,hevc,av1,vp8,vp9,mpeg2video,mpeg4,vc1,wmv3,prores,dnxhd,dvvideo,aac,aac_fixed,aac_latm,opus,mp3,mp3float,flac,ac3,eac3,vorbis,alac,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_f32le,pcm_f32be,pcm_f64le,pcm_alaw,pcm_mulaw \
    --enable-encoder=aac,opus,eac3,ac3,flac,alac,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le \
    --extra-cflags="-O2 -D_WIN32_WINNT=0x0A00"

posix_to_win() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -s -m "$1"
    elif [[ -x /usr/bin/cygpath.exe ]]; then
        /usr/bin/cygpath.exe -s -m "$1"
    else
        (cd "$1" && pwd -W 2>/dev/null) || echo "$1"
    fi
}
_src_posix="$(cd "${SRC_DIR}" && pwd)"
_bld_posix="$(pwd)"
_src_win="$(posix_to_win "${SRC_DIR}")"
_bld_win="$(posix_to_win "$(pwd)")"
echo "[CineRTX-FFmpeg-Zig] Normalizing recorded paths: ${_src_posix} -> ${_src_win}"
for f in Makefile ffbuild/config.mak ffbuild/config.sh ffbuild/config.fate config.h; do
    [[ -f "${f}" ]] || continue
    sed -i -e "s|${_src_posix}|${_src_win}|g" -e "s|${_bld_posix}|${_bld_win}|g" "${f}"
done

# Deterministically disable HAVE_BCRYPT in FFmpeg so rebuilt libavutil.a carries zero bcrypt.dll IAT.
if [[ -f config.h ]]; then
    sed -i -e 's/#define HAVE_BCRYPT 1/#define HAVE_BCRYPT 0/g' config.h
fi
if [[ -f ffbuild/config.mak ]]; then
    sed -i -e 's/HAVE_BCRYPT=yes/!HAVE_BCRYPT=yes/g' -e 's/[[:space:]]*-lbcrypt//g' -e 's/[[:space:]]*bcrypt\.lib//g' ffbuild/config.mak
fi

if ! grep -q '^#define HAVE_THREADS 1$' config.h; then
    echo "ERROR: FFmpeg configured itself with HAVE_THREADS 0."
    exit 1
fi
if grep -q 'compat/atomics/dummy' ffbuild/config.mak; then
    echo "ERROR: FFmpeg fell back to compat/atomics/dummy (non-atomic no-op atomics)."
    exit 1
fi
echo "[CineRTX-FFmpeg-Zig] Thread/atomic fuse OK: $(grep -o 'HAVE_[A-Z0-9]*THREADS 1' config.h | tr '\n' ' ')"

echo "[CineRTX-FFmpeg-Zig] Compiling surgical static archives (zig cc -target x86_64-windows-gnu)..."
"${MAKE_BIN}" -j"$(nproc)"
"${MAKE_BIN}" V=1 install

rm -rf "${PREFIX_DIR}/lib/pkgconfig" "${PREFIX_DIR}/share"

echo "[CineRTX-FFmpeg-Zig] Verifying static archive sizes (must NOT be ~130KB import stubs)..."
for name in avformat avcodec avutil swresample; do
    target_lib="${PREFIX_DIR}/lib/lib${name}.a"
    [[ -f "${target_lib}" ]] || { echo "ERROR: Missing ${target_lib}"; exit 1; }
    size_bytes=$(stat -c%s "${target_lib}")
    echo "  -> lib${name}.a: ${size_bytes} bytes"
done

for lib in libavformat.a libavcodec.a; do
    size_bytes=$(stat -c%s "${PREFIX_DIR}/lib/${lib}")
    if [[ "${size_bytes}" -lt 450000 ]]; then
        echo "ERROR: ${lib} is only ${size_bytes} bytes (< 450 KB) - not a real static archive."
        exit 1
    fi
done

echo "[CineRTX-FFmpeg-Zig] Static libraries ready in ${PREFIX_DIR}/lib"
]=])
endfunction()
