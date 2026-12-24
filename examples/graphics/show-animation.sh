#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

>/dev/null type ffmpeg
>/dev/null type basename
>/dev/null type mkdir
>/dev/null type rm

: "${LISPICO_EXECUTABLE:=lispico-confetti}"
if [[ "$LISPICO_EXECUTABLE" == lispico-confetti ]]; then
  >/dev/null type lispico-confetti
fi

# Example: SHOW_ANIMATION_CMD='mpv --loop-file=inf --video-unscaled=yes'
: "${SHOW_ANIMATION_CMD:=xdg-open}"
if [[ "$SHOW_ANIMATION_CMD" == xdg-open ]]; then
  >/dev/null type xdg-open
fi

: "${WIDTH:=320}"
: "${HEIGHT:=240}"
: "${FPS:=30}"
: "${DURATION:=3.0}"

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")

if (( $# == 1 )) && [[ -e "$1" && "$1" =~ \.confetti$ ]]; then
  ANIMATION_SCRIPT_FILE="$1"
else
  >&2 echo 'Incorrect arguments!'
  exit 1
fi

ANIMATION_NAME=$(basename -- "$ANIMATION_SCRIPT_FILE" .confetti)
FRAMES_DIR="$SCRIPT_DIR/build/$ANIMATION_NAME"
OUTPUT_ANIMATION_FILE="$FRAMES_DIR"/animation.mp4

RUNTIME_VARS=(
  --var width "u32:$WIDTH"
  --var height "u32:$HEIGHT"
  --var fps "u32:$FPS"
)

(
  set -o xtrace
  mkdir -p -- "$FRAMES_DIR"
  # Remove previous render artifacts if they exist
  rm -f -- "$FRAMES_DIR"/frame-*.ppm "$OUTPUT_ANIMATION_FILE"
)

RENDER_ANIMATION_CMD=(
  "$LISPICO_EXECUTABLE"
  "$ANIMATION_SCRIPT_FILE"
  "${RUNTIME_VARS[@]}"
  --
  "$FRAMES_DIR"/frame- 4 .ppm
  "$DURATION"
)

FFMPEG_CMD=(
  ffmpeg
    -i "$FRAMES_DIR"/frame-%04d.ppm
    -r "$FPS"
    -- "$OUTPUT_ANIMATION_FILE"
)

set -o xtrace
"${RENDER_ANIMATION_CMD[@]}"
"${FFMPEG_CMD[@]}"
$SHOW_ANIMATION_CMD "$OUTPUT_ANIMATION_FILE"
