#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/evaluate.h"

static EvalOutcome run_program(
  Interpreter *interpreter,
  const char *source,
  EvalOutcomeKind expected_kind,
  const char *diagnostic
) {
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
  EvalOutcome outcome = evaluate(interpreter, NULL, NULL);
  if (outcome.kind != expected_kind)
    fprintf(stderr, "Unexpected outcome for %s: %s\n", source, outcome.as.fail_msg);
  assert(outcome.kind == expected_kind);
  if (diagnostic != NULL) {
    assert(strstr(outcome.as.fail_msg, diagnostic) != NULL);
    assert(outcome.failure_expression_index != EXPR_NONE);
  }

  // Inspect the evaluator before cleanup can hide stale frames or counters.
  assert(interpreter->gc_roots == NULL);
  assert(interpreter->context_frame == NULL);
  assert(interpreter->function_call == NULL);
  assert(interpreter->loop_frame == NULL);
  assert(interpreter->local_scope == NULL);
  assert(interpreter->active_local_scope == NULL);
  assert(interpreter->current_sequence_depth == 0);
  assert(interpreter->pending_leave_count == 0);
  assert(interpreter->deferred_expression_count == 0);
  assert(interpreter->executing_deferred_depth == 0);
  assert(interpreter->pending_jump_index == EXPR_NONE);
  assert(interpreter->resume_target_index == EXPR_NONE);
  for (uint32_t i = 0; i < interpreter->storage.symbol_capacity; ++i) {
    const Symbol *symbol = &interpreter->storage.symbols[i];
    if (strncmp(symbol->name, "_LOCAL_", sizeof("_LOCAL_") - 1) != 0) continue;
    assert(symbol->kind == SYM_VARIABLE);
    assert(symbol->as.variable.type == TYPE_VOID);
    assert(symbol->local_scope_owner == NULL);
    assert(symbol->next_local == NULL);
    assert(!symbol->frozen);
  }
  return outcome;
}

static void check_number(Datum result, uint32_t expected) {
  assert(result.kind == SYM_VARIABLE);
  assert(result.as.value.type == TYPE_U32);
  assert(result.as.value.as.u32 == expected);
}

static void check_trace(Interpreter *interpreter, const char *expected) {
  const Symbol *trace = symbol_lookup(interpreter, "trace");
  assert(trace != NULL && trace->kind == SYM_VARIABLE);
  assert(trace->as.variable.type == TYPE_STRING);
  String text = trace->as.variable.as.string;
  assert(text.length == strlen(expected));
  assert(memcmp(text.data, expected, text.length) == 0);
}

