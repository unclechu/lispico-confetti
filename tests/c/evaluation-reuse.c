#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"

static void check_zero(const void *data, size_t size) {
  const unsigned char *bytes = data;
  for (size_t i = 0; i < size; ++i) assert(bytes[i] == 0);
}

static void check_storage(const Interpreter *interpreter, const InterpreterStorage *storage) {
  assert(interpreter->configured);
  assert(interpreter->storage.expressions == storage->expressions);
  assert(interpreter->storage.expression_capacity == storage->expression_capacity);
  assert(interpreter->storage.expression_source_locations == storage->expression_source_locations);
  assert(interpreter->storage.expression_source_location_capacity == storage->expression_source_location_capacity);
  assert(interpreter->storage.expression_allocations == storage->expression_allocations);
  assert(interpreter->storage.expression_allocation_capacity == storage->expression_allocation_capacity);
  assert(interpreter->storage.symbols == storage->symbols);
  assert(interpreter->storage.symbol_capacity == storage->symbol_capacity);
  assert(interpreter->storage.runtime_allocations == storage->runtime_allocations);
  assert(interpreter->storage.runtime_allocation_capacity == storage->runtime_allocation_capacity);
  assert(interpreter->storage.deferred_expression_indices == storage->deferred_expression_indices);
  assert(interpreter->storage.deferred_expression_capacity == storage->deferred_expression_capacity);
}

static void check_unwound(const Interpreter *interpreter) {
  assert(interpreter->gc_roots == NULL);
  assert(interpreter->context_frame == NULL);
  assert(interpreter->local_scope == NULL);
  assert(interpreter->active_local_scope == NULL);
  assert(interpreter->function_call == NULL);
  assert(interpreter->loop_frame == NULL);
  assert(interpreter->current_sequence_depth == 0);
  assert(interpreter->pending_leave_count == 0);
  assert(interpreter->pending_jump_index == EXPR_NONE);
  assert(interpreter->pending_jump_expression_index == EXPR_NONE);
  assert(interpreter->resume_target_index == EXPR_NONE);
  assert(interpreter->current_native_call_expression_index == EXPR_NONE);
  assert(interpreter->deferred_expression_count == 0);
  assert(interpreter->executing_deferred_depth == 0);
  check_zero(interpreter->storage.deferred_expression_indices,
    interpreter->storage.deferred_expression_capacity * sizeof(uint32_t));
}

static void parse(Interpreter *interpreter, const char *source) {
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
}

static void settings(EvalSettingsInterface *interface) {
  // The host can change settings between evaluations of the very same AST.
  const uint32_t mode = *(const uint32_t *)interface->state;
  assert(interface->symbol_lookup(interface, "previous-run") == NULL);
  assert(interface->symbol_lookup(interface, "trace") == NULL);
  assert(interface->interpreter->runtime_allocation_count == 0);
  assert(interface->interpreter->eval_outcome.kind == EVAL_OK);
  assert(interface->interpreter->eval_outcome.result.kind == SYM_EMPTY);
  assert(interface->interpreter->eval_outcome.failure_expression_index == EXPR_NONE);
  if (mode == 3) {
    interface->report_failure(interface, "settings rejected run");
    return;
  }
  Symbol *symbol = interface->define_symbol(interface, "mode", SYM_VARIABLE);
  assert(symbol != NULL);
  symbol->as.variable = (Value) { .type = TYPE_U32, .as.u32 = mode };
}

static void check_number(Datum result, uint32_t expected) {
  assert(result.kind == SYM_VARIABLE && result.as.value.type == TYPE_U32);
  assert(result.as.value.as.u32 == expected);
}

static void check_trace(Interpreter *interpreter) {
  const Symbol *trace = symbol_lookup(interpreter, "trace");
  assert(trace != NULL && trace->kind == SYM_VARIABLE);
  assert(trace->as.variable.type == TYPE_STRING);
  String text = trace->as.variable.as.string;
  assert(text.length == 2 && memcmp(text.data, "AB", 2) == 0);
}

static void cleanup(Interpreter *interpreter, const InterpreterStorage *storage) {
  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
  check_unwound(interpreter);
  check_storage(interpreter, storage);
  assert(interpreter->runtime_allocation_count == 0);
  assert(interpreter->symbol_count == 0);
  assert(interpreter->expression_count == 0);
  assert(interpreter->expression_allocation_count == 0);
  assert(interpreter->eval_outcome.result.kind == SYM_EMPTY);
  check_zero(storage->runtime_allocations,
    storage->runtime_allocation_capacity * sizeof(*storage->runtime_allocations));
  check_zero(storage->symbols, storage->symbol_capacity * sizeof(*storage->symbols));
  check_zero(storage->expressions, storage->expression_capacity * sizeof(*storage->expressions));
  check_zero(storage->expression_allocations,
    storage->expression_allocation_capacity * sizeof(*storage->expression_allocations));
  check_zero(storage->expression_source_locations,
    storage->expression_source_location_capacity * sizeof(*storage->expression_source_locations));
  #if EVAL_JUMP_CACHE_ENTRY_COUNT > 0
    check_zero(interpreter->jump_cache, sizeof(interpreter->jump_cache));
    check_zero(interpreter->jump_cache_replace_way, sizeof(interpreter->jump_cache_replace_way));
  #endif
}

