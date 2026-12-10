#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"

#define CAPACITY 32u
#define ALLOCATION_CAPACITY 16u

static void check_zero(const void *data, size_t size) {
  const unsigned char *bytes = data;
  for (size_t i = 0; i < size; ++i) assert(bytes[i] == 0);
}

static void check_growth_calculation(void) {
  uint32_t capacity = 0;
  assert(calculate_storage_growth_capacity(4, 13, 4, sizeof(Expression), &capacity));
  assert(capacity == 4);
  assert(calculate_storage_growth_capacity(4, 13, 5, sizeof(Expression), &capacity));
  assert(capacity == 8);
  assert(calculate_storage_growth_capacity(4, 13, 12, sizeof(Expression), &capacity));
  assert(capacity == 13);
  assert(calculate_storage_growth_capacity(1, UINT32_MAX, UINT32_MAX, 1, &capacity));
  assert(capacity == UINT32_MAX);
  assert(!calculate_storage_growth_capacity(4, 13, 14, sizeof(Expression), &capacity));
  assert(!calculate_storage_growth_capacity(4, 3, 4, sizeof(Expression), &capacity));
  assert(!calculate_storage_growth_capacity(0, 13, 1, sizeof(Expression), &capacity));
  assert(!calculate_storage_growth_capacity(1, 2, 2, SIZE_MAX, &capacity));
  assert(!calculate_storage_growth_capacity(1, 2, 2, 0, &capacity));
  assert(!calculate_storage_growth_capacity(1, 2, 2, 1, NULL));
  assert(capacity == UINT32_MAX);
}

static void check_ownership(bool own_expressions, bool own_allocations, bool mapped) {
  Expression expressions[CAPACITY];
  ExpressionSourceLocation locations[CAPACITY];
  ExpressionAllocation allocations[ALLOCATION_CAPACITY];
  EvalRuntimeAllocation runtime[4];
  uint32_t deferred[4];
  Symbol symbols[256];
  Interpreter interpreter = {0};
  InterpreterStorage storage = {
    .expressions = own_expressions ? NULL : expressions,
    .expression_capacity = CAPACITY,
    .expression_source_locations = mapped && !own_expressions ? locations : NULL,
    .expression_source_location_capacity = mapped ? CAPACITY : 0,
    .expression_allocations = own_allocations ? NULL : allocations,
    .expression_allocation_capacity = ALLOCATION_CAPACITY,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 4,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 4,
  };
  InterpreterStorageGrowth growth = {
    .expressions_owned = own_expressions,
    .expression_max_capacity = own_expressions ? 100 : 0,
    .expression_allocations_owned = own_allocations,
    .expression_allocation_max_capacity = own_allocations ? 50 : 0,
  };

  // Poison borrowed buffers to verify configuration and cleanup initialize all
  // entries, not just the portion used by the parsed program.
  memset(expressions, 0xA5, sizeof(expressions));
  memset(locations, 0xA5, sizeof(locations));
  memset(allocations, 0xA5, sizeof(allocations));
  memset(runtime, 0xA5, sizeof(runtime));
  memset(deferred, 0xA5, sizeof(deferred));
  memset(symbols, 0xA5, sizeof(symbols));
  assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  assert(interpreter.storage_growth.expressions_owned == own_expressions);
  assert(interpreter.storage_growth.expression_allocations_owned == own_allocations);
  assert(interpreter.storage_growth.expression_max_capacity == growth.expression_max_capacity);
  assert(
    interpreter.storage_growth.expression_allocation_max_capacity ==
    growth.expression_allocation_max_capacity
  );
  assert(interpreter.storage.expression_capacity == CAPACITY);
  assert(interpreter.storage.expression_allocation_capacity == ALLOCATION_CAPACITY);
  assert(interpreter.storage.expressions != NULL);
  assert((interpreter.storage.expressions == expressions) != own_expressions);
  assert(interpreter.storage.expression_allocations != NULL);
  assert((interpreter.storage.expression_allocations == allocations) != own_allocations);
  assert((interpreter.storage.expression_source_locations != NULL) == mapped);
  if (mapped) {
    assert((interpreter.storage.expression_source_locations == locations) != own_expressions);
    check_zero(interpreter.storage.expression_source_locations, sizeof(locations));
  }
  check_zero(interpreter.storage.expressions, sizeof(expressions));
  check_zero(interpreter.storage.expression_allocations, sizeof(allocations));
  assert(interpreter.storage.symbols == NULL);

  // Parse without symbols, attach them later, then evaluate a dynamic string.
  const char *source = "str \"secret\" \"!\"";
  char error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(&interpreter, source, strlen(source), &error));
  const ExpressionSourceLocation *location = get_expression_source_location(&interpreter, 0);
  assert((location != NULL) == mapped);
  if (mapped) assert(location->line == 1 && location->column == 1);
  assert(configure_interpreter_symbol_storage(&interpreter, symbols, 256));
  EvalOutcome outcome = evaluate(&interpreter, NULL, NULL);
  assert(outcome.kind == EVAL_OK && outcome.result.kind == SYM_VARIABLE);
  assert(outcome.result.as.value.type == TYPE_STRING);
  assert(interpreter.runtime_allocation_count == 1);
  assert(interpreter.expression_allocation_count != 0);

  // Ordinary cleanup must keep the actual backing pointers and capacities.
  InterpreterStorage before = interpreter.storage;
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);
  assert(interpreter.storage.expressions == before.expressions);
  assert(interpreter.storage.expression_source_locations == before.expression_source_locations);
  assert(interpreter.storage.expression_allocations == before.expression_allocations);
  assert(interpreter.storage.expression_capacity == CAPACITY);
  assert(interpreter.storage.expression_allocation_capacity == ALLOCATION_CAPACITY);
  check_zero(interpreter.storage.expressions, sizeof(expressions));
  check_zero(interpreter.storage.expression_allocations, sizeof(allocations));
  if (mapped) check_zero(interpreter.storage.expression_source_locations, sizeof(locations));

  // Owned tables grow; borrowed tables stop at the initial capacity. Check
  // the exact non-power-of-two maximum as well as a failed parse and reuse.
  // Each literal occupies two source bytes (digit and newline), plus one
  // final NUL byte. Include one expression beyond the owned maximum.
  const uint32_t maximum = 100;
  char oversized[(100u + 1u) * 2u + 1u];
  for (size_t i = 0; i < sizeof(oversized) - 1u; i += 2) {
    oversized[i] = '1';
    oversized[i + 1u] = '\n';
  }
  oversized[sizeof(oversized) - 1u] = '\0';
  size_t initial_overflow = (CAPACITY + 1u) * 2u;
  oversized[initial_overflow] = '\0';
  assert(
    parse_confetti_source(&interpreter, oversized, initial_overflow, &error) == own_expressions
  );
  assert(interpreter.storage.expression_capacity == (own_expressions ? 64 : CAPACITY));
  oversized[initial_overflow] = '1';
  if (own_expressions) {
    size_t maximum_length = (size_t)maximum * 2u;
    oversized[maximum_length] = '\0';
    assert(parse_confetti_source(&interpreter, oversized, maximum_length, &error));
    assert(interpreter.expression_count == maximum);
    assert(interpreter.storage.expression_capacity == maximum);
    if (mapped) assert(interpreter.storage.expression_source_location_capacity == maximum);
    oversized[maximum_length] = '1';
  }
  assert(!parse_confetti_source(&interpreter, oversized, strlen(oversized), &error));
  assert(interpreter.expression_count == 0);
  assert(interpreter.expression_allocation_count == 0);
  assert(parse_confetti_source(&interpreter, source, strlen(source), &error));
  outcome = evaluate(&interpreter, NULL, NULL);
  assert(outcome.kind == EVAL_OK);

  // Final destruction also releases still-live payloads. The host can inspect
  // its borrowed buffers afterwards, and can configure the interpreter again.
  destroy_interpreter_storage(&interpreter);
  assert(!interpreter.configured);
  assert(interpreter.storage.expressions == NULL);
  assert(interpreter.storage.expression_allocations == NULL);
  assert(interpreter.storage.expression_source_locations == NULL);
  assert(interpreter.storage.symbols == NULL);
  if (!own_expressions) check_zero(expressions, sizeof(expressions));
  if (mapped && !own_expressions) check_zero(locations, sizeof(locations));
  if (!own_allocations) check_zero(allocations, sizeof(allocations));
  check_zero(runtime, sizeof(runtime));
  check_zero(deferred, sizeof(deferred));
  check_zero(symbols, sizeof(symbols));
  destroy_interpreter_storage(&interpreter);
  assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  destroy_interpreter_storage(&interpreter);
}

