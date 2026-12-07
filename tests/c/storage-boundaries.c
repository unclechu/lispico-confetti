#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/stdlib-gc.h"

#define SMALL_CAPACITY 8u

// These names all hash to the final slot of an eight-entry FNV-1a table.
// This also exercises probing across the end of the table.
static void check_symbols(Interpreter *interpreter) {
  const char *names[] = { "h", "p", "x", "H", "P", "X", "0", "8" };
  Symbol *entries[SMALL_CAPACITY] = {0};
  char long_name[SYMBOL_NAME_SIZE + 1];
  memset(long_name, 'a', sizeof(long_name) - 1);
  long_name[sizeof(long_name) - 1] = '\0';

  assert(symbol_define(interpreter, long_name, SYM_VARIABLE) == NULL);
  assert(interpreter->symbol_define_error == INCORRECT_INPUT);
  assert(symbol_define(interpreter, "", SYM_VARIABLE) == NULL);
  assert(interpreter->symbol_define_error == INCORRECT_INPUT);
  assert(symbol_define(interpreter, "empty", SYM_VARIABLE) == NULL);
  assert(interpreter->symbol_define_error == INCORRECT_INPUT);
  assert(symbol_define(interpreter, "valid", SYM_EMPTY) == NULL);
  assert(interpreter->symbol_define_error == INCORRECT_INPUT);
  assert(interpreter->symbol_count == 0);

  long_name[SYMBOL_NAME_SIZE - 1] = '\0';
  assert(symbol_define(interpreter, long_name, SYM_VARIABLE) != NULL);
  assert(symbol_lookup(interpreter, long_name) != NULL);
  clean_symbols(interpreter);

  for (uint32_t i = 0; i < SMALL_CAPACITY; ++i) {
    entries[i] = symbol_define(interpreter, names[i], SYM_VARIABLE);
    assert(entries[i] == &interpreter->storage.symbols[(7u + i) % SMALL_CAPACITY]);
    entries[i]->as.variable = (Value) { .type = TYPE_U32, .as.u32 = i + 100u };
    assert(interpreter->symbol_count == i + 1u);
    assert(symbol_define(interpreter, names[i], SYM_ARRAY) == NULL);
    assert(interpreter->symbol_define_error == ALREADY_DEFINED);
    assert(interpreter->symbol_count == i + 1u);
  }
  assert(symbol_define(interpreter, "overflow", SYM_VARIABLE) == NULL);
  assert(interpreter->symbol_define_error == TABLE_IS_FULL);
  assert(symbol_lookup(interpreter, "overflow") == NULL);
  assert(interpreter->symbol_count == SMALL_CAPACITY);
  for (uint32_t i = 0; i < SMALL_CAPACITY; ++i) {
    const Symbol *symbol = symbol_lookup(interpreter, names[i]);
    assert(symbol == entries[i] && symbol->kind == SYM_VARIABLE);
    assert(symbol->as.variable.type == TYPE_U32);
    assert(symbol->as.variable.as.u32 == i + 100u);
  }
  clean_symbols(interpreter);
  assert(interpreter->symbol_count == 0);
  for (uint32_t i = 0; i < SMALL_CAPACITY; ++i) {
    assert(symbol_lookup(interpreter, names[i]) == NULL);
    assert(symbol_define(interpreter, names[i], SYM_VARIABLE) != NULL);
  }
  assert(interpreter->symbol_count == SMALL_CAPACITY);
  clean_symbols(interpreter);
}

