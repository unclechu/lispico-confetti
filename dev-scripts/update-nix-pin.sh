#!/usr/bin/env bash
#
# Update Nix pin associated with the Git submodule.
#
# Pin the same commit as Git submodule pins.
# Unstaged Git submodule pin takes priority,
# then staged, that whatever current repo pin is.
#
set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")
cd -- "$SCRIPT_DIR/.." # Switch to project root

# Guard dependencies
>/dev/null type git
>/dev/null type nix-instantiate
>/dev/null type nix-prefetch-url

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
        >&2 printf '[FAIL] Conflicting match: “%s” vs. “%s”\n' "$SUBMODULE" "$submodule"
        exit 1
      fi
      SUBMODULE=$submodule
    fi
  done
fi

if [[ -z "$SUBMODULE" ]]; then
  >&2 echo '[FAIL] Incorrect arguments!'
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
  >&2 printf '[SKIP] “%s” is already up-to-date\n' "$NIX_PIN_FILE"
  exit 0
fi

(
  >&2 printf \
    '[INFO] Updating “commit” in “%s” from “%s” to “%s”…\n' \
    "$NIX_PIN_FILE" "$CURRENT_NIX_PIN_COMMIT" "$PINNED_SUBMODULE_COMMIT"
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
    '[INFO] Updating “hash” in “%s” from “%s” to “%s”…\n' \
    "$NIX_PIN_FILE" "$OLD_NIX_HASH" "$NEW_NIX_HASH"
  CONTENTS=$(<"$NIX_PIN_FILE")
  readarray -t CONTENTS_LINES <<<"$CONTENTS"
  echo -n >"$NIX_PIN_FILE"
  for line in "${CONTENTS_LINES[@]}"; do
    >>"$NIX_PIN_FILE" printf '%s\n' "${line/hash = \"*\"/hash = \""$NEW_NIX_HASH"\"}"
  done
)

>&2 printf '[OK] Nix pin “%s” is successfully updated to match the Git submodule:\n' "$NIX_PIN_FILE"
if &>/dev/null type bat; then
  bat -- "$NIX_PIN_FILE"
else
  NEW_CONTENTS=$(<"$NIX_PIN_FILE")
  >&2 printf '%s\n' "$NEW_CONTENTS"
fi
