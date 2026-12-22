#!/usr/bin/env bash
#
# Exercise the actual Lispico Confetti executable’s CLI, including evaluation and
# borrowed immutable values parsed from process arguments.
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

: "${LISPICO_EXECUTABLE:=./lispico-confetti}"
: "${LISPICO_TEST_TIMEOUT:=15s}"

# Keep existing plain-text expectations independent of an installed `bat`.
export LISPICO_SOURCE_HIGHLIGHT=none

# Guard dependencies
if [[ ! -x "$LISPICO_EXECUTABLE" ]]; then
  >&2 printf '“%s” is not executable (did you run “./build.sh” first?)\n' "$LISPICO_EXECUTABLE"
  exit 1
fi
>/dev/null type mktemp
>/dev/null type grep
>/dev/null type rm
>/dev/null type timeout
>/dev/null type cmp
>/dev/null type cat
>/dev/null type diff

source tests/dev-scripts/colors.sh

TMP_DIR="$(mktemp -d)"
cleanup() { rm -rfv -- "$TMP_DIR"; }
trap cleanup EXIT

# Different source files let each invocation inspect just one result.
printf 'id answer\n' > "$TMP_DIR/answer.confetti"
printf 'id numbers\n' > "$TMP_DIR/numbers.confetti"
printf 'id names\n' > "$TMP_DIR/names.confetti"
printf 'id values\n' > "$TMP_DIR/values.confetti"
printf 'id args\n' > "$TMP_DIR/args.confetti"
printf 'id argc\n' > "$TMP_DIR/argc.confetti"
printf 'arr-get argv 1\n' > "$TMP_DIR/argv-one.confetti"
printf 'is-frozen "answer"\n' > "$TMP_DIR/frozen-answer.confetti"
printf 'is-frozen "numbers"\n' > "$TMP_DIR/frozen-numbers.confetti"
printf 'arr-set "numbers" 0 999\n' > "$TMP_DIR/mutate-numbers.confetti"
printf 'set "answer" 999\n' > "$TMP_DIR/mutate-answer.confetti"
printf 'assert {is-immutable-ref answer}\narr-get argv 4\n' > "$TMP_DIR/string-copy.confetti"
printf 'str-set "answer" 0 90\n' > "$TMP_DIR/immutable-cli-string.confetti"
printf 'is-immutable-ref numbers\n' > "$TMP_DIR/immutable-cli-array.confetti"
printf 'has-immutable-refs names\n' > "$TMP_DIR/immutable-cli-array-elements.confetti"
printf 'is-immutable-ref argv\n' > "$TMP_DIR/immutable-argv.confetti"
printf 'has-immutable-refs {arr-concat names}\n' > "$TMP_DIR/immutable-empty-items.confetti"
printf 'exit 7\n' > "$TMP_DIR/exit.confetti"
printf '123\n' > "$TMP_DIR/stdin.confetti"
printf '\n  + 1 missing\n' > "$TMP_DIR/location.confetti"
printf 'do {\n  defer {id missing}; 123\n}\n' > "$TMP_DIR/deferred-location.confetti"

passed=0
failed=0

# Compare the complete stdout including final newlines. On successful runs
# stderr must be empty; on failures require an informative diagnostic.
run_case() {
  set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

  local name=$1
  local expected_status=$2
  local expected_stdout=$3
  local expected_error=$4
  shift 4

  local actual_status=0
  if timeout -- "$LISPICO_TEST_TIMEOUT" "$LISPICO_EXECUTABLE" "$@" \
    > "$TMP_DIR/actual.stdout" 2> "$TMP_DIR/actual.stderr"; then
    actual_status=0
  else
    actual_status=$?
  fi

  printf '%s' "$expected_stdout" > "$TMP_DIR/expected.stdout"
  local ok=1
  if (( actual_status != expected_status )); then ok=0; fi
  if ! cmp -s -- "$TMP_DIR/expected.stdout" "$TMP_DIR/actual.stdout"; then ok=0; fi
  if [[ -n "$expected_error" ]]; then
    if ! grep -Fq -- "$expected_error" "$TMP_DIR/actual.stderr"; then ok=0; fi
  elif [[ -s "$TMP_DIR/actual.stderr" ]]; then
    ok=0
  fi

  if (( ok )); then
    printf '%s[PASS]%s %s\n' "$O_PASS_COLOR" "$O_RESET_COLOR" "$name"
    (( passed += 1 ))
  else
    >&2 printf '%s[FAIL]%s %s: expected exit %d, got %d\n' \
      "$E_FAIL_COLOR" "$E_RESET_COLOR" "$name" "$expected_status" "$actual_status"
    >&2 printf 'Expected stdout:\n'
    >&2 cat -- "$TMP_DIR/expected.stdout"
    >&2 printf 'Actual stdout:\n'
    >&2 cat -- "$TMP_DIR/actual.stdout"
    >&2 printf 'Actual stderr:\n'
    >&2 cat -- "$TMP_DIR/actual.stderr"
    (( failed += 1 ))
  fi
}

# Help is intentionally a special case: its leading executable name varies
# according to LISPICO_EXECUTABLE, so inspect the relevant usage lines.
run_help_case() {
  set -o errexit || exit; set -o errtrace; set -o nounset; set -o pipefail

  local name=$1
  shift

  local actual_status=0
  if timeout -- "$LISPICO_TEST_TIMEOUT" "$LISPICO_EXECUTABLE" "$@" \
    > "$TMP_DIR/actual.stdout" 2> "$TMP_DIR/actual.stderr"; then
    actual_status=0
  else
    actual_status=$?
  fi

  if (( actual_status == 0 )) \
  && [[ ! -s "$TMP_DIR/actual.stderr" ]] \
  && grep -Fq -- 'Usage:' "$TMP_DIR/actual.stdout" \
  && grep -Fq -- '--arr-new' "$TMP_DIR/actual.stdout" \
  && grep -Fq -- '--freeze' "$TMP_DIR/actual.stdout" \
  && grep -Fq -- '--no-source-map' "$TMP_DIR/actual.stdout" \
  && grep -Fq -- '--source-context-before=N' "$TMP_DIR/actual.stdout"
  then
    printf '%s[PASS]%s %s\n' "$O_PASS_COLOR" "$O_RESET_COLOR" "$name"
    (( passed += 1 ))
  else
    >&2 printf '%s[FAIL]%s %s (exit %d)\n' "$E_FAIL_COLOR" "$E_RESET_COLOR" "$name" "$actual_status"
    >&2 cat -- "$TMP_DIR/actual.stdout" "$TMP_DIR/actual.stderr"
    (( failed += 1 ))
  fi
}

# Compare binary output in files. Shell variables cannot preserve NUL bytes.
cat > "$TMP_DIR/bytes.confetti" <<'EOF'
print-bytes 0x41414141
println-bytes
print-bytes-le 0x45444342
println-bytes-le
print-bytes-be 0x46474849
println-bytes-be
eprint-bytes 0x41414141
eprintln-bytes
eprint-bytes-le 0x45444342
eprintln-bytes-le
eprint-bytes-be 0x46474849
eprintln-bytes-be
print-bytes-le 0.5 -1 {arr 0 0x12345678}
eprintln-bytes-be 0.5 -1 {arr 0 0x12345678}
EOF
printf 'AAAA\nBCDE\nFGHI\n' > "$TMP_DIR/bytes.stdout"
printf 'AAAA\nBCDE\nFGHI\n' > "$TMP_DIR/bytes.stderr"
printf '\x00\x00\x00\x3F\xFF\xFF\xFF\xFF\x00\x00\x00\x00\x78\x56\x34\x12' \
  >> "$TMP_DIR/bytes.stdout"
