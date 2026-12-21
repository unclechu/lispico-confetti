#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

# Guard dependencies
>/dev/null type jq
>/dev/null type agg

show-usage() (
	set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail
	printf 'Usage: %s INPUT-CAST-FILE OUTPUT-GIF-FILE [CUT-SECONDS-AT-START [CUT-SECONDS-AT-END [HOLD-LAST-FRAME-SECONDS]]]\n' "${0@Q}"
	printf 'Usage examples:\n'
	printf '  %s labyrinth-intro-screen.cast labyrinth-intro-screen.gif\n' "${0@Q}"
	printf '  %s labyrinth-intro-screen.cast labyrinth-intro-screen.gif 1.5\n' "${0@Q}"
	printf '  %s labyrinth-intro-screen.cast labyrinth-intro-screen.gif 1.5 2.5\n' "${0@Q}"
	printf '  %s labyrinth-intro-screen.cast labyrinth-intro-screen.gif 0.0 0.0 2.0\n' "${0@Q}"
)

if (( $# >= 2 && $# <= 5 )) && [[ -n "$1" && -n "$2" ]]; then
	INPUT_CAST_FILE=$1
	OUTPUT_GIF_FILE=$2
	if (( $# >= 3 )); then
		START_SECONDS=$3
	else
		START_SECONDS=0.0
	fi
	if (( $# >= 4 )); then
		CUT_END_SECONDS=$4
	else
		CUT_END_SECONDS=0.0
	fi
	if (( $# >= 5 )); then
		HOLD_LAST_FRAME_SECONDS=$5
	else
		HOLD_LAST_FRAME_SECONDS=0.001
	fi
else
	>&2 show-usage
	exit 1
fi

END_SECONDS=$(
	set -o xtrace
	jq -es \
		--argjson end_offset \
		"$CUT_END_SECONDS" \
		'.[1:] | map(.[0]) | add - $end_offset' \
		-- "$INPUT_CAST_FILE"
)

RENDER_GIF_CMD=(
	agg

	# --renderer swash
	--renderer resvg

	--font-family 'JetBrains Mono'
	--font-size 20
	--line-height 1.3

	--fps-cap 25
	--last-frame-duration "$HOLD_LAST_FRAME_SECONDS"
	--idle-time-limit 999999

	--select "${START_SECONDS}..${END_SECONDS}"
	# Select just one frame for testing
	# --select 5.0

	--
	"$INPUT_CAST_FILE"
	"$OUTPUT_GIF_FILE"
)

set -o xtrace
"${RENDER_GIF_CMD[@]}"