static void check_runtime_allocations(Interpreter *interpreter) {
  // Mix owned allocations, a zero-sized request and an adopted allocation.
  for (uint32_t i = 0; i < SMALL_CAPACITY - 1; ++i) {
    size_t size = i == 0 ? 0 : i + 1;
    unsigned char *data = allocate_runtime_data(interpreter, size);
    assert(data != NULL);
    const EvalRuntimeAllocation *entry = &interpreter->storage.runtime_allocations[i];
    assert(entry->data == data && entry->size == (size == 0 ? 1 : size));
    assert(!entry->marked);
    memset(data, (int)i + 1, entry->size);
  }
  char *adopted = malloc(4);
  char *rejected = malloc(4);
  assert(adopted != NULL && rejected != NULL);
  memcpy(adopted, "abc", 4);
  memcpy(rejected, "xyz", 4);
  assert(!adopt_runtime_data(interpreter, NULL, 4));
  assert(!adopt_runtime_data(interpreter, rejected, 0));
  assert(interpreter->runtime_allocation_count == SMALL_CAPACITY - 1);
  assert(adopt_runtime_data(interpreter, adopted, 4));
  assert(interpreter->runtime_allocation_count == SMALL_CAPACITY);
  assert(allocate_runtime_data(interpreter, 1) == NULL);
  assert(!adopt_runtime_data(interpreter, rejected, 4));
  assert(interpreter->runtime_allocation_count == SMALL_CAPACITY);
  assert(memcmp(rejected, "xyz", 4) == 0);
  free(rejected); // Failed adoption leaves ownership with the caller.
  for (uint32_t i = 0; i < SMALL_CAPACITY - 1; ++i) {
    const EvalRuntimeAllocation *entry = &interpreter->storage.runtime_allocations[i];
    const unsigned char *data = entry->data;
    for (size_t j = 0; j < entry->size; ++j) assert(data[j] == i + 1);
  }
  assert(memcmp(adopted, "abc", 4) == 0);

  // Keep the final slot alive while GC compacts the rest; refill the table.
  interpreter->eval_outcome.result = (Datum) {
    .kind = SYM_VARIABLE,
    .as.value = { .type = TYPE_STRING, .as.string = {
      .data = adopted, .base = adopted, .length = 3, .nul_terminated = true,
    } },
  };
  Datum collected = std_gc(interpreter, NULL, 0);
  assert(collected.kind == SYM_VARIABLE && collected.as.value.type == TYPE_U32);
  assert(collected.as.value.as.u32 == SMALL_CAPACITY - 1);
  assert(interpreter->runtime_allocation_count == 1);
  assert(interpreter->storage.runtime_allocations[0].data == adopted);
  assert(!interpreter->storage.runtime_allocations[0].marked);
  for (uint32_t i = 1; i < SMALL_CAPACITY; ++i) {
    assert(interpreter->storage.runtime_allocations[i].data == NULL);
    assert(interpreter->storage.runtime_allocations[i].size == 0);
    assert(!interpreter->storage.runtime_allocations[i].marked);
  }
  for (uint32_t i = 1; i < SMALL_CAPACITY; ++i)
    assert(allocate_runtime_data(interpreter, 1) != NULL);
  assert(allocate_runtime_data(interpreter, 1) == NULL);
  clean_evaluation(interpreter);
  assert(interpreter->runtime_allocation_count == 0);
  assert(allocate_runtime_data(interpreter, 1) != NULL);
  clean_evaluation(interpreter);
}

static EvalOutcome run(Interpreter *interpreter, const char *source) {
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
  return evaluate(interpreter, NULL, NULL);
}