printf '\x3F\x00\x00\x00\xFF\xFF\xFF\xFF\x00\x00\x00\x00\x12\x34\x56\x78\n' \
  >> "$TMP_DIR/bytes.stderr"
if timeout -- 15s "$LISPICO_EXECUTABLE" "$TMP_DIR/bytes.confetti" \
  > "$TMP_DIR/actual.stdout" 2> "$TMP_DIR/actual.stderr" \
  && cmp -- "$TMP_DIR/bytes.stdout" "$TMP_DIR/actual.stdout" \
  && cmp -- "$TMP_DIR/bytes.stderr" "$TMP_DIR/actual.stderr"; then
  printf '%s[PASS]%s Binary standard streams\n' "$O_PASS_COLOR" "$O_RESET_COLOR"
  (( passed += 1 ))
else
  >&2 printf '%s[FAIL]%s Binary standard streams\n' "$E_FAIL_COLOR" "$E_RESET_COLOR"
  (( failed += 1 ))
fi

printf 'println-bytes-le 123 "x"\n' > "$TMP_DIR/bad-bytes.confetti"
run_case 'validate all words before printing' 1 '' '(println-bytes-le) argument 2' \
  "$TMP_DIR/bad-bytes.confetti"

# Read back each pair to verify all six file writers and both borrowed streams.
cat > "$TMP_DIR/file-bytes.confetti" <<'EOF'
var "path" {arr-get args 0}
write-file-bytes path 0x41414141
append-file-bytes path 0x42424242
print {read-file path}
write-file-bytes-le path 0x46454443
append-file-bytes-be path 0x4748494A
print {read-file path}
write-file-bytes-be path 0x4B4C4D4E
append-file-bytes-le path 0x5251504F
print {read-file path}
write-file-bytes-be "/dev/stdout" 0x53545556
append-file-bytes-le "/dev/stderr" 0x5A595857
EOF
run_case 'binary file writers' 0 'AAAABBBBCDEFGHIJKLMNOPQRSTUV' 'WXYZ' \
  "$TMP_DIR/file-bytes.confetti" -- "$TMP_DIR/words.bin"

# Cross two conversion-buffer boundaries with signed zero, a NaN payload
# and the smallest positive subnormal. Build the reference bytes independently.
cat > "$TMP_DIR/samples.confetti" <<'EOF'
var "path" {arr-get args 0}
arr-new "samples" f32 513
arr-set "samples" 0 -0.0
arr-set "samples" 255 0.5
arr-set "samples" 256 {bit-cast f32 0x7FC12345}
arr-set "samples" 512 {bit-cast f32 1}
print-bytes-le {immutable-ref samples}
eprint-bytes-be samples
write-file-bytes-le path samples
append-file-bytes-be path {immutable-ref samples}
EOF
{
  printf '\x00\x00\x00\x80'
  for (( i = 1; i < 255; ++i )); do printf '\0\0\0\0'; done
  printf '\x00\x00\x00\x3F\x45\x23\xC1\x7F'
  for (( i = 257; i < 512; ++i )); do printf '\0\0\0\0'; done
  printf '\x01\x00\x00\x00'
} > "$TMP_DIR/samples.le"
{
  printf '\x80\x00\x00\x00'
  for (( i = 1; i < 255; ++i )); do printf '\0\0\0\0'; done
  printf '\x3F\x00\x00\x00\x7F\xC1\x23\x45'
  for (( i = 257; i < 512; ++i )); do printf '\0\0\0\0'; done
  printf '\x00\x00\x00\x01'
} > "$TMP_DIR/samples.be"
cat -- "$TMP_DIR/samples.le" "$TMP_DIR/samples.be" > "$TMP_DIR/samples.expected"
if timeout -- 15s "$LISPICO_EXECUTABLE" "$TMP_DIR/samples.confetti" -- "$TMP_DIR/samples.bin" \
  > "$TMP_DIR/actual.stdout" 2> "$TMP_DIR/actual.stderr" \
  && cmp -- "$TMP_DIR/samples.le" "$TMP_DIR/actual.stdout" \
  && cmp -- "$TMP_DIR/samples.be" "$TMP_DIR/actual.stderr" \
  && cmp -- "$TMP_DIR/samples.expected" "$TMP_DIR/samples.bin"; then
  printf '%s[PASS]%s Multi-chunk binary output\n' "$O_PASS_COLOR" "$O_RESET_COLOR"
  (( passed += 1 ))
else
  >&2 printf '%s[FAIL]%s Multi-chunk binary output\n' "$E_FAIL_COLOR" "$E_RESET_COLOR"
  (( failed += 1 ))
fi

# Conditional compilation must not introduce runtime symbols or process
# excluded includes and directives. The same source has two possible results.
printf 'when-defined "DEBUG" {id 42}\nwhen-not-defined "DEBUG" {id 7}\n' > "$TMP_DIR/condition.confetti"
printf 'when-defined "DEBUG" {instruction "selected"; id 42}\nwhen-not-defined "DEBUG" {id 7}\n' > "$TMP_DIR/condition-metadata.confetti"
printf 'assert {== {kind-of "DEBUG"; id empty-kind}}\nid 42\n' > "$TMP_DIR/condition-no-runtime-symbol.confetti"
printf 'when-defined "DEBUG" {include "missing-file.confetti"}\nwhen-not-defined "DEBUG" {id 7}\n' > "$TMP_DIR/condition-missing-include.confetti"
run_case 'undefined parse-time flag' 0 $'SYM_VARIABLE(TYPE_U32(7))\n' '' \
  -p "$TMP_DIR/condition.confetti"
run_case 'joined -D flag' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p -DDEBUG "$TMP_DIR/condition.confetti"
run_case 'separate -D flag' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p -D DEBUG "$TMP_DIR/condition.confetti"
run_case 'long --define flag' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p --define DEBUG "$TMP_DIR/condition.confetti"
run_case 'equals --define flag' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p --define=DEBUG "$TMP_DIR/condition.confetti"
run_case 'duplicate parse-time flag' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p -DDEBUG --define DEBUG "$TMP_DIR/condition.confetti"
# Source changes affect CLI flags without changing runtime variables.
cat > "$TMP_DIR/undefine.confetti" <<'SOURCE'
when-defined "DEBUG" {println "before"}
undefine "DEBUG"
when-not-defined "DEBUG" {println "after"}
assert {DEBUG == 9}
define "DEBUG"
when-defined "DEBUG" {println "redefined"}
42
SOURCE
run_case 'undefine and redefine CLI flags in source order' 0 \
  $'before\nafter\nredefined\nSYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p -DDEBUG --define DEBUG --var DEBUG u32:9 "$TMP_DIR/undefine.confetti"

run_case 'parse-time flags do not create runtime symbols' 0 \
  $'SYM_VARIABLE(TYPE_U32(42))\n' '' -p -DDEBUG "$TMP_DIR/condition-no-runtime-symbol.confetti"
run_case 'runtime --var does not define a parse-time flag' 0 \
  $'SYM_VARIABLE(TYPE_U32(7))\n' '' \
  -p --var DEBUG u32:1 "$TMP_DIR/condition.confetti"
run_case 'conditional compilation without source maps' 0 \
  $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p --no-source-map -DDEBUG "$TMP_DIR/condition.confetti"
