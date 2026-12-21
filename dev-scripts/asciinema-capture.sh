#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

# Guard dependencies
>/dev/null type asciinema

show-usage() (
	set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail
	printf 'Usage: %s COMMAND OUTPUT-CAST-FILE\n' "${0@Q}"
	printf 'Usage example:\n'
	cmd='lispico-confetti /path/to/lispico-confetti/examples/games/labyrinth.confetti'
	printf '  %s %s labyrinth.cast\n' "${0@Q}" "${cmd@Q}"
)

if (( $# == 2 )) && [[ -n "$1" && -n "$2" ]]; then
	COMMAND_TO_CAPTURE=$1
	OUTPUT_CAST_FILE=$2
else
	>&2 show-usage
	exit 1
fi

set -o xtrace
asciinema rec -c "$COMMAND_TO_CAPTURE" -- "$OUTPUT_CAST_FILE"
