#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

# Guard dependencies
>/dev/null type gifsicle

show-usage() (
	set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail
	printf 'Usage: %s INPUT-GIF-FILE OUTPUT-GIF-FILE\n' "${0@Q}"
	printf 'Usage examples:\n'
	printf '  %s labyrinth-intro-screen.gif labyrinth-intro-small.gif\n' "${0@Q}"
)

if (( $# == 2 )) && [[ -n "$1" && -n "$2" ]]; then
	INPUT_GIF_FILE=$1
	OUTPUT_GIF_FILE=$2
else
	>&2 show-usage
	exit 1
fi

SCALE_DOWN_GIF_CMD=(
	gifsicle
	--unoptimize
	--scale 0.5
	--resize-method lanczos3
	--resize-colors 256
	--colors 256
	-O3
	-o "$OUTPUT_GIF_FILE"
)

set -o xtrace
gifsicle --colors 255 -- "$INPUT_GIF_FILE" | "${SCALE_DOWN_GIF_CMD[@]}"