int main(void) {
  static Expression expressions[4096] = {0};
  static ExpressionAllocation expression_allocations[1024] = {0};
  static Symbol symbols[1024] = {0};
  static EvalRuntimeAllocation allocations[1024] = {0};
  static uint32_t deferred_indices[256] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 4096,
    .expression_allocations = expression_allocations,
    .expression_allocation_capacity = 1024,
    .symbols = symbols,
    .symbol_capacity = 1024,
    .runtime_allocations = allocations,
    .runtime_allocation_capacity = 1024,
    .deferred_expression_indices = deferred_indices,
    .deferred_expression_capacity = 256,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));

  EvalOutcome outcome = run_program(&interpreter,
    "var \"trace\" \"\"; "
    "fn \"inner\" do {local \"text\" {str \"inner\"}; "
    "defer {rebind \"trace\" {str trace text}}; "
    "defer {rebind \"trace\" {str trace \"B\"}}; "
    "return 17}; "
    "fn \"outer\" do {local \"text\" \"outer\"; "
    "defer {rebind \"trace\" {str trace text}}; "
    "local \"result\" {inner}; "
    "assert {== text \"outer\"}; "
    "rebind \"trace\" {str trace \"C\"}; "
    "return {+ result 1}}; "
    "outer", EVAL_OK, NULL);
  check_number(outcome.result, 18);
  check_trace(&interpreter, "BinnerCouter");

  outcome = run_program(&interpreter,
    "var \"trace\" \"\"; "
    "do {defer {rebind \"trace\" {str trace \"D\"}}; "
    "repeat 3 then {do {local \"outer\" \"C\"; "
    "defer {rebind \"trace\" {str trace outer}}; "
    "repeat 3 then {do {local \"inner\" \"A\"; "
    "defer {rebind \"trace\" {str trace inner}}; "
    "defer {rebind \"trace\" {str trace \"B\"}}; "
    "break 2; "
    "fail \"unreached inner\"}}; "
    "fail \"unreached outer\"}}; "
    "id 42}", EVAL_OK, NULL);
  check_number(outcome.result, 42);
  check_trace(&interpreter, "BACD");

  outcome = run_program(&interpreter,
    "var \"trace\" \"\"; "
    "do {defer {rebind \"trace\" {str trace \"D\"}}; "
    "do {defer {rebind \"trace\" {str trace \"C\"}}; "
    "do {defer {rebind \"trace\" {str trace \"A\"}}; "
    "defer {rebind \"trace\" {str trace \"B\"}}; "
    "leave 3 73; "
    "fail \"unreached\"}; "
    "fail \"unreached\"}; "
    "fail \"unreached\"}",
    EVAL_OK, NULL);
  check_number(outcome.result, 73);
  check_trace(&interpreter, "BACD");

  // An intra-scope jump keeps its locals and defers; a jump out of it runs
  // those defers before resuming the outer sequence.
  outcome = run_program(&interpreter,
    "var \"trace\" \"\"; "
    "var \"count\" 0; "
    "do {defer {rebind \"trace\" {str trace \"Z\"}}; "
    "label \"finish\"; "
    "if {< count 3} then {do {local \"text\" {str \"A\"}; "
    "defer {rebind \"trace\" {str trace text}}; "
    "label \"again\"; "
    "set \"count\" {+ count 1}; "
    "assert {== trace \"\"}; "
    "if {< count 3} then {goto again}; "
    "goto finish; "
    "fail \"unreached\"}}; "
    "assert {== trace \"A\"}; "
    "id count}",
    EVAL_OK, NULL);
  check_number(outcome.result, 3);
  check_trace(&interpreter, "AZ");

  const char *deferred_failures =
    "var \"trace\" \"\"; do {local \"text\" \"D\"; "
    "defer {rebind \"trace\" {str trace text}}; "
    "do {local \"text\" \"A\"; defer {rebind \"trace\" {str trace text}}; "
    "defer do {rebind \"trace\" {str trace \"B\"}; fail \"second failure\"}; "
    "defer do {rebind \"trace\" {str trace \"C\"}; fail \"first failure\"}; ";
  char source[4096] = {'\0'};
  snprintf(source, sizeof(source), "%s id 42}}", deferred_failures);
  run_program(&interpreter, source, EVAL_FAIL, "first failure");
  check_trace(&interpreter, "CBAD");
  snprintf(source, sizeof(source), "%s fail \"body failure\"}}", deferred_failures);
  run_program(&interpreter, source, EVAL_FAIL, "body failure");
  check_trace(&interpreter, "CBAD");

  outcome = run_program(&interpreter,
    "var \"trace\" \"\"; "
    "fn \"inner\" {with-context {str \"inner\"} then {do {defer {do {gc; "
    "rebind \"trace\" {str trace {get-context}}; "
    "gc}}; "
    "return {str {get-context; "
    "id \"!\"}}}}}; "
    "with-context {str \"outer\"} then {do {defer {do {gc; "
    "rebind \"trace\" {str trace {get-context}}; "
    "gc}}; "
    "local \"result\" {inner}; "
    "gc; "
    "assert {== {get-context; "
    "id \"outer\"}}; "
    "id result}}",
    EVAL_OK, NULL);
  assert(outcome.result.kind == SYM_VARIABLE);
  assert(outcome.result.as.value.type == TYPE_STRING);
  String result = outcome.result.as.value.as.string;
  assert(result.length == 6 && memcmp(result.data, "inner!", 6) == 0);
  check_trace(&interpreter, "innerouter");

  // The evaluator implements conditionals directly rather than registering
  // them as native functions. Invalid conditions and arity are separate
  // from branch evaluation failures.
  // Confetti rejects missing branches/conditions at translation time.
  const char *invalid_if[] = {"if", "if true", "if {id true}", "if {id 1; id 2} then {id 3}"};
  for (size_t i = 0; i < sizeof(invalid_if) / sizeof(*invalid_if); ++i) {
    char error[ERR_MSG_SIZE] = {0};
    assert(!parse_confetti_source(&interpreter, invalid_if[i], strlen(invalid_if[i]), &error));
    assert(error[0] != '\0');
    assert(interpreter.expression_count == 0 && interpreter.expression_allocation_count == 0);
  }
  const char *invalid_condition[] = {
    "if \"text\" then {id 1}", "if {arr 1} then {id 1}", "if empty then {id 1}",
  };
  for (size_t i = 0; i < sizeof(invalid_condition) / sizeof(*invalid_condition); ++i)
    run_program(&interpreter, invalid_condition[i], EVAL_FAIL,
      "(if) condition must be a numeric value");
  outcome = run_program(&interpreter,
    "assert {== {type-of {if false then {fail \"unreached\"}}; "
    "id void}}; "
    "if -1 then {id 42} else {fail \"unreached\"}", EVAL_OK, NULL);
  check_number(outcome.result, 42);
  outcome = run_program(&interpreter, "do {}", EVAL_OK, NULL);
  assert(outcome.result.kind == SYM_EMPTY);
  run_program(&interpreter, "do {do {fail \"nested failure\"}}", EVAL_FAIL, "nested failure");

  // The evaluator accepts the last argument slot and rejects the next one.
  for (uint32_t count = EVAL_ARG_CAPACITY; count <= EVAL_ARG_CAPACITY + 1; ++count) {
    size_t used = (size_t)snprintf(source, sizeof(source), "+");
    for (uint32_t i = 0; i < count; ++i) {
      assert(used + 3 < sizeof(source));
      memcpy(source + used, " 1", 2);
      used += 2;
    }
    source[used] = '\0';
    if (count == EVAL_ARG_CAPACITY) {
      outcome = run_program(&interpreter, source, EVAL_OK, NULL);
      check_number(outcome.result, count);
    } else {
      run_program(&interpreter, source, EVAL_FAIL, "Too many function arguments");
    }
  }

  // One initial invocation plus n recursive calls reaches exactly n + 1.
  for (uint32_t depth = EVAL_FUNCTION_CALL_DEPTH_LIMIT;
       depth <= EVAL_FUNCTION_CALL_DEPTH_LIMIT + 1; ++depth) {
    snprintf(source, sizeof(source),
      "fn \"recurse\" args \"n\" {if {== n 0} then {call-depth} else {recurse {- n 1}}}; recurse %u", depth - 1);
    if (depth == EVAL_FUNCTION_CALL_DEPTH_LIMIT) {
      outcome = run_program(&interpreter, source, EVAL_OK, NULL);
      check_number(outcome.result, depth);
    } else {
      run_program(&interpreter, source, EVAL_FAIL, "maximum function call depth exceeded");
    }
  }

  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);
  puts("Control-flow interaction tests passed");
  return 0;
}
