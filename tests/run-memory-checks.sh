#!/usr/bin/env bash
#
# Run instrumented tests separately from the normal optimized build.
#
# Allow unicode quotes:
# shellcheck disable=SC1111
# Do not assume environment variables presence:
# shellcheck enable=check-unassigned-uppercase
# Set directory to project root:
# shellcheck source-path=SCRIPTDIR/..

set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

SCRIPT_DIR=$(dirname -- "${BASH_SOURCE[0]}")
cd -- "$SCRIPT_DIR/.." # Switch to project root

# The same flags reach both the interpreter objects and the test entry points.
# Limit the memory usage of instrumented builds by compiling sequentially.
export RUN_IN_PARALLEL=0
export C_TEST_TIMEOUT=180s
export C_TEST_VALGRIND=0
: "${CC:=gcc}"
export CC

# Guard dependencies
>/dev/null type mktemp
>/dev/null type rm
>/dev/null type -- "${CC}"

if (( $# != 1 )); then
  >&2 echo 'Usage: tests/run-memory-checks.sh address|thread|valgrind'
  exit 1
fi

# Isolate all generated executables from the ordinary build.
TMP_DIR=$(mktemp -d)
cleanup() { rm -rfv -- "$TMP_DIR"; }
trap cleanup EXIT
export C_TEST_OUTPUT_DIR="$TMP_DIR"

case "$1" in
  address)
    CFLAGS="${CFLAGS:-} -O1 -g"
    CFLAGS="$CFLAGS -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"
    export CFLAGS

    export ASAN_OPTIONS='detect_leaks=1:halt_on_error=1:exitcode=97'
    export LSAN_OPTIONS='exitcode=97'
    export UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1:exitcode=98'

    # Keep the instrumented CLI separate from the ordinary executable.
    export LISPICO_EXECUTABLE="$TMP_DIR/lispico-confetti"
    export LISPICO_TEST_TIMEOUT=180s

    (
      set -o xtrace
      OUTPUT_EXECUTABLE_NAME="$LISPICO_EXECUTABLE" ./build.sh
      tests/run-c.sh
      tests/run-examples.sh
      tests/run-cli.sh
      tests/run-source-highlight.sh
    )
    ;;

  thread)
    # TSan cannot be combined with ASan or run under Valgrind.
    export CFLAGS="${CFLAGS:-} -O1 -g -fno-omit-frame-pointer -fsanitize=thread"
    export TSAN_OPTIONS='halt_on_error=1:exitcode=66'
    (set -o xtrace; tests/run-c.sh tests/c/interpreter-multi-thread.c)
    ;;

  valgrind)
    # Use an unsanitized executable with debug information for Memcheck.
    export CFLAGS="${CFLAGS:-} -O1 -g -fno-omit-frame-pointer"
    >/dev/null type valgrind
    export C_TEST_VALGRIND=1

    RUN_C_TESTS_CMD=(
      tests/run-c.sh
      tests/c/parser-limits.c
      tests/c/parser-include-robustness.c
      tests/c/parser-macros.c
      tests/c/parse-time-arithmetic.c
      tests/c/expression-render.c
      tests/c/control-flow-interactions.c
      tests/c/evaluation-reuse.c
      tests/c/returned-value-lifetime.c
      tests/c/storage-boundaries.c
      tests/c/storage-ownership.c
      tests/c/storage-usage.c
      tests/c/parser-storage-growth.c
      tests/c/memory-wiping.c
    )

    (set -o xtrace; "${RUN_C_TESTS_CMD[@]}")
    ;;

  *)
    >&2 echo 'Usage: tests/run-memory-checks.sh address|thread|valgrind'
    exit 1
    ;;
esac
