#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

: "${LISPICO_EXECUTABLE:=lispico-confetti}"
if [[ "$LISPICO_EXECUTABLE" == lispico-confetti ]]; then
  >/dev/null type lispico-confetti
fi

# Set either to `FFPLAY` or `APLAY`.
: "${PLAYER:=FFPLAY}"
if [[ "$PLAYER" == FFPLAY ]]; then
  >/dev/null type ffplay
elif [[ "$PLAYER" == APLAY ]]; then
  >/dev/null type aplay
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
  APLAY_FORMAT=FLOAT_LE
elif [[ "$ENDIANNESS" == BE ]]; then
  FFMPEG_FORMAT=f32be
  APLAY_FORMAT=FLOAT_BE
else
  >&2 printf '[FAIL] Incorrect ENDIANNESS value: “%s”\n' "$ENDIANNESS"
  exit 1
fi

FFMPEG_CHANNELS=stereo
APLAY_CHANNELS=2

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
  -ch_layout "$FFMPEG_CHANNELS"
  -showmode rdft
  - # Read from stdin
)

APLAY_CMD=(
  aplay
  -t raw
  -f "$APLAY_FORMAT"
  -r "$SAMPLE_RATE"
  -c "$APLAY_CHANNELS"
)

if [[ "$PLAYER" == FFPLAY ]]; then
  PLAY_CMD=("${FFPLAY_CMD[@]}")
elif [[ "$PLAYER" == APLAY ]]; then
  PLAY_CMD=("${APLAY_CMD[@]}")
else
  >&2 printf '[FAIL] Unexpected PLAYER value: “%s”\n' "$PLAYER"
  exit 1
fi

set -o xtrace
"${GENERATE_SOUND_CMD[@]}" | "${PLAY_CMD[@]}"
