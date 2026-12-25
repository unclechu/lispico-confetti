#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

>/dev/null type basename
>/dev/null type dirname
>/dev/null type ffmpeg

: "${LISPICO_EXECUTABLE:=lispico-confetti}"
if [[ "$LISPICO_EXECUTABLE" == lispico-confetti ]]; then
  >/dev/null type lispico-confetti
fi

if (( $# == 1 )) && [[ -e "$1" && "$1" =~ \.confetti$ ]]; then
  AUDIO_GENERATOR_SCRIPT_FILE="$1"
else
  >&2 echo 'Incorrect arguments!'
  exit 1
fi

: "${ENDIANNESS:=LE}"
: "${SAMPLE_RATE:=48000}"
: "${BUF_SIZE:=512}"
: "${MASTER_GAIN:=.15}"

# Limit an infinite generator to this amount of seconds.
# Set to 0 to remove the limit (take as much as generator outputs).
: "${TAKE_SECONDS:=10}"

: "${BITRATE:=128}"

if [[ "$ENDIANNESS" == LE ]]; then
  FFMPEG_FORMAT=f32le
elif [[ "$ENDIANNESS" == BE ]]; then
  FFMPEG_FORMAT=f32be
else
  >&2 printf '[FAIL] Incorrect ENDIANNESS value: “%s”\n' "$ENDIANNESS"
  exit 1
fi

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")

NAME=$(basename -- "$AUDIO_GENERATOR_SCRIPT_FILE" .confetti)
BUILD_DIR="$SCRIPT_DIR/build"
OUTPUT_AUDIO_FILE="${BUILD_DIR}/${NAME}.mp3"

GENERATE_SOUND_CMD=(
  "$LISPICO_EXECUTABLE"
  -s "$AUDIO_GENERATOR_SCRIPT_FILE"
  --define ENDIANNESS="s:$ENDIANNESS"
  --define SAMPLE-RATE="u32:$SAMPLE_RATE"
  --define BUF-SIZE="u32:$BUF_SIZE"
  --define MASTER-GAIN="f32:$MASTER_GAIN"
)

FFMPEG_CHANNELS=2

if (( TAKE_SECONDS == ̛0 )); then
  FFMPEG_TIME_LIMIT_ARGS=()
else
  FFMPEG_TIME_LIMIT_ARGS=(-t "$TAKE_SECONDS")
fi

FFMPEG_CMD=(
  ffmpeg

  -f "$FFMPEG_FORMAT"
  -ar "$SAMPLE_RATE"
  -ac "$FFMPEG_CHANNELS"
  -i - # Read from stdin

  "${FFMPEG_TIME_LIMIT_ARGS[@]}"

  -c:a libmp3lame
  -b:a "${BITRATE}k"

  -- "$OUTPUT_AUDIO_FILE"
)

(
  (set -o xtrace; mkdir -p -- "$BUILD_DIR")
  (set -o xtrace; rm -fv -- "$OUTPUT_AUDIO_FILE")
)

statuses=()
(set -o xtrace; "${GENERATE_SOUND_CMD[@]}") \
  | (set -o xtrace; "${FFMPEG_CMD[@]}") \
  || statuses=("${PIPESTATUS[@]}")

# Infinite generator is interrupted by SIGPIPE.
if (( ${#statuses[@]} != 0 )) && [[ "${statuses[*]}" != '141 0' ]]; then
  >&2 printf '[FAIL] Failed to generate an audio file (%s)!\n' "${statuses[*]}"
  exit 1
fi

printf '[OK] Audio file is ready: %s\n' "$OUTPUT_AUDIO_FILE"
