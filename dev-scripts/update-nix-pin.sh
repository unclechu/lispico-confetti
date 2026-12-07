#!/usr/bin/env bash
#
# Update Nix pin associated with the Git submodule.
#
# Pin the same commit as Git submodule pins.
# Unstaged Git submodule pin takes priority,
# then staged, that whatever current repo pin is.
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
>/dev/null type nix-prefetch-url

source tests/dev-scripts/colors.sh

SUBMODULES=(
  lispico
  confetti
)

# Make sure wildcards are expanded instead of converted into plain text
shopt -s nullglob

SUBMODULE=
if (( $# == 1 )); then
  for submodule in "${SUBMODULES[@]}"; do
    # Wildcards are supported.
    # shellcheck disable=SC2053
    if [[ "$submodule" == $1 ]]; then
      if [[ -n "$SUBMODULE" ]]; then
        >&2 printf \
          '%s[FAIL]%s Conflicting match: “%s%s%s” vs. “%s%s%s”\n' \
          "$E_FAIL_COLOR" "$E_RESET_COLOR" \
          "$E_SECONDARY_COLOR" "$SUBMODULE" "$E_RESET_COLOR" \
          "$E_SECONDARY_COLOR" "$submodule" "$E_RESET_COLOR"
        exit 1
      fi
      SUBMODULE=$submodule
    fi
  done
fi

if [[ -z "$SUBMODULE" ]]; then
  >&2 printf '%s[FAIL]%s Incorrect arguments!\n' "$E_FAIL_COLOR" "$E_RESET_COLOR"
  (IFS='|'; >&2 printf 'Usage: %s %s\n' "${0@Q}" "${SUBMODULES[*]}")
  exit 1
fi

NIX_PIN_FILE=nix/${SUBMODULE}-pin.nix

PINNED_SUBMODULE_COMMIT=$(set -o xtrace; git -C "$SUBMODULE" rev-parse HEAD)

CURRENT_NIX_PIN_COMMIT=$(
  set -o xtrace
  nix-instantiate --eval --raw -A commit -- "$NIX_PIN_FILE"
)

if [[ "$CURRENT_NIX_PIN_COMMIT" == "$PINNED_SUBMODULE_COMMIT" ]]; then
  >&2 printf \
    '%s[SKIP]%s “%s%s%s” is already up-to-date\n' \
    "$E_SECONDARY_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$NIX_PIN_FILE" "$E_RESET_COLOR"
  exit 0
fi

(
  >&2 printf \
    '%s[INFO]%s Updating “commit” in “%s%s%s” from “%s%s%s” to “%s%s%s”…\n' \
    "$E_SECONDARY_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$NIX_PIN_FILE" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$CURRENT_NIX_PIN_COMMIT" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$PINNED_SUBMODULE_COMMIT" "$E_RESET_COLOR"
  CONTENTS=$(<"$NIX_PIN_FILE")
  readarray -t CONTENTS_LINES <<<"$CONTENTS"
  echo -n >"$NIX_PIN_FILE"
  for line in "${CONTENTS_LINES[@]}"; do
    >>"$NIX_PIN_FILE" printf '%s\n' "${line/commit = \"*\"/commit = \""$PINNED_SUBMODULE_COMMIT"\"}"
  done
)

COMMIT_URL=$(set -o xtrace; nix-instantiate --eval --raw -A url -- "$NIX_PIN_FILE")
OLD_NIX_HASH=$(set -o xtrace; nix-instantiate --eval --raw -A hash -- "$NIX_PIN_FILE")
NEW_SHA256_HASH=$(set -o xtrace; nix-prefetch-url --unpack --type sha256 -- "$COMMIT_URL")
NEW_NIX_HASH="sha256:$NEW_SHA256_HASH"

(
  >&2 printf \
    '%s[INFO]%s Updating “hash” in “%s%s%s” from “%s%s%s” to “%s%s%s”…\n' \
    "$E_SECONDARY_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$NIX_PIN_FILE" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$OLD_NIX_HASH" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$NEW_NIX_HASH" "$E_RESET_COLOR"
  CONTENTS=$(<"$NIX_PIN_FILE")
  readarray -t CONTENTS_LINES <<<"$CONTENTS"
  echo -n >"$NIX_PIN_FILE"
  for line in "${CONTENTS_LINES[@]}"; do
    >>"$NIX_PIN_FILE" printf '%s\n' "${line/hash = \"*\"/hash = \""$NEW_NIX_HASH"\"}"
  done
)

>&2 printf \
  '%s[OK]%s Nix pin “%s%s%s” is successfully updated to match the Git submodule:\n' \
  "$E_PASS_COLOR" "$E_RESET_COLOR" \
  "$E_SECONDARY_COLOR" "$NIX_PIN_FILE" "$E_RESET_COLOR"
if &>/dev/null type bat; then
  bat -- "$NIX_PIN_FILE"
else
  NEW_CONTENTS=$(<"$NIX_PIN_FILE")
  >&2 printf '%s\n' "$NEW_CONTENTS"
fi