run_case 'selected branch collects instruction' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p -DDEBUG "$TMP_DIR/condition-metadata.confetti"
run_case 'excluded branch ignores missing include' 0 $'SYM_VARIABLE(TYPE_U32(7))\n' '' \
  -p "$TMP_DIR/condition-missing-include.confetti"
run_case 'defined branch processes missing include' 1 '' 'Unable to open include' \
  -DDEBUG "$TMP_DIR/condition-missing-include.confetti"
run_case 'flags after script argument separator are untouched' 0 \
  $'SYM_VARIABLE(TYPE_U32(7))\n' '' -p "$TMP_DIR/condition.confetti" -- -DDEBUG
run_case 'missing -D flag name' 1 '' 'requires a flag name' -D
run_case 'empty --define flag name' 1 '' 'must be nonempty' --define=
run_case 'reject -D untyped values' 1 '' 'requires TYPE:VALUE' -DDEBUG=1
run_case 'reject --define untyped values' 1 '' 'requires TYPE:VALUE' --define=DEBUG=1
run_case 'reject -D when followed by an option' 1 '' 'cannot start with a dash' -D -p

# All five parse-time types, CLI override ordering and source removal.
cat > "$TMP_DIR/typed-definitions.confetti" <<'SOURCE'
println {descend {show U}}
println {descend {show I}}
println {descend {show F}}
println {descend {show S}}
println {descend {show N}}
println {descend {show FLAG}}
define "U" 0
assert {descend {kind-of "U" != empty-kind}}
undefine "U"
assert {descend {kind-of "U" == empty-kind}}
define "U" 42
descend {id U}
SOURCE
TYPED_DEFINITIONS_OUTPUT=$'TYPE_U32(1_000)\nTYPE_I32(123)\nTYPE_F32(1.25)\n'
TYPED_DEFINITIONS_OUTPUT+=$'TYPE_STRING("a=b:c")\nTYPE_NAME(foo)\nTYPE_U32(1)\n'
TYPED_DEFINITIONS_OUTPUT+=$'SYM_VARIABLE(TYPE_U32(42))\n'
run_case 'typed definitions and last CLI value wins' 0 \
  "$TYPED_DEFINITIONS_OUTPUT" '' \
  -p -DU=u32:1 --define=U=u32:1_000 -D I=i32:123 -DF=f32:1.25 \
  --define 'S=s:a=b:c' -DN=name:foo -DFLAG=s:old -DFLAG "$TMP_DIR/typed-definitions.confetti"
run_case 'reject unknown definition type' 1 '' 'invalid parse-time value type' -DX=array:1
run_case 'reject overflowing definition value' 1 '' 'invalid parse-time value' -DX=u32:4294967296
run_case 'reject empty name value' 1 '' 'invalid parse-time name value' -DX=name:
run_case 'reject empty definition name' 1 '' 'must be nonempty' -D=s:foo

# Initial type identifiers are ordinary definitions, below CLI values.
cat > "$TMP_DIR/type-definitions.confetti" <<'SOURCE'
assert {descend {get "u32"} == "overridden"}
define "u32" s
assert {descend {type-of "text" == u32}}
undefine "u32"
assert {descend {kind-of "u32" == empty-kind}}
define "u32" 1
descend {type-of 42 == u32}
SOURCE
run_case 'CLI type definition overrides an initial type identifier' 0 \
  $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p -Du32=s:overridden "$TMP_DIR/type-definitions.confetti"

# Initial booleans and conversion targets can be overridden independently of runtime.
cat > "$TMP_DIR/initial-definitions.confetti" <<'SOURCE'
assert {descend true == 7}
assert {true == 1}
assert {descend false == 0}
assert {descend {type u32 42} == "42"}
descend {kind-of {str "tr" "ue"} != empty-kind}
SOURCE
run_case 'CLI overrides initial boolean and conversion type definitions' 0 \
  $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p -Dtrue=u32:7 -Du32=u32:4 "$TMP_DIR/initial-definitions.confetti"

# Numeric constants are likewise overridable without changing runtime symbols.
cat > "$TMP_DIR/numeric-definitions.confetti" <<'SOURCE'
macro-assert {id {pi + 1} == 43}
assert {pi > 3.0}
undefine "pi"
macro-assert {kind-of "pi" == empty-kind}
descend {u32-max + 1}
SOURCE
run_case 'CLI override of a numeric constant leaves runtime unchanged' 0 \
  $'SYM_VARIABLE(TYPE_U32(0))\n' '' \
  -p -Dpi=u32:42 "$TMP_DIR/numeric-definitions.confetti"

# Symbol storage is allocated after parsing, using host-facing metadata.
printf 'instruction "symbols-capacity" 1024\nid 42\n' > "$TMP_DIR/symbol-capacity.confetti"
printf 'instruction "symbols-capacity" 0\nid 42\n' > "$TMP_DIR/symbol-capacity-zero.confetti"
printf 'instruction "symbols-capacity" 3\nid 42\n' > "$TMP_DIR/symbol-capacity-not-power-of-two.confetti"
printf 'instruction "symbols-capacity" "1024"\nid 42\n' > "$TMP_DIR/symbol-capacity-string.confetti"
printf 'instruction "symbols-capacity" -4\nid 42\n' > "$TMP_DIR/symbol-capacity-negative.confetti"
printf 'instruction "symbols-capacity" 1024 2048\nid 42\n' > "$TMP_DIR/symbol-capacity-many-args.confetti"
printf 'instruction "symbols-capacity"\nid 42\n' > "$TMP_DIR/symbol-capacity-no-args.confetti"
printf 'instruction "symbols-capacity" 1024\ninstruction "symbols-capacity" 2048\nid 42\n' \
  > "$TMP_DIR/symbol-capacity-duplicate.confetti"
printf 'when-defined "BIG" {instruction "symbols-capacity" 1024}\nid 42\n' \
  > "$TMP_DIR/symbol-capacity-conditional.confetti"
printf 'include "symbol-capacity.confetti"\nid 42\n' > "$TMP_DIR/symbol-capacity-included.confetti"
printf 'include "symbol-capacity-not-power-of-two.confetti"\nid 42\n' \
  > "$TMP_DIR/symbol-capacity-included-invalid.confetti"

printf 'Testing symbol-table capacity instruction…\n'
run_case 'default symbol capacity unchanged' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -p "$TMP_DIR/stdin.confetti"
run_case 'host uses declared symbol capacity' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p "$TMP_DIR/symbol-capacity.confetti"
run_case 'host uses capacity with no source map' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --no-source-map -p "$TMP_DIR/symbol-capacity.confetti"
run_case 'host resolves capacity from included file' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p "$TMP_DIR/symbol-capacity-included.confetti"
run_case 'host ignores excluded capacity instruction' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p "$TMP_DIR/symbol-capacity-conditional.confetti"
run_case 'host applies selected capacity instruction' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p -DBIG "$TMP_DIR/symbol-capacity-conditional.confetti"
run_case 'reject zero symbol capacity' 1 '' 'positive power of two' \
  "$TMP_DIR/symbol-capacity-zero.confetti"
run_case 'reject non-power-of-two symbol capacity' 1 '' 'positive power of two' \
  "$TMP_DIR/symbol-capacity-not-power-of-two.confetti"
run_case 'reject string symbol capacity' 1 '' 'u32 literal' \
  "$TMP_DIR/symbol-capacity-string.confetti"