int main(void) {
  static Expression expressions[256] = {0};
  static ExpressionSourceLocation locations[256] = {0};
  static ExpressionAllocation expression_allocations[128] = {0};
  static Symbol symbols[512] = {0};
  static EvalRuntimeAllocation allocations[64] = {0};
  static uint32_t deferred_indices[16] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 256,
    .expression_source_locations = locations,
    .expression_source_location_capacity = 256,
    .expression_allocations = expression_allocations,
    .expression_allocation_capacity = 128,
    .symbols = symbols,
    .symbol_capacity = 512,
    .runtime_allocations = allocations,
    .runtime_allocation_capacity = 64,
    .deferred_expression_indices = deferred_indices,
    .deferred_expression_capacity = 16,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));
  cleanup(&interpreter, &storage);

  // Parse once, then repeatedly evaluate the same program without intervening
  // cleanup. The different modes exercise success, failure and explicit exit.
  parse(&interpreter,
    "var \"previous-run\" 1; "
    "var \"trace\" \"A\"; "
    "fn \"work\" do {local \"text\" {str \"B\"}; "
    "defer {rebind \"trace\" {str trace text}}; "
    "with-context 17 then {do {if {== mode 1} then {fail \"run failed\"}; "
    "if {== mode 2} then {exit 7 {get-context}}; "
    "return {get-context}}}}; "
    "work");
  const uint32_t expression_count = interpreter.expression_count;
  const uint32_t literal_count = interpreter.expression_allocation_count;
  static Expression saved_expressions[256];
  static ExpressionSourceLocation saved_locations[256];
  memcpy(saved_expressions, expressions, sizeof(expressions));
  memcpy(saved_locations, locations, sizeof(locations));
  uint32_t successful_allocations = 0;
  uint32_t successful_symbols = 0;
  const uint32_t modes[] = {0, 0, 1, 0, 2, 0, 3, 0};
  for (uint32_t repetition = 0; repetition < 8; ++repetition) {
    for (size_t i = 0; i < sizeof(modes) / sizeof(*modes); ++i) {
      uint32_t mode = modes[i];
      EvalOutcome outcome = evaluate(&interpreter, settings, &mode);
      check_unwound(&interpreter);
      check_storage(&interpreter, &storage);
      assert(interpreter.expression_count == expression_count);
      assert(interpreter.expression_allocation_count == literal_count);
      assert(memcmp(expressions, saved_expressions, sizeof(expressions)) == 0);
      assert(memcmp(locations, saved_locations, sizeof(locations)) == 0);
      if (mode == 3) {
        assert(outcome.kind == EVAL_FAIL && outcome.failure_expression_index == EXPR_NONE);
        assert(strstr(outcome.as.fail_msg, "settings rejected run") != NULL);
        assert(interpreter.runtime_allocation_count == 0);
        assert(symbol_lookup(&interpreter, "trace") == NULL);
        continue;
      }
      check_trace(&interpreter);
      if (mode == 1) {
        assert(outcome.kind == EVAL_FAIL && outcome.failure_expression_index != EXPR_NONE);
        assert(strstr(outcome.as.fail_msg, "run failed") != NULL);
      } else if (mode == 2) {
        assert(outcome.kind == EVAL_EXIT && outcome.as.exit_code == 7);
        check_number(outcome.result, 17);
      } else {
        assert(outcome.kind == EVAL_OK && outcome.failure_expression_index == EXPR_NONE);
        check_number(outcome.result, 17);
        assert(outcome.as.fail_msg[0] == '\0');
        if (successful_allocations == 0) {
          successful_allocations = interpreter.runtime_allocation_count;
          successful_symbols = interpreter.symbol_count;
          assert(successful_allocations > 0 && successful_symbols > 0);
        }
        assert(interpreter.runtime_allocation_count == successful_allocations);
        assert(interpreter.symbol_count == successful_symbols);
      }
    }
  }
  // Jump routing also must be reusable and be discarded on cleanup.
  cleanup(&interpreter, &storage);
  cleanup(&interpreter, &storage);
  parse(&interpreter,
    "var \"n\" 0; do {label \"again\"; set \"n\" {+ n 1}; if {< n 3} then {goto again}}; id n");
  for (uint32_t i = 0; i < 3; ++i) {
    EvalOutcome outcome = evaluate(&interpreter, NULL, NULL);
    assert(outcome.kind == EVAL_OK);
    check_number(outcome.result, 3);
    assert(symbol_lookup(&interpreter, "previous-run") == NULL);
    check_unwound(&interpreter);
  }
  cleanup(&interpreter, &storage);
  parse(&interpreter, "");
  EvalOutcome outcome = evaluate(&interpreter, NULL, NULL);
  assert(outcome.kind == EVAL_OK && outcome.result.kind == SYM_EMPTY);
  assert(outcome.failure_expression_index == EXPR_NONE);
  assert(symbol_lookup(&interpreter, "n") == NULL);
  cleanup(&interpreter, &storage);
  puts("Sequential evaluation and cleanup tests passed");
  return 0;
}
