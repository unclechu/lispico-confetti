#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/evaluate.h"
#include "../../lispico/src/expression.h"
#include "../../src/confetti-translate.h"

static const char *expression_name(
  const Interpreter *interpreter,
  uint32_t index
) {
  const Expression *expression = &interpreter->storage.expressions[index];
  if (expression->kind != EXPR_NAME) return NULL;
  const ExpressionAllocation *name = get_expression_allocation(
    interpreter,
    expression->data
  );
  return name != NULL ? name->data : NULL;
}

static uint32_t next_child(const Interpreter *interpreter, uint32_t index) {
  return interpreter->storage.expressions[index].next;
}

// Verify generated calls, not just runtime values. These expressions must
// contain no `+=`, `%=` or similar names after translation.
static void check_assignment_tree(
  Interpreter *interpreter,
  const char *source,
  const char *setter,
  const char *getter,
  const char *function,
  uint32_t operator_offset,
  bool indexed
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

  const Expression *root = &interpreter->storage.expressions[0];
  assert(root->kind == EXPR_LIST);
  uint32_t setter_call = 0;
  if (indexed) {
    // Every indexed compound assignment is one (with-context INDEX SETTER).
    uint32_t context_name = root->first_child;
    assert(strcmp(expression_name(interpreter, context_name), "with-context") == 0);
    uint32_t context_index = next_child(interpreter, context_name);
    assert(context_index != EXPR_NONE);
    assert(interpreter->storage.expressions[context_index].kind == EXPR_U32);
    setter_call = next_child(interpreter, context_index);
    assert(setter_call != EXPR_NONE);
    assert(interpreter->storage.expressions[setter_call].kind == EXPR_LIST);
    assert(next_child(interpreter, setter_call) == EXPR_NONE);
  }
  uint32_t setter_name = interpreter->storage.expressions[setter_call].first_child;
  assert(strcmp(expression_name(interpreter, setter_name), setter) == 0);
  uint32_t target = next_child(interpreter, setter_name);
  assert(interpreter->storage.expressions[target].kind == EXPR_STRING);

  uint32_t value = next_child(interpreter, target);
  if (indexed) {
    const Expression *index_call = &interpreter->storage.expressions[value];
    assert(index_call->kind == EXPR_LIST);
    uint32_t index_name = index_call->first_child;
    assert(strcmp(expression_name(interpreter, index_name), "get-context") == 0);
    assert(next_child(interpreter, index_name) == EXPR_NONE);
    value = next_child(interpreter, value);
  }
  const Expression *operation = &interpreter->storage.expressions[value];
  assert(operation->kind == EXPR_LIST);
  assert(
    interpreter->storage.expression_source_locations[value].byte_offset ==
    operator_offset
  );
  uint32_t operation_name = operation->first_child;
  assert(strcmp(expression_name(interpreter, operation_name), function) == 0);
  uint32_t previous_value = next_child(interpreter, operation_name);
  if (indexed) {
    const Expression *read = &interpreter->storage.expressions[previous_value];
    assert(read->kind == EXPR_LIST);
    uint32_t read_name = read->first_child;
    assert(strcmp(expression_name(interpreter, read_name), getter) == 0);
    uint32_t read_target = next_child(interpreter, read_name);
    assert(interpreter->storage.expressions[read_target].kind == EXPR_STRING);
    uint32_t read_index = next_child(interpreter, read_target);
    assert(interpreter->storage.expressions[read_index].kind == EXPR_LIST);
    uint32_t read_index_name = interpreter->storage.expressions[read_index].first_child;
    assert(strcmp(expression_name(interpreter, read_index_name), "get-context") == 0);
    assert(next_child(interpreter, read_index_name) == EXPR_NONE);
    assert(next_child(interpreter, read_index) == EXPR_NONE);
  } else {
    assert(strcmp(expression_name(interpreter, previous_value), "foo") == 0);
  }
  uint32_t rhs = next_child(interpreter, previous_value);
  assert(rhs != EXPR_NONE);
  assert(next_child(interpreter, rhs) == EXPR_NONE);
  assert(next_child(interpreter, value) == EXPR_NONE);

  clean_expressions(interpreter);
}

static void check_program(
  Interpreter *interpreter,
  const char *source,
  uint32_t expected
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
  assert(result.result.as.value.type == TYPE_U32);
  assert(result.result.as.value.as.u32 == expected);

  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
}