run_case 'reject negative symbol capacity' 1 '' 'u32 literal' \
  "$TMP_DIR/symbol-capacity-negative.confetti"
run_case 'reject multiple capacity arguments' 1 '' 'exactly one u32 argument' \
  "$TMP_DIR/symbol-capacity-many-args.confetti"
run_case 'reject absent capacity argument' 1 '' 'exactly one u32 argument' \
  "$TMP_DIR/symbol-capacity-no-args.confetti"
run_case 'reject duplicate capacity instruction' 1 '' 'declared more than once' \
  "$TMP_DIR/symbol-capacity-duplicate.confetti"
run_case 'report invalid capacity source location' 1 '' \
  "$TMP_DIR/symbol-capacity-not-power-of-two.confetti:1:1" \
  "$TMP_DIR/symbol-capacity-not-power-of-two.confetti"
run_case 'report invalid capacity in included file' 1 '' \
  'Included from' "$TMP_DIR/symbol-capacity-included-invalid.confetti"
run_case 'report invalid capacity without source map' 1 '' \
  'positive power of two' --no-source-map "$TMP_DIR/symbol-capacity-not-power-of-two.confetti"

# Demonstrate that this changes the actual table capacity, not just metadata.
capacity_cli_args=()
for ((i = 0; i < 520; ++i)); do
  capacity_cli_args+=(--var "capacity-var-$i" u32:1)
done
run_case 'default symbol capacity cannot fit 520 CLI definitions' 1 '' \
  'symbol' -p "$TMP_DIR/stdin.confetti" "${capacity_cli_args[@]}"
run_case 'requested capacity fits 520 CLI definitions' 0 \
  $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p "$TMP_DIR/symbol-capacity.confetti" "${capacity_cli_args[@]}"

# The desktop host reads this instruction after parsing and before evaluation.
printf 'instruction "print-result"\n+ 123 321\n' > "$TMP_DIR/print-result-instruction.confetti"
printf 'instruction "print-result"\nexit 7\n' > "$TMP_DIR/print-result-exit.confetti"
printf 'instruction "print-result"\narr 1 2\n' > "$TMP_DIR/print-result-array.confetti"
printf 'instruction "print-result"\nprintln "hello"\n' > "$TMP_DIR/print-result-empty.confetti"
printf 'instruction "print-result" 1\nid 42\n' > "$TMP_DIR/print-result-extra-arg.confetti"
printf 'instruction "print-result" "yes"\nid 42\n' > "$TMP_DIR/print-result-string-arg.confetti"
printf 'instruction "print-result"\ninstruction "print-result"\nid 42\n' \
  > "$TMP_DIR/print-result-duplicate.confetti"
printf 'instruction "print-result"\n' > "$TMP_DIR/print-result-included.confetti"
printf 'include "print-result-included.confetti"\nid 42\n' \
  > "$TMP_DIR/print-result-include-main.confetti"
printf 'include "print-result-extra-arg.confetti"\nid 42\n' \
  > "$TMP_DIR/print-result-include-invalid.confetti"
printf 'when-defined "PRINT" {instruction "print-result"}\nid 42\n' \
  > "$TMP_DIR/print-result-conditional.confetti"
printf 'instruction "unknown-instruction"\nid 42\n' \
  > "$TMP_DIR/print-result-unknown.confetti"

printf 'Testing print-result host instruction…\n'
run_case 'print-result instruction enables output' 0 \
  $'SYM_VARIABLE(TYPE_U32(444))\n' '' "$TMP_DIR/print-result-instruction.confetti"
run_case 'print-result instruction works without source mapping' 0 \
  $'SYM_VARIABLE(TYPE_U32(444))\n' '' \
  --no-source-map "$TMP_DIR/print-result-instruction.confetti"
run_case 'explicit -p still enables printing' 0 \
  $'SYM_VARIABLE(TYPE_U32(444))\n' '' \
  -p "$TMP_DIR/print-result-instruction.confetti"
run_case 'explicit --no-print-result overrides instruction' 0 '' '' \
  --no-print-result "$TMP_DIR/print-result-instruction.confetti"
run_case 'explicit --no-print-result last wins' 0 '' '' \
  -p --no-print-result "$TMP_DIR/print-result-instruction.confetti"
run_case 'explicit -p after --no-print-result wins' 0 \
  $'SYM_VARIABLE(TYPE_U32(444))\n' '' \
  --no-print-result -p "$TMP_DIR/print-result-instruction.confetti"
run_case 'explicit --print-result after --no-print-result wins' 0 \
  $'SYM_VARIABLE(TYPE_U32(444))\n' '' \
  --no-print-result --print-result "$TMP_DIR/print-result-instruction.confetti"
run_case 'explicit --no-print-result without instruction' 0 '' '' \
  --no-print-result "$TMP_DIR/stdin.confetti"
run_case 'print-result instruction preserves exit code' 7 $'SYM_EMPTY\n' '' \
  "$TMP_DIR/print-result-exit.confetti"
run_case 'print-result instruction prints array' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_U32, [1, 2]))\n' '' \
  "$TMP_DIR/print-result-array.confetti"
run_case 'print-result instruction prints empty result' 0 $'hello\nSYM_EMPTY\n' '' \
  "$TMP_DIR/print-result-empty.confetti"
run_case 'print-result instruction from included file' 0 \
  $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  "$TMP_DIR/print-result-include-main.confetti"
run_case 'host ignores unrecognized instruction' 0 '' '' \
  "$TMP_DIR/print-result-unknown.confetti"
run_case 'excluded print-result instruction has no effect' 0 '' '' \
  "$TMP_DIR/print-result-conditional.confetti"
run_case 'selected print-result instruction enables output' 0 \
  $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -DPRINT "$TMP_DIR/print-result-conditional.confetti"
run_case 'reject print-result argument' 1 '' 'expected no arguments' \
  "$TMP_DIR/print-result-extra-arg.confetti"
run_case 'reject print-result string argument' 1 '' 'expected no arguments' \
  "$TMP_DIR/print-result-string-arg.confetti"
run_case 'reject duplicate print-result instruction' 1 '' 'declared more than once' \
  "$TMP_DIR/print-result-duplicate.confetti"
run_case 'invalid print-result source location' 1 '' \
  "$TMP_DIR/print-result-extra-arg.confetti:1:1" \
  "$TMP_DIR/print-result-extra-arg.confetti"
run_case 'invalid print-result in included file has include trace' 1 '' \
  'Included from' "$TMP_DIR/print-result-include-invalid.confetti"
run_case 'invalid print-result without source map' 1 '' \
  'expected no arguments' \
  --no-source-map "$TMP_DIR/print-result-extra-arg.confetti"

printf 'Testing CLI source selection and result printing…\n'
run_case 'no print result by default' 0 '' '' "$TMP_DIR/stdin.confetti"
run_case 'print final result' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -p "$TMP_DIR/stdin.confetti"
run_case 'grouped -ps uses the following source path' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -ps "$TMP_DIR/stdin.confetti"
run_case 'source before print flag' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  "$TMP_DIR/stdin.confetti" -p
run_case 'long source option' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  --print-result --source-file "$TMP_DIR/stdin.confetti"
run_case 'equals source option' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -p "--source-file=$TMP_DIR/stdin.confetti"
run_case 'stdin by default' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -p < "$TMP_DIR/stdin.confetti"
run_case 'stdin with -s -' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -ps - < "$TMP_DIR/stdin.confetti"
run_case 'grouped -ps with process substitution' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -ps <(printf '123\n')
run_case 'custom exit status remains unchanged by -p' 7 $'SYM_EMPTY\n' '' \
  -p "$TMP_DIR/exit.confetti"
