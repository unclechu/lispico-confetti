#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")
cd -- "$SCRIPT_DIR"

CMD=(
	../dev-scripts/asciinema-capture-to-gif.sh
	labyrinth-gameplay.cast
	labyrinth-gameplay.gif
	0.0 # Skip initialization
	0.0 # Skip “quitting the game” message
	1.0 # Keep last frame for 1 second
)

(set -o xtrace; "${CMD[@]}")

CMD=(
	../dev-scripts/scale-down-gif.sh
	labyrinth-gameplay.gif
	labyrinth-gameplay-small.gif
)

(set -o xtrace; "${CMD[@]}")
