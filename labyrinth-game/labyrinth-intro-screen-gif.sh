#!/usr/bin/env bash
# License SPDX: MIT
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")
cd -- "$SCRIPT_DIR"

CMD=(
	../dev-scripts/asciinema-capture-to-gif.sh
	labyrinth-intro-screen.cast
	labyrinth-intro-screen.gif
	3.0 # Skip initialization
	2.1 # Skip “quitting the game” message
)

(set -o xtrace; "${CMD[@]}")

CMD=(
	../dev-scripts/scale-down-gif.sh
	labyrinth-intro-screen.gif
	labyrinth-intro-screen-small.gif
)

(set -o xtrace; "${CMD[@]}")