run_help_case 'short help exits successfully' -h
run_help_case 'long help exits successfully' --help
run_help_case 'grouped help exits successfully' -ph

printf '\nTesting evaluation source locations…\n'
run_case 'source map is enabled by default' 1 '' \
  "$TMP_DIR/location.confetti:2:7: Undefined variable" "$TMP_DIR/location.confetti"
run_case 'source map can be disabled' 1 '' \
  'Expression Index 3: Undefined variable' --no-source-map "$TMP_DIR/location.confetti"
run_case 'disabled map after positional source' 1 '' \
  'Expression Index 3: Undefined variable' "$TMP_DIR/location.confetti" --no-source-map
run_case 'deferred error retains its source location' 1 '' \
  "$TMP_DIR/deferred-location.confetti:2:13: Undefined variable" "$TMP_DIR/deferred-location.confetti"

# Exact stderr comparison for the source excerpt and arrow placement.
run_location_case() {
  local name=$1
  local expected_stderr=$2
  shift 2

  local actual_status=0
  if timeout -- "$LISPICO_TEST_TIMEOUT" \
  "$LISPICO_EXECUTABLE" "$@" \
  > "$TMP_DIR/actual.stdout" \
  2> "$TMP_DIR/actual.stderr"
  then
    actual_status=0
  else
    actual_status=$?
  fi

  printf '%s' "$expected_stderr" > "$TMP_DIR/expected.stderr"
  if (( actual_status == 1 )) \
  && [[ ! -s "$TMP_DIR/actual.stdout" ]] \
  && cmp -s -- "$TMP_DIR/expected.stderr" "$TMP_DIR/actual.stderr"; then
    printf '%s[PASS]%s %s\n' "$O_PASS_COLOR" "$O_RESET_COLOR" "$name"
    (( passed += 1 ))
  else
    >&2 printf '%s[FAIL]%s %s (exit %d)\n' "$E_FAIL_COLOR" "$E_RESET_COLOR" "$name" "$actual_status"
    >&2 diff -u -- "$TMP_DIR/expected.stderr" "$TMP_DIR/actual.stderr" || true
    (( failed += 1 ))
  fi
}

printf '10\n20\n30\n40\n  + 1 missing\n' > "$TMP_DIR/context.confetti"
run_location_case 'default three preceding lines' \
  "[FAIL] Evaluation failed: $TMP_DIR/context.confetti:5:7: Undefined variable"$'\n2 | 20\n3 | 30\n4 | 40\n5 |   + 1 missing\n  |       ↑\n' \
  "$TMP_DIR/context.confetti"
run_location_case 'custom single preceding line' \
  "[FAIL] Evaluation failed: $TMP_DIR/context.confetti:5:7: Undefined variable"$'\n4 | 40\n5 |   + 1 missing\n  |       ↑\n' \
  --source-context-before=1 "$TMP_DIR/context.confetti"
run_location_case 'zero preceding lines with separate option value' \
  "[FAIL] Evaluation failed: $TMP_DIR/context.confetti:5:7: Undefined variable"$'\n5 |   + 1 missing\n  |       ↑\n' \
  --source-context-before 0 "$TMP_DIR/context.confetti"
# Every tab is displayed as four spaces, including tabs before the error.
printf '\t123\n\t+ 1\tmissing\n' > "$TMP_DIR/tab-location.confetti"
run_location_case 'tabs use fixed-width spacing in excerpt and arrow' \
  "[FAIL] Evaluation failed: $TMP_DIR/tab-location.confetti:2:6: Undefined variable"$'\n1 |     123\n2 |     + 1    missing\n  |            ↑\n' \
  "$TMP_DIR/tab-location.confetti"
run_location_case 'no source map omits excerpt' \
  $'[FAIL] Evaluation failed: Expression Index 7: Undefined variable\n' \
  --no-source-map "$TMP_DIR/context.confetti"
# Parsing include traces are preserved without expression source maps.
printf 'include "chain.confetti"\n' > "$TMP_DIR/include-main.confetti"
printf 'include "deep-parse-error.confetti"\n' > "$TMP_DIR/chain.confetti"
printf '1\n}\n' > "$TMP_DIR/deep-parse-error.confetti"
run_location_case 'nested include parsing trace without source map' \
  "[FAIL] Parsing failed: $TMP_DIR/deep-parse-error.confetti:2:1: Confetti parse error at byte 2: found '}' without matching '{'"$'\n'"Included from $TMP_DIR/chain.confetti:1:1"$'\n'"Included from $TMP_DIR/include-main.confetti:1:1"$'\n' \
  --no-source-map "$TMP_DIR/include-main.confetti"
run_case 'reject malformed source context' 1 '' 'invalid value for --source-context-before' \
  --source-context-before=oops "$TMP_DIR/context.confetti"
run_case 'reject missing source context value' 1 '' 'requires a line count' \
  "$TMP_DIR/context.confetti" --source-context-before

printf '\nTesting CLI variables and arrays…\n'
run_case 'u32 scalar' 0 $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -p --var answer u32:123 "$TMP_DIR/answer.confetti"
run_case 'converted i32 scalar' 0 $'SYM_VARIABLE(TYPE_I32(123))\n' '' \
  -p --var answer i32:123 "$TMP_DIR/answer.confetti"
run_case 'converted f32 scalar' 0 $'SYM_VARIABLE(TYPE_F32(123.000000))\n' '' \
  -p --var answer f32:123 "$TMP_DIR/answer.confetti"
run_case 'typed pseudo-boolean' 0 $'SYM_VARIABLE(TYPE_I32(1))\n' '' \
  -p --var answer i32:true "$TMP_DIR/answer.confetti"
run_case 'scalar string with punctuation' 0 $'SYM_VARIABLE(TYPE_STRING("hello, [world]!"))\n' '' \
  -p --var answer 's:hello, [world]!' "$TMP_DIR/answer.confetti"
run_case 'empty scalar string' 0 $'SYM_VARIABLE(TYPE_STRING(""))\n' '' \
  -p --var answer s: "$TMP_DIR/answer.confetti"
run_case 'CLI scalar string borrows immutable argument bytes' 0 $'SYM_VARIABLE(TYPE_STRING("s:Alpha"))\n' '' \
  -p --var answer s:Alpha "$TMP_DIR/string-copy.confetti"
run_case 'CLI string rejects in-place writes' 1 '' 'immutable string reference' \
  -p --var answer s:Alpha "$TMP_DIR/immutable-cli-string.confetti"
run_case 'CLI numeric array is an immutable reference' 0 $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p --arr numbers u32 2 1 2 "$TMP_DIR/immutable-cli-array.confetti"
run_case 'CLI string-array elements are immutable references' 0 $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p --arr names s 2 Alice Bob "$TMP_DIR/immutable-cli-array-elements.confetti"
run_case 'argv is an immutable array reference' 0 $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p "$TMP_DIR/immutable-argv.confetti"
run_case 'empty CLI string references survive array concatenation' 0 \
  $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p --arr-new names s 1 "$TMP_DIR/immutable-empty-items.confetti"
run_case 'CLI array rejects in-place writes' 1 '' 'immutable array reference' \
  -p --arr numbers u32 2 1 2 "$TMP_DIR/mutate-numbers.confetti"
