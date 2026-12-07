#!/usr/bin/env bash
#
# Check that Nix pins are up-to-date with the Git submodules.
#
# Set directory to project root:
# shellcheck source-path=SCRIPTDIR/..
#
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")
cd -- "$SCRIPT_DIR/.." # Switch to project root

# Guard dependencies
>/dev/null type git
>/dev/null type nix-instantiate

source tests/dev-scripts/colors.sh

SUBMODULES=(
  lispico
  confetti
)

exit_code=0
handled=0

for submodule in "${SUBMODULES[@]}"; do
  if (( handled > 0 )); then >&2 echo; fi # Empty line separator
  >&2 printf \
    '%s[INFO]%s Checking “%s%s%s” submodule…\n' \
    "$E_SECONDARY_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$submodule" "$E_RESET_COLOR"

  nix_pin_file=nix/${submodule}-pin.nix
  pinned_submodule_commit=$(set -o xtrace; git -C "$submodule" rev-parse HEAD)

  current_nix_pin_commit=$(
    set -o xtrace
    nix-instantiate --eval --raw -A commit -- "$nix_pin_file"
  )

  if [[ "$current_nix_pin_commit" == "$pinned_submodule_commit" ]]; then
    >&2 printf \
      '%s[OK]%s “%s%s%s” Nix pin is up-to-date with submodule “%s%s%s” (commit: “%s%s%s”)\n' \
      "$E_PASS_COLOR" "$E_RESET_COLOR" \
      "$E_SECONDARY_COLOR" "$nix_pin_file" "$E_RESET_COLOR" \
      "$E_SECONDARY_COLOR" "$submodule" "$E_RESET_COLOR" \
      "$E_PASS_COLOR" "$current_nix_pin_commit" "$E_RESET_COLOR"
  else
    >&2 printf \
      '%s[ERR]%s “%s%s%s” Nix pin mismatches submodule “%s%s%s” (Nix: “%s%s%s” vs. Git: “%s%s%s”)\n' \
      "$E_FAIL_COLOR" "$E_RESET_COLOR" \
      "$E_FAIL_COLOR" "$nix_pin_file" "$E_RESET_COLOR" \
      "$E_SECONDARY_COLOR" "$submodule" "$E_RESET_COLOR" \
      "$E_FAIL_COLOR" "$current_nix_pin_commit" "$E_RESET_COLOR" \
      "$E_SECONDARY_COLOR" "$pinned_submodule_commit" "$E_RESET_COLOR"
    exit_code=1
  fi

  handled=$(( handled + 1 ))
done

if (( exit_code == 0 )); then
  >&2 printf \
    '\n%s[PASS]%s Checked %s%s%s submodule(s)\n' \
    "$E_PASS_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$handled" "$E_RESET_COLOR"
else
  >&2 printf \
    '\n%s[FAIL]%s Checked %s%s%s submodule(s)\n' \
    "$E_PASS_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$handled" "$E_RESET_COLOR"
fi

exit "$exit_code"
