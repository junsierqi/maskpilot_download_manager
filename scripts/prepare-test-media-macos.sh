#!/bin/bash
# Small native test dependency only; nothing is installed globally or shipped with the application.
set -euo pipefail
cd "$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
test "$(uname -s)" = Darwin
architecture=$(uname -m)
case "$architecture" in arm64|x86_64) ;; *) exit 1 ;; esac
qualify_media_tool() {
  local tool_path=$1 pcm_format
  test -x "${tool_path%/*}/ffprobe"
  # Configure component IDs differ from CLI format names for raw PCM. Probe
  # actual encode/mux/demux/decode even after a cache hit or explicit override.
  for pcm_format in alaw mulaw; do
    "$tool_path" -v error -xerror -nostdin -f lavfi -i sine=frequency=440:sample_rate=8000 \
      -t 0.1 -c:a "pcm_$pcm_format" -f "$pcm_format" pipe:1 |
      "$tool_path" -v error -xerror -nostdin -err_detect explode -f "$pcm_format" \
        -sample_rate 8000 -ch_layout mono -i pipe:0 -f null -
  done
}
if [ -n "${MASKPILOT_TEST_MEDIA_MUXER:-}" ]; then
  test -x "$MASKPILOT_TEST_MEDIA_MUXER"
  qualify_media_tool "$MASKPILOT_TEST_MEDIA_MUXER"
  printf '%s\n' "$MASKPILOT_TEST_MEDIA_MUXER"
  exit 0
fi
version=8.1.4
checksum=8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
recipe=$(shasum -a 256 "$0" | awk '{print $1}')
owned="$PWD/out/test-media-macos/$version-$architecture-$recipe"
prefix="$owned/tool"
mkdir -p "$owned" out/qa
log="$PWD/out/qa/test-media-macos-build.log"
if [ ! -x "$prefix/bin/ffmpeg" ] || [ ! -x "$prefix/bin/ffprobe" ]; then
  archive="$owned/ffmpeg-$version.tar.xz"
  if [ ! -f "$archive" ]; then
    curl --fail --location --proto '=https' --proto-redir '=https' --connect-timeout 30 --max-time 900 \
      --output "$archive" "https://ffmpeg.org/releases/ffmpeg-$version.tar.xz"
  fi
  printf '%s  %s\n' "$checksum" "$archive" | shasum -a 256 -c - >&2
  source="$owned/ffmpeg-$version"
  if [ ! -f "$source/configure" ]; then
    tar -xJf "$archive" -C "$owned"
  fi
  printf 'Building native local-media test tools (%s); details: %s\n' "$architecture" "$log" >&2
  (
    cd "$source"
    ./configure --prefix="$prefix" --disable-autodetect --disable-everything \
      --disable-doc --disable-debug --disable-ffplay --disable-asm \
      --enable-ffmpeg --enable-ffprobe --enable-pthreads --enable-indev=lavfi \
      --enable-protocol=file,pipe \
      --enable-demuxer=hls,mov,h264,aac,mpegts,flv,pcm_alaw,pcm_mulaw \
      --enable-muxer=dash,hls,mov,mp4,mpegts,flv,null,adts,h264,pcm_alaw,pcm_mulaw \
      --enable-parser=h264,aac \
      --enable-decoder=h264,aac,pcm_s16le,pcm_alaw,pcm_mulaw,rawvideo \
      --enable-encoder=aac,pcm_s16le,pcm_alaw,pcm_mulaw,rawvideo,wrapped_avframe \
      --enable-filter=sine,testsrc,format,scale,aresample,aformat,anull,null,buffer,buffersink,abuffer,abuffersink \
      --enable-bsf=h264_mp4toannexb,aac_adtstoasc,extract_extradata
    make -j "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
    make install
  ) > "$log" 2>&1 || { tail -n 100 "$log" >&2; exit 1; }
fi
test -x "$prefix/bin/ffmpeg" && test -x "$prefix/bin/ffprobe"
test "$(lipo -archs "$prefix/bin/ffmpeg")" = "$architecture"
qualify_media_tool "$prefix/bin/ffmpeg"
"$prefix/bin/ffmpeg" -version > out/qa/test-media-macos-version.txt
printf '%s\n' "$prefix/bin/ffmpeg"