run_case 'dense u32 array' 0 $'SYM_ARRAY(ARRAY(TYPE_U32, [1, 2, 3, 4, 5, 6]))\n' '' \
  -p --arr numbers u32 6 1 2 3 4 5 6 "$TMP_DIR/numbers.confetti"
run_case 'dense i32 array' 0 $'SYM_ARRAY(ARRAY(TYPE_I32, [10, -20, 30]))\n' '' \
  -p --arr numbers i32 3 10 -20 30 "$TMP_DIR/numbers.confetti"
run_case 'dense f32 array' 0 $'SYM_ARRAY(ARRAY(TYPE_F32, [1.000000, 2.500000, -3.000000]))\n' '' \
  -p --arr numbers f32 3 1 2.5 -3 "$TMP_DIR/numbers.confetti"
run_case 'dense array with pseudo-booleans' 0 $'SYM_ARRAY(ARRAY(TYPE_U32, [1, 0, 1]))\n' '' \
  -p --arr numbers u32 3 true false true "$TMP_DIR/numbers.confetti"
run_case 'dense string array' 0 $'SYM_ARRAY(ARRAY(TYPE_STRING, ["Alice", "Bob", "Charlie"]))\n' '' \
  -p --arr names s 3 Alice Bob Charlie "$TMP_DIR/names.confetti"
run_case 'option-looking values and empty string in dense array' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_STRING, ["[", "]", "--help", ""]))\n' '' \
  -p --arr values s 4 '[' ']' '--help' '' "$TMP_DIR/values.confetti"
run_case 'standalone -- is an array element when within count' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_STRING, ["--", "-p"]))\n' '' \
  -p --arr values s 2 -- -p "$TMP_DIR/values.confetti"
run_case 'zero-length dense array' 0 $'SYM_ARRAY(ARRAY(TYPE_U32, []))\n' '' \
  -p --arr numbers u32 0 "$TMP_DIR/numbers.confetti"
run_case 'zero-length sparse array' 0 $'SYM_ARRAY(ARRAY(TYPE_U32, []))\n' '' \
  -p --arr-new numbers u32 0 "$TMP_DIR/numbers.confetti"
run_case 'sparse array preserves zero-filled gap' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_U32, [123, 321, 0, 567]))\n' '' \
  -p --arr-new numbers u32 4 \
  --arr-set numbers 0 123 --arr-set numbers 1 321 --arr-set numbers 3 567 \
  "$TMP_DIR/numbers.confetti"
run_case 'sparse string array preserves empty gaps' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_STRING, ["", "[middle]", ""]))\n' '' \
  -p --arr-new names s 3 --arr-set names 1 '[middle]' "$TMP_DIR/names.confetti"
run_case 'arr-set also works on dense arrays' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_U32, [9, 2]))\n' '' \
  -p --arr numbers u32 2 1 2 --arr-set numbers 0 9 "$TMP_DIR/numbers.confetti"
run_case 'freeze scalar after definition' 0 $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p --var answer u32:100 --freeze answer "$TMP_DIR/frozen-answer.confetti"
run_case 'freeze array after initialization' 0 $'SYM_VARIABLE(TYPE_U32(1))\n' '' \
  -p --arr-new numbers u32 2 --arr-set numbers 0 7 --freeze numbers \
  "$TMP_DIR/frozen-numbers.confetti"
run_case 'frozen scalar cannot be changed by script' 1 '' 'is frozen' \
  --var answer u32:100 --freeze answer "$TMP_DIR/mutate-answer.confetti"
run_case 'frozen array cannot be changed by script' 1 '' 'is frozen' \
  --arr-new numbers u32 2 --freeze numbers "$TMP_DIR/mutate-numbers.confetti"

# These are the same quoted-array interpolation patterns documented in README.
numbers=(10 20 30 40)
run_case 'Bash numeric array interpolation' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_U32, [10, 20, 30, 40]))\n' '' \
  -p --arr numbers u32 "${#numbers[@]}" "${numbers[@]}" "$TMP_DIR/numbers.confetti"
values=('hello, world' 'some [text]' '--help' '')
run_case 'Bash string array interpolation preserves argument boundaries' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_STRING, ["hello, world", "some [text]", "--help", ""]))\n' '' \
  -p --arr values s "${#values[@]}" "${values[@]}" "$TMP_DIR/values.confetti"

printf '\nTesting original arguments, raw arguments and overrides…\n'
run_case 'argv preserves original grouped option' 0 $'SYM_VARIABLE(TYPE_STRING("-ps"))\n' '' \
  -ps "$TMP_DIR/argv-one.confetti"
run_case 'argc includes executable, options and separator' 0 $'SYM_VARIABLE(TYPE_U32(6))\n' '' \
  -p "$TMP_DIR/argc.confetti" -- --help 'two words'
run_case 'raw args preserve punctuation and spaces' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_STRING, ["--help", "two words", ""]))\n' '' \
  -p "$TMP_DIR/args.confetti" -- --help 'two words' ''
run_case 'args is empty when -- is absent' 0 $'SYM_ARRAY(ARRAY(TYPE_STRING, []))\n' '' \
  -p "$TMP_DIR/args.confetti"
run_case 'raw arguments are not interpreted as source/options' 0 \
  $'SYM_ARRAY(ARRAY(TYPE_STRING, ["--var", "x", "u32:5"]))\n' '' \
  -p "$TMP_DIR/args.confetti" -- --var x u32:5
run_case 'CLI definition overrides argc' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p --var argc u32:42 "$TMP_DIR/argc.confetti"
run_case 'CLI array overrides args' 0 $'SYM_ARRAY(ARRAY(TYPE_STRING, ["own"]))\n' '' \
  -p --arr args s 1 own "$TMP_DIR/args.confetti" -- ignored

printf '\nTesting CLI failures…\n'
run_case 'unknown long option' 1 '' 'unknown option' --no-such-option
run_case 'invalid grouped short options' 1 '' 'must be last' -sp "$TMP_DIR/stdin.confetti"
run_case 'missing grouped source' 1 '' 'requires a file path' -ps
run_case 'duplicate source' 1 '' 'source file specified more than once' \
  "$TMP_DIR/stdin.confetti" "$TMP_DIR/answer.confetti"
run_case 'missing input file' 1 '' 'No such file or directory' \
  -s "$TMP_DIR/no-such-file.confetti"
run_case 'invalid unsigned scalar' 1 '' 'invalid or out-of-range numeric value' \
  --var answer u32:-1 "$TMP_DIR/answer.confetti"
run_case 'duplicate scalar definition' 1 '' 'specified more than once' \
  --var answer u32:1 --var answer u32:2 "$TMP_DIR/answer.confetti"
run_case 'duplicate array and scalar definition' 1 '' 'specified more than once' \
  --arr-new numbers u32 2 --var numbers u32:1 "$TMP_DIR/numbers.confetti"
run_case 'missing dense array values' 1 '' 'fewer elements' \
  --arr numbers u32 4 1 2
run_case 'bad array length' 1 '' 'invalid length' \
  --arr-new numbers u32 -1 "$TMP_DIR/numbers.confetti"
run_case 'bad dense numeric element' 1 '' 'invalid or out-of-range element at index 1' \
  --arr numbers i32 2 1 1.5 "$TMP_DIR/numbers.confetti"
run_case 'bad sparse numeric element' 1 '' 'invalid element value' \
  --arr-new numbers u32 1 --arr-set numbers 0 -1 "$TMP_DIR/numbers.confetti"
