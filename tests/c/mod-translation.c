#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/evaluate.h"
#include "../../lispico/src/expression.h"
#include "../../src/confetti-translate.h"

static const char *expression_name(const Interpreter *interpreter, uint32_t index) {
  const Expression *expression = &interpreter->storage.expressions[index];
  if (expression->kind != EXPR_NAME) return NULL;
  const ExpressionAllocation *name = get_expression_allocation(interpreter, expression->data);
  return name != NULL ? name->data : NULL;
}

static void check_mod_chain(Interpreter *interpreter) {
  const char *source = "100 % 30 % 8 % 3\n";
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));

  // Each `%` contributes exactly one binary `(mod)` call. The top-level
  // expression keeps index zero, while its left child holds the prior call.
  uint32_t current = 0;
  const uint32_t operator_offsets[] = {4, 9, 13};
  for (uint32_t depth = 3; depth > 0; --depth) {
    assert(
      interpreter->storage.expression_source_locations[current].byte_offset ==
      operator_offsets[depth - 1]
    );
    const Expression *call = &interpreter->storage.expressions[current];
    assert(call->kind == EXPR_LIST);
    uint32_t name = call->first_child;
    assert(name != EXPR_NONE);
    assert(strcmp(expression_name(interpreter, name), "mod") == 0);
    uint32_t left = interpreter->storage.expressions[name].next;
    assert(left != EXPR_NONE);
    uint32_t right = interpreter->storage.expressions[left].next;
    assert(right != EXPR_NONE);
    assert(interpreter->storage.expressions[right].next == EXPR_NONE);
    if (depth > 1) {
      assert(interpreter->storage.expressions[left].kind == EXPR_LIST);
      current = left;
    } else {
      assert(interpreter->storage.expressions[left].kind == EXPR_U32);
    }
  }
  clean_expressions(interpreter);
}

static void check_result(
  Interpreter *interpreter,
  const char *source,
  ValueType expected_type,
  int32_t expected_integer,
  float expected_float
) {
  char error[ERR_MSG_SIZE] = {'\0'};
  bool success = parse_confetti_source(
    interpreter,
    source,
    strlen(source),
    &error
  );
  if (!success) fprintf(stderr, "Parse failed: %s\n", error);
  assert(success);

  EvalOutcome result = evaluate(interpreter, NULL, NULL);
  if (result.kind != EVAL_OK)
    fprintf(stderr, "Evaluation failed: %s\n", result.as.fail_msg);
  assert(result.kind == EVAL_OK);
  assert(result.result.kind == SYM_VARIABLE);
  assert(result.result.as.value.type == expected_type);
  if (expected_type == TYPE_U32) {
    assert(result.result.as.value.as.u32 == (uint32_t)expected_integer);
  } else if (expected_type == TYPE_I32) {
    assert(result.result.as.value.as.i32 == expected_integer);
  } else if (expected_type == TYPE_F32) {
    assert(result.result.as.value.as.f32 == expected_float);
  } else {
    assert(false);
  }

  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
}

static void check_invalid(
  Interpreter *interpreter,
  const char *source,
  const char *message
) {
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(!parse_confetti_source(interpreter, source, strlen(source), &error));
  assert(strstr(error, message) != NULL);
  assert(interpreter->expression_count == 0);
  assert(interpreter->expression_allocation_count == 0);
}

int main(void) {
  static Expression expressions[2048] = {0};
  static ExpressionSourceLocation locations[2048] = {0};
  static ExpressionAllocation allocations[2048] = {0};
  static Symbol symbols[512] = {0};
  static EvalRuntimeAllocation runtime[512] = {0};
  static uint32_t deferred[64] = {0};

  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 2048,
    .expression_source_locations = locations,
    .expression_source_location_capacity = 2048,
    .expression_allocations = allocations,
    .expression_allocation_capacity = 2048,
    .symbols = symbols,
    .symbol_capacity = 512,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 512,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 64,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));

  check_mod_chain(&interpreter);
  check_result(&interpreter, "10 % 3\n", TYPE_U32, 1, 0.0f);
  check_result(&interpreter, "100 % 30 % 8\n", TYPE_U32, 2, 0.0f);
  check_result(&interpreter, "100 % 30 % 8 % 3\n", TYPE_U32, 2, 0.0f);
  check_result(&interpreter, "10 % {7 % 4}\n", TYPE_U32, 1, 0.0f);
  check_result(&interpreter, "str-size \"abcdef\" % 4\n", TYPE_U32, 2, 0.0f);
  check_result(&interpreter, "% 100 30\n", TYPE_U32, 10, 0.0f);
  check_result(&interpreter, "id {100 % 30}\n% 8\n", TYPE_U32, 2, 0.0f);
  check_result(&interpreter, "-7 % -3\n", TYPE_I32, -1, 0.0f);
  check_result(&interpreter, "-7.5 % 2.0\n", TYPE_F32, 0, -1.5f);
  check_result(
    &interpreter,
    "macro \"apply\" args op x y {op x y}\n"
    "expand-macro \"apply\" {operator {%}; id 13; id 5}\n",
    TYPE_U32,
    3,
    0.0f
  );
  check_result(
    &interpreter,
    "fn \"remainder\" args a b {a % b % 3}\n"
    "remainder 50 7\n",
    TYPE_U32,
    1,
    0.0f
  );
  check_invalid(&interpreter, "1 % 2 + 3\n", "Mixed or unsupported");
  check_invalid(&interpreter, "1 %\n", "operand");
  check_invalid(&interpreter, "1 % 2 == 3\n", "Mixed or unsupported");

  puts("Confetti modulo translation tests passed");
  return 0;
}
