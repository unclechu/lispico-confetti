#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

>/dev/null type ffplay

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

if [[ "$ENDIANNESS" == LE ]]; then
  FFMPEG_FORMAT=f32le
elif [[ "$ENDIANNESS" == BE ]]; then
  FFMPEG_FORMAT=f32be
else
  >&2 printf '[FAIL] Incorrect ENDIANNESS value: “%s”\n' "$ENDIANNESS"
  exit 1
fi

GENERATE_SOUND_CMD=(
  "$LISPICO_EXECUTABLE"
  -s "$AUDIO_GENERATOR_SCRIPT_FILE"
  --define ENDIANNESS="s:$ENDIANNESS"
  --define SAMPLE-RATE="u32:$SAMPLE_RATE"
  --define BUF-SIZE="u32:$BUF_SIZE"
  --define MASTER-GAIN="f32:$MASTER_GAIN"
)

FFPLAY_CMD=(
  ffplay
  -f "$FFMPEG_FORMAT"
  -ar "$SAMPLE_RATE"
  -ch_layout mono
  -showmode rdft
  - # Read from stdin
)

set -o xtrace
"${GENERATE_SOUND_CMD[@]}" | "${FFPLAY_CMD[@]}"