run_case 'sparse assignment before definition' 1 '' 'not previously defined' \
  --arr-set numbers 0 1 --arr-new numbers u32 2 "$TMP_DIR/numbers.confetti"
run_case 'sparse assignment out of bounds' 1 '' 'out of bounds' \
  --arr-new numbers u32 2 --arr-set numbers 2 1 "$TMP_DIR/numbers.confetti"
run_case 'freeze before definition' 1 '' 'cannot freeze undefined' \
  --freeze answer --var answer u32:1 "$TMP_DIR/answer.confetti"
run_case 'cannot modify array after --freeze' 1 '' 'is frozen' \
  --arr-new numbers u32 2 --freeze numbers --arr-set numbers 0 1 \
  "$TMP_DIR/numbers.confetti"

# Prefixed integer values use the same casing and range rules as source.
printf '%s\n' 'descend MASK' > "$TMP_DIR/prefixed-definition.confetti"
run_case 'prefixed parse-time definition' 0 $'SYM_VARIABLE(TYPE_U32(255))\n' '' \
  -p -DMASK=u32:0xFF "$TMP_DIR/prefixed-definition.confetti"
run_case 'reject lowercase hexadecimal digit in definition' 1 '' 'invalid parse-time value' \
  -DMASK=u32:0xff "$TMP_DIR/prefixed-definition.confetti"
run_case 'prefixed runtime scalar' 0 $'SYM_VARIABLE(TYPE_I32(-255))\n' '' \
  -p --var answer i32:-0xFF "$TMP_DIR/answer.confetti"
run_case 'prefixed runtime array elements' 0 $'SYM_ARRAY(ARRAY(TYPE_U32, [255, 15, 63]))\n' '' \
  -p --arr numbers u32 3 0xFF 0b1111 0o77 "$TMP_DIR/numbers.confetti"
run_case 'reject uppercase integer prefix' 1 '' 'invalid or out-of-range numeric value' \
  --var answer u32:0XFF "$TMP_DIR/answer.confetti"
printf '%s\n' 'descend {bit-cast 3 0x7F812345}' > "$TMP_DIR/bitcast.confetti"
run_case 'debug renderer preserves exact NaN bits' 0 \
  $'# Recreating exact f32 bits.\ndescend {bit-cast 3 0x7F812345}\n' '' \
  --debug-expressions "$TMP_DIR/bitcast.confetti"

printf '\nTesting parse-time AST macros with CLI definitions…\n'
cat > "$TMP_DIR/macro-flags.confetti" <<'CONFETTI'
when-defined "ALTERNATIVE" {macro "choice" args {id 123}}
when-not-defined "ALTERNATIVE" {macro "choice" args {id 321}}
expand-macro "choice"
CONFETTI
run_case 'parse-time flags select macro definitions' 0 \
  $'SYM_VARIABLE(TYPE_U32(123))\n' '' \
  -p -DALTERNATIVE "$TMP_DIR/macro-flags.confetti"
run_case 'absent flags select the other macro definition' 0 \
  $'SYM_VARIABLE(TYPE_U32(321))\n' '' \
  -p "$TMP_DIR/macro-flags.confetti"
cat > "$TMP_DIR/macro-runtime-failure.confetti" <<'CONFETTI'
macro "bad" args {assert false}
expand-macro "bad"
CONFETTI
run_case 'macro expansion preserves runtime error locations' 1 '' \
  'Expanded from' "$TMP_DIR/macro-runtime-failure.confetti"

# Debug rendering skips runtime execution and host instruction validation.
cat > "$TMP_DIR/debug.confetti" <<'SOURCE'
instruction "symbols-capacity" 0
println "never"
exit 7
SOURCE
run_case 'debug expressions skips evaluation' 0 \
  $'instruction "symbols-capacity" 0\n\nprintln "never"\nexit 7\n' '' \
  --debug-expressions -p "$TMP_DIR/debug.confetti"
run_case 'explicit native expression renderer' 0 \
  $'instruction "symbols-capacity" 0\n\nprintln "never"\nexit 7\n' '' \
  --debug-expressions --debug-expressions-renderer lispico-confetti "$TMP_DIR/debug.confetti"
run_case 'renderer selection requires debug mode' 1 '' 'requires --debug-expressions' \
  --debug-expressions-renderer=lispico "$TMP_DIR/debug.confetti"
run_case 'unknown renderer rejected' 1 '' 'unknown expression renderer' \
  --debug-expressions --debug-expressions-renderer=unknown "$TMP_DIR/debug.confetti"
run_case 'missing renderer rejected' 1 '' 'requires a name' \
  --debug-expressions --debug-expressions-renderer
run_case 'explicit Lispico renderer' 0 \
  $'(instruction "symbols-capacity" 0)\n\n(println "never")\n(exit 7)\n' '' \
  --debug-expressions --debug-expressions-renderer=lispico "$TMP_DIR/debug.confetti"

# Macro output crosses both former fixed desktop capacities, despite the
# small input. Exercise default growth, separate hard limits and fixed mode.
cat > "$TMP_DIR/storage-growth.confetti" <<'SOURCE'
macro "outer" args {define "i" 0;
  macro-repeat 800 seq {do {descend {str "entry-" {show i}}; 20 + 22};
    define "i" {descend {i + 1}}}}
expand-macro "outer"
42
SOURCE
storage_program="$TMP_DIR/storage-growth.confetti"
run_case 'default parser storage grows' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p "$storage_program"
run_case 'parser storage grows without source mapping' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --no-source-map -p "$storage_program"
run_case 'custom initial and maximum parser capacities' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --expression-initial-capacity=2 --expression-max-capacity 10000 \
  --expression-allocation-initial-capacity 1 --expression-allocation-max-capacity=1200 \
  -p "$storage_program"
run_case 'expression maximum is a hard limit' 1 '' 'Expression capacity exceeded' \
  --expression-initial-capacity=2 --expression-max-capacity=4096 "$storage_program"
run_case 'allocation maximum is a hard limit' 1 '' 'Unable to allocate expression text' \
  --expression-allocation-initial-capacity=1 --expression-allocation-max-capacity=512 \
  "$storage_program"
run_case 'fixed parser storage rejects growth' 1 '' 'Expression capacity exceeded' \
  --fixed-expression-storage --expression-allocation-initial-capacity=1200 "$storage_program"
run_case 'fixed allocation storage rejects growth' 1 '' 'Unable to allocate expression text' \
  --fixed-expression-storage --expression-initial-capacity=10000 "$storage_program"
run_case 'larger fixed tables fit program' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --fixed-expression-storage --expression-initial-capacity=10000 \
  --expression-allocation-initial-capacity=1200 --expression-max-capacity=1 \
  --expression-allocation-max-capacity=1 -p "$storage_program"
run_case 'invalid storage capacities rejected before parsing' 1 '' \
  'expression initial capacity exceeds maximum capacity' --expression-max-capacity=1 \
  "$storage_program"

# A non-power-of-two maximum must be usable in full. An unbounded macro loop
# that emits expressions must fail at that limit rather than run indefinitely.
# Test both mapped and unmapped parsing, starting from a single expression slot.
printf '%s\n' 'macro-repeat 17 {42}' > "$TMP_DIR/storage-exact.confetti"
printf '%s\n' 'macro-while true {42}' > "$TMP_DIR/storage-runaway.confetti"
run_case 'parser growth reaches exact maximum' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --expression-initial-capacity=1 --expression-max-capacity=17 \
  -p "$TMP_DIR/storage-exact.confetti"
