#!/usr/bin/env bash
#
# Run ShellCheck against all repository *.sh scripts.
#
# Set directory to project root:
# shellcheck source-path=SCRIPTDIR/..

set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")
cd -- "$SCRIPT_DIR/.." # Switch to project root

# Guard dependencies
>/dev/null type git
>/dev/null type shellcheck

source tests/dev-scripts/colors.sh

GIT_FILES=$(git ls-files)
readarray -t GIT_FILES_LINES <<<"$GIT_FILES"

# Make sure wildcards are expanded instead of converted into plain text
shopt -s nullglob

passed=0
failed=0

for file in "${GIT_FILES_LINES[@]}"; do
  if [[ "$file" != *.sh ]]; then continue; fi
  if (( passed > 0 || failed > 0 )); then >&2 echo; fi # Empty line separator

  >&2 printf \
    '%s[INFO]%s Checking “%s%s%s” script…\n' \
    "$E_SECONDARY_COLOR" "$E_RESET_COLOR" \
    "$E_SECONDARY_COLOR" "$file" "$E_RESET_COLOR"

  if (set -o xtrace; shellcheck -x -- "$file"); then
    passed=$(( passed + 1 ))
    >&2 printf \
      '%s[PASS]%s “%s%s%s” script passed the ShellCheck\n' \
      "$E_PASS_COLOR" "$E_RESET_COLOR" \
      "$E_SECONDARY_COLOR" "$file" "$E_RESET_COLOR"
  else
    exit_code=$?
    failed=$(( failed + 1 ))
    >&2 printf \
      '%s[FAIL]%s “%s%s%s” script failed the ShellCheck (exit code: %s%d%s)\n' \
      "$E_FAIL_COLOR" "$E_RESET_COLOR" \
      "$E_FAIL_COLOR" "$file" "$E_RESET_COLOR" \
      "$E_FAIL_COLOR" "$exit_code" "$E_RESET_COLOR"
  fi
done

if (( failed != 0 )); then
  PASS_HL=$O_SECONDARY_COLOR
  FAIL_HL=$O_FAIL_COLOR
else
  PASS_HL=$O_PASS_COLOR
  FAIL_HL=$O_SECONDARY_COLOR
fi

>&2 echo
printf '%sPassed: %d%s, %sFailed: %d%s\n' \
  "$PASS_HL" "$passed" "$O_RESET_COLOR" \
  "$FAIL_HL" "$failed" "$O_RESET_COLOR"

# Final exit code
(( passed > 0 && failed == 0 ))