static void check_failure(
  Interpreter *interpreter,
  const char *source,
  const char *message
) {
  char error[ERR_MSG_SIZE] = {'\0'};
  bool success = parse_confetti_source(
    interpreter,
    source,
    strlen(source),
    &error
  );
  assert(!success);
  if (strstr(error, message) == NULL)
    fprintf(stderr, "Expected: %s; got: %s\n", message, error);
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

  const char *operators[] = {
    "+=", "-=", "*=", "/=", "%=", "**=", "&&=", "||=",
  };
  const char *functions[] = {
    "+", "-", "*", "/", "mod", "pow", "and", "or",
  };
  for (size_t i = 0; i < sizeof(operators) / sizeof(operators[0]); ++i) {
    char source[80] = {'\0'};
    snprintf(source, sizeof(source), "foo %s 1\n", operators[i]);
    check_assignment_tree(
      &interpreter,
      source,
      "set",
      NULL,
      functions[i],
      4,
      false
    );
    snprintf(source, sizeof(source), "foo[0] %s 1\n", operators[i]);
    check_assignment_tree(
      &interpreter,
      source,
      "arr-set",
      "arr-get",
      functions[i],
      7,
      true
    );
    snprintf(source, sizeof(source), "$foo[0] %s 1\n", operators[i]);
    check_assignment_tree(
      &interpreter,
      source,
      "str-set",
      "str-get",
      functions[i],
      8,
      true
    );
  }

  check_program(
    &interpreter,
    "var \"foo\" 10\n"
    "foo += {1 + 2}\n"
    "foo *= 3\n"
    "foo **= 2\n"
    "foo /= 5\n"
    "foo %= 7\n"
    "id foo\n",
    3
  );
  check_program(
    &interpreter,
    "var \"foo\" {arr 10 20 30}\n"
    "foo[1] += 5\n"
    "foo[1] **= 2\n"
    "id foo[1]\n",
    625
  );
  check_program(
    &interpreter,
    "var \"foo\" {arr 10 20 30}\n"
    "var \"i\" 1\n"
    "foo[] {id i} *= 3\n"
    "id foo[i]\n",
    60
  );
  check_program(
    &interpreter,
    "str-new \"foo\" 4\n"
    "$foo[0] = 65\n"
    "$foo[0] += 1\n"
    "id $foo[0]\n",
    66
  );
  check_program(
    &interpreter,
    "var \"foo\" 3\n"
    "macro \"modify\" args target {target **= 2}\n"
    "expand-macro \"modify\" foo\n"
    "id foo\n",
    9
  );
  check_program(
    &interpreter,
    "var \"foo\" {arr 2 3}\n"
    "macro \"modify\" args target index {target[index] += 2}\n"
    "expand-macro \"modify\" foo 1\n"
    "id foo[1]\n",
    5
  );
  check_program(
    &interpreter,
    "var \"flag\" false\n"
    "var \"count\" 0\n"
    "flag &&= {do {count += 1; id true}}\n"
    "flag ||= {do {count += 1; id true}}\n"
    "flag ||= {do {count += 1; id true}}\n"
    "id count\n",
    1
  );

  // Calling a function for the computed index must happen exactly once.
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "fn \"index\" args do {calls += 1; id 1}\n"
    "var \"foo\" {arr 10 20 30}\n"
    "foo[] {index} += 7\n"
    "assert {calls == 1}\n"
    "id foo[1]\n",
    27
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "fn \"index\" args do {calls += 1; id 1}\n"
    "str-new \"foo\" 3\n"
    "$foo[1] = 65\n"
    "$foo[] {index} += 2\n"
    "assert {calls == 1}\n"
    "id $foo[1]\n",
    67
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "fn \"index\" args do {calls += 1; id 1}\n"
    "var \"foo\" {arr 10 20 30}\n"
    "macro \"add-indexed\" args target {target[] {index} += 7}\n"
    "expand-macro \"add-indexed\" foo\n"
    "assert {calls == 1}\n"
    "id foo[1]\n",
    27
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "fn \"index\" args do {calls += 1; id 1}\n"
    "var \"foo\" {arr 10 20 30}\n"
    "var \"updated\" {foo[] {index} *= 2}\n"
    "assert {updated == 40}\n"
    "assert {calls == 1}\n"
    "id foo[1]\n",
    40
  );

  // The index runs once even if a logical compound assignment skips its RHS.
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "fn \"index\" args do {calls += 1; id 0}\n"
    "var \"foo\" {arr false true}\n"
    "foo[] {index} &&= {do {calls += 100; id true}}\n"
    "assert {calls == 1}\n"
    "id foo[0]\n",
    0
  );

  check_failure(&interpreter, "foo +=\n", "Assignment is missing a value");
  check_failure(&interpreter, "foo[1] %=\n", "Assignment is missing a value");
  check_failure(&interpreter, "\"foo\" += 1\n", "bare symbol name");
  check_failure(&interpreter, "foo += 1 + 2\n", "Expected a function name");
  check_failure(&interpreter, "foo += 1 %= 2\n", "Expected a function name");

  puts("Confetti compound assignment tests passed");
  return 0;
}