run_case 'parser growth reaches exact maximum without mapping' 0 \
  $'SYM_VARIABLE(TYPE_U32(42))\n' '' --no-source-map \
  --expression-initial-capacity=1 --expression-max-capacity=17 \
  -p "$TMP_DIR/storage-exact.confetti"
run_case 'expression maximum stops runaway macro expansion' 1 '' 'Expression capacity exceeded' \
  --expression-initial-capacity=1 --expression-max-capacity=17 "$TMP_DIR/storage-runaway.confetti"
run_case 'expression maximum stops runaway macro expansion without mapping' 1 '' \
  'Expression capacity exceeded' --no-source-map \
  --expression-initial-capacity=1 --expression-max-capacity=17 "$TMP_DIR/storage-runaway.confetti"

# Storage usage is opt-in and must never affect program stdout or exit status.
printf '%s\n' 'println "hello"' > "$TMP_DIR/storage-usage.confetti"
printf '%s\n' 'instruction "print-storage-usage"' '42' \
  > "$TMP_DIR/storage-usage-instruction.confetti"
printf '%s\n' 'instruction "print-storage-usage" 1' '42' > "$TMP_DIR/storage-usage-invalid.confetti"
printf '%s\n' 'instruction "print-storage-usage"' 'instruction "print-storage-usage"' \
  > "$TMP_DIR/storage-usage-duplicate.confetti"
printf '%s\n' 'instruction "print-storage-usage"' 'exit 7' > "$TMP_DIR/storage-usage-exit.confetti"
printf '%s\n' 'assert false' > "$TMP_DIR/storage-usage-fail.confetti"
printf '%s\n' 'instruction "print-storage-usage"' > "$TMP_DIR/storage-usage-included.confetti"
printf '%s\n' 'include "storage-usage-included.confetti"' '42' \
  > "$TMP_DIR/storage-usage-include.confetti"
printf '%s\n' 'when-defined "USAGE" {instruction "print-storage-usage"}' '42' \
  > "$TMP_DIR/storage-usage-conditional.confetti"
printf '%s\n' 'instruction "symbols-capacity" 1024' '42' > "$TMP_DIR/storage-usage-symbols.confetti"

run_case 'storage usage disabled by default' 0 $'hello\n' '' \
  "$TMP_DIR/storage-usage.confetti"
run_case 'storage usage CLI prints to stderr' 0 $'hello\n' 'Total storage:' \
  --print-storage-usage "$TMP_DIR/storage-usage.confetti"
run_case 'storage usage instruction' 0 '' 'Total storage:' \
  "$TMP_DIR/storage-usage-instruction.confetti"
run_case 'storage usage instruction overridden' 0 '' '' \
  --no-print-storage-usage "$TMP_DIR/storage-usage-instruction.confetti"
run_case 'last storage usage option wins (disable)' 0 '' '' \
  --print-storage-usage --no-print-storage-usage "$TMP_DIR/storage-usage-instruction.confetti"
run_case 'last storage usage option wins (enable)' 0 '' 'Total storage:' \
  --no-print-storage-usage --print-storage-usage "$TMP_DIR/stdin.confetti"
run_case 'storage usage preserves exit status' 7 '' 'Total storage:' \
  "$TMP_DIR/storage-usage-exit.confetti"
run_case 'storage usage after evaluation failure' 1 '' 'Total storage:' \
  --print-storage-usage "$TMP_DIR/storage-usage-fail.confetti"
run_case 'storage usage instruction from include' 0 '' \
  'Included source buffers and paths: 1 entries; allocated ' \
  "$TMP_DIR/storage-usage-include.confetti"
run_case 'excluded storage usage instruction' 0 '' '' \
  "$TMP_DIR/storage-usage-conditional.confetti"
run_case 'selected storage usage instruction' 0 '' 'Total storage:' \
  -DUSAGE "$TMP_DIR/storage-usage-conditional.confetti"
run_case 'reject storage usage instruction argument' 1 '' 'expected no arguments' \
  "$TMP_DIR/storage-usage-invalid.confetti"
run_case 'reject duplicate storage usage instructions' 1 '' 'declared more than once' \
  "$TMP_DIR/storage-usage-duplicate.confetti"
run_case 'storage usage without mapping' 0 '' 'Expression source locations: 0 / 0 entries' \
  --no-source-map --print-storage-usage "$TMP_DIR/stdin.confetti"
run_case 'storage usage reports grown capacity' 0 '' 'Expressions: 17 / 17 entries' \
  --print-storage-usage --expression-initial-capacity=1 --expression-max-capacity=17 \
  "$TMP_DIR/storage-exact.confetti"
run_case 'storage usage reports symbol table' 0 '' ' / 1024 entries; used ' \
  --print-storage-usage "$TMP_DIR/storage-usage-symbols.confetti"
run_case 'storage usage during expression rendering' 0 \
  $'instruction "print-storage-usage"\n\n42\n' \
  'Total storage:' --debug-expressions "$TMP_DIR/storage-usage-instruction.confetti"
# Rendering must not report evaluator tables, even though the host reserves
# some of their backing buffers statically.
if grep -Eq '^(Runtime storage:|  Symbols:|  Runtime allocation table:|  Runtime data:)' \
  "$TMP_DIR/actual.stderr"; then
  >&2 printf '%s[FAIL]%s expression rendering reported runtime storage\n' \
    "$E_FAIL_COLOR" "$E_RESET_COLOR"
  (( failed += 1 ))
fi
run_case 'storage usage CLI during expression rendering' 0 $'123\n' 'Parser total:' \
  --debug-expressions --print-storage-usage "$TMP_DIR/stdin.confetti"
run_case 'storage usage suppressed during expression rendering' 0 \
  $'instruction "print-storage-usage"\n\n42\n' '' \
  --debug-expressions --no-print-storage-usage "$TMP_DIR/storage-usage-instruction.confetti"

# Shredding instructions change the parse-time policy without emitting runtime
# expressions. Explicit CLI options lock the policy for the whole invocation.
printf 'instruction "memory-shredding"\ninstruction "no-memory-shredding"\n42\n' \
  > "$TMP_DIR/memory-toggle.confetti"
printf 'instruction "memory-shredding" 1\n' > "$TMP_DIR/memory-invalid.confetti"
run_case 'memory shredding instructions' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  -p "$TMP_DIR/memory-toggle.confetti"
run_case 'memory shredding locked on' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --memory-shredding -p "$TMP_DIR/memory-toggle.confetti"
run_case 'memory shredding locked off' 0 $'SYM_VARIABLE(TYPE_U32(42))\n' '' \
  --memory-shredding --no-memory-shredding -p "$TMP_DIR/memory-toggle.confetti"
run_case 'reject memory shredding arguments' 1 '' 'take no arguments' \
  "$TMP_DIR/memory-invalid.confetti"

if (( failed != 0 )); then
  PASS_HL=$O_SECONDARY_COLOR
  FAIL_HL=$O_FAIL_COLOR
else
  PASS_HL=$O_PASS_COLOR
  FAIL_HL=$O_SECONDARY_COLOR
fi

printf '\nCLI executable tests: %sPassed: %d%s, %sFailed: %d%s\n' \
  "$PASS_HL" "$passed" "$O_RESET_COLOR" \
  "$FAIL_HL" "$failed" "$O_RESET_COLOR"

# Final exit code
(( passed > 0 && failed == 0 ))