int main(void) {
  static Expression expressions[128] = {0};
  static ExpressionAllocation expression_allocations[64] = {0};
  static Symbol symbols[SMALL_CAPACITY + 1] = {0};
  static EvalRuntimeAllocation allocations[SMALL_CAPACITY + 1] = {0};
  static uint32_t deferred_indices[3] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 128,
    .expression_allocations = expression_allocations,
    .expression_allocation_capacity = 64,
    .symbols = symbols,
    .symbol_capacity = SMALL_CAPACITY,
    .runtime_allocations = allocations,
    .runtime_allocation_capacity = SMALL_CAPACITY,
    .deferred_expression_indices = deferred_indices,
    .deferred_expression_capacity = 2,
  };
  // Guard elements beyond the declared capacities must never be touched.
  memset(&symbols[SMALL_CAPACITY], 0xA5, sizeof(Symbol));
  memset(&allocations[SMALL_CAPACITY], 0xA5, sizeof(EvalRuntimeAllocation));
  deferred_indices[2] = UINT32_MAX;
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));
  check_symbols(&interpreter);
  check_runtime_allocations(&interpreter);
  for (size_t i = 0; i < sizeof(Symbol); ++i)
    assert(((const unsigned char *)&symbols[SMALL_CAPACITY])[i] == 0xA5);

  // An undersized symbol table must fail cleanly during stdlib registration.
  EvalOutcome outcome = run(&interpreter, "1");
  assert(outcome.kind == EVAL_FAIL);
  assert(outcome.failure_expression_index == EXPR_NONE);
  assert(strstr(outcome.as.fail_msg, "symbols hash-table is full") != NULL);
  assert(interpreter.symbol_count == SMALL_CAPACITY);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);

  // Use a separate configuration for evaluation with small runtime and defer tables.
  Interpreter evaluator = {0};
  static Expression eval_expressions[128] = {0};
  static ExpressionAllocation eval_expression_allocations[64] = {0};
  static Symbol eval_symbols[256] = {0};
  static EvalRuntimeAllocation eval_allocations[SMALL_CAPACITY] = {0};
  static uint32_t eval_deferred_indices[3] = {0};
  eval_deferred_indices[2] = UINT32_MAX;
  storage.expressions = eval_expressions;
  storage.expression_allocations = eval_expression_allocations;
  storage.symbols = eval_symbols;
  storage.symbol_capacity = 256;
  storage.runtime_allocations = eval_allocations;
  storage.deferred_expression_indices = eval_deferred_indices;
  assert(configure_interpreter_storage(&evaluator, &storage));
  // Every nested (str) consumes one tracked allocation, even though only
  // the last result remains reachable without an explicit collection.
  char source[128];
  for (uint32_t count = SMALL_CAPACITY; count <= SMALL_CAPACITY + 1; ++count) {
    size_t length = 0;
    for (uint32_t i = 0; i < count; ++i) {
      memcpy(source + length, "str {", 5);
      length += 5;
    }
    memcpy(source + length, "\"x\"", 3);
    length += 3;
    memset(source + length, '}', count);
    source[length + count] = '\0';
    outcome = run(&evaluator, source);
    assert(evaluator.runtime_allocation_count == SMALL_CAPACITY);
    if (count == SMALL_CAPACITY) {
      assert(outcome.kind == EVAL_OK && outcome.result.kind == SYM_VARIABLE);
      assert(outcome.result.as.value.type == TYPE_STRING);
      assert(outcome.result.as.value.as.string.length == 1);
      assert(outcome.result.as.value.as.string.data[0] == 'x');
    } else {
      assert(outcome.kind == EVAL_FAIL);
      assert(outcome.failure_expression_index != EXPR_NONE);
      assert(strstr(outcome.as.fail_msg, "allocation capacity") != NULL);
    }
  }
  outcome = run(&evaluator,
    "var \"n\" 0; do {defer {set \"n\" {+ {* n 10; id 1}}}; defer {set \"n\" {+ {* n 10; id 2}}}}; id n");
  assert(outcome.kind == EVAL_OK && outcome.result.kind == SYM_VARIABLE);
  assert(outcome.result.as.value.type == TYPE_U32 && outcome.result.as.value.as.u32 == 21);
  assert(evaluator.deferred_expression_count == 0);
  outcome = run(&evaluator,
    "var \"n\" 0; "
    "do {defer {set \"n\" {+ {* n 10; "
    "id 1}}}; "
    "defer {set \"n\" {+ {* n 10; "
    "id 2}}}; "
    "defer {set \"n\" 99}}");
  assert(outcome.kind == EVAL_FAIL);
  assert(strstr(outcome.as.fail_msg, "registration capacity reached") != NULL);
  const Symbol *n = symbol_lookup(&evaluator, "n");
  assert(n != NULL && n->kind == SYM_VARIABLE && n->as.variable.type == TYPE_U32);
  assert(n->as.variable.as.u32 == 21);
  assert(evaluator.deferred_expression_count == 0);
  outcome = run(&evaluator, "do {defer 1; defer 2; id 3}");
  assert(outcome.kind == EVAL_OK && outcome.result.as.value.as.u32 == 3);
  clean_evaluation(&evaluator);
  clean_symbols(&evaluator);
  clean_expressions(&evaluator);
  for (size_t i = 0; i < sizeof(EvalRuntimeAllocation); ++i)
    assert(((const unsigned char *)&allocations[SMALL_CAPACITY])[i] == 0xA5);
  assert(deferred_indices[2] == UINT32_MAX);
  assert(eval_deferred_indices[2] == UINT32_MAX);
  puts("Storage boundary tests passed");
  return 0;
}
