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
# You can also set SHOW_ANIMATION_CMD=true to skip it (only render the frames).
: "${SHOW_ANIMATION_CMD:=xdg-open}"
if [[ "$SHOW_ANIMATION_CMD" == xdg-open ]]; then
  >/dev/null type xdg-open
fi

: "${WIDTH:=320}"
: "${HEIGHT:=240}"
: "${FPS:=30}"
: "${DURATION:=3.0}"

# Set to 1 to just take already generated frames and render final animation
: "${SKIP_GENERATION:=0}"

# Set either to MP4 or GIF
: "${FORMAT:=MP4}"

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")

if (( $# == 1 )) && [[ -e "$1" && "$1" =~ \.confetti$ ]]; then
  ANIMATION_SCRIPT_FILE="$1"
else
  >&2 echo 'Incorrect arguments!'
  exit 1
fi

ANIMATION_NAME=$(basename -- "$ANIMATION_SCRIPT_FILE" .confetti)
FRAMES_DIR="$SCRIPT_DIR/build/$ANIMATION_NAME"

RUNTIME_VARS=(
  --var width "u32:$WIDTH"
  --var height "u32:$HEIGHT"
  --var fps "u32:$FPS"
)

RENDER_ANIMATION_CMD=(
  "$LISPICO_EXECUTABLE"
  -s "$ANIMATION_SCRIPT_FILE"
  "${RUNTIME_VARS[@]}"
  --
  "$FRAMES_DIR"/frame- 4 .ppm
  "$DURATION"
)

FFMPEG_CMD=(
  ffmpeg
  -framerate "$FPS"
  -start_number 1
  -i "$FRAMES_DIR"/frame-%04d.ppm
)
case "$FORMAT" in
  MP4)
    OUTPUT_ANIMATION_FILE="$FRAMES_DIR"/animation.mp4
    FFMPEG_CMD+=(
      -c:v libx264
      -crf 16
      -pix_fmt yuv420p
    )
    ;;
  GIF)
    OUTPUT_ANIMATION_FILE="$FRAMES_DIR"/animation.gif
    FFMPEG_CMD+=(
      -filter_complex '
        split[a][b];
        [a]palettegen=stats_mode=single:reserve_transparent=0[p];
        [b][p]paletteuse=new=1:dither=none
      '
      -loop 0
    )
    ;;
  *)
    >&2 printf 'Incorrect FORMAT: “%s”\n' "$FORMAT"
    exit 1
    ;;
esac
FFMPEG_CMD+=(-- "$OUTPUT_ANIMATION_FILE")

(
  (set -o xtrace; mkdir -p -- "$FRAMES_DIR")

  # Remove previous render artifacts if they exist

  if (( SKIP_GENERATION != 1 )); then
    (set -o xtrace; rm -f -- "$FRAMES_DIR"/frame-*.ppm)
  fi

  (set -o xtrace; rm -f -- "$OUTPUT_ANIMATION_FILE")
)

if (( SKIP_GENERATION != 1 )); then
  (set -o xtrace; "${RENDER_ANIMATION_CMD[@]}")
fi

set -o xtrace
"${FFMPEG_CMD[@]}"
$SHOW_ANIMATION_CMD "$OUTPUT_ANIMATION_FILE"