static void check_invalid_configuration(void) {
  Expression expressions[CAPACITY];
  ExpressionSourceLocation locations[CAPACITY];
  ExpressionAllocation allocations[ALLOCATION_CAPACITY];
  EvalRuntimeAllocation runtime[1];
  uint32_t deferred[1];
  Interpreter interpreter = {0};
  InterpreterStorage storage = {
    .expression_capacity = CAPACITY,
    .expression_source_location_capacity = CAPACITY,
    .expression_allocation_capacity = ALLOCATION_CAPACITY,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 1,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 1,
  };
  InterpreterStorageGrowth growth = {
    .expressions_owned = true,
    .expression_max_capacity = 100,
    .expression_allocations_owned = true,
    .expression_allocation_max_capacity = 50,
  };
  assert(!configure_interpreter_storage(&interpreter, &storage));
  storage.expressions = expressions;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  storage.expressions = NULL;
  storage.expression_source_locations = locations;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  storage.expression_source_locations = NULL;
  storage.expression_allocations = allocations;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  storage.expression_allocations = NULL;
  storage.expression_source_location_capacity = CAPACITY - 1u;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  storage.expression_source_location_capacity = CAPACITY;
  growth.expression_max_capacity = CAPACITY - 1u;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  growth.expression_max_capacity = CAPACITY;
  growth.expression_allocation_max_capacity = 0;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  growth.expression_allocation_max_capacity = ALLOCATION_CAPACITY;
  storage.expression_capacity = 0;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  storage.expression_capacity = CAPACITY;
  growth.expressions_owned = false;
  storage.expressions = expressions;
  storage.expression_source_locations = locations;
  assert(!configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  growth.expressions_owned = true;
  storage.expressions = NULL;
  storage.expression_source_locations = NULL;
  assert(!interpreter.configured);
  assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  destroy_interpreter_storage(&interpreter);
}

int main(void) {
  destroy_interpreter_storage(NULL);
  check_growth_calculation();
  check_invalid_configuration();
  for (unsigned int mode = 0; mode < 8; ++mode)
    check_ownership((mode & 1u) != 0, (mode & 2u) != 0, (mode & 4u) != 0);
  puts("Storage ownership tests passed");
  return 0;
}
