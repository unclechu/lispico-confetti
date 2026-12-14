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

// An explicit indexed `do` must remain a single expression. For compound
// writes the index is the `(do …)` child of `(with-context INDEX SETTER)`;
// for reads and plain writes it is the getter/setter’s index child.
static void check_index_do_tree(
  Interpreter *interpreter,
  const char *source,
  const char *operation,
  bool compound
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
  uint32_t call = 0;
  uint32_t index_expression = EXPR_NONE;
  if (compound) {
    uint32_t head = root->first_child;
    assert(strcmp(expression_name(interpreter, head), "with-context") == 0);
    index_expression = next_child(interpreter, head);
    call = next_child(interpreter, index_expression);
    assert(call != EXPR_NONE);
    assert(next_child(interpreter, call) == EXPR_NONE);
  }
  const Expression *operation_expression = &interpreter->storage.expressions[call];
  uint32_t head = operation_expression->first_child;
  assert(strcmp(expression_name(interpreter, head), operation) == 0);
  uint32_t target = next_child(interpreter, head);
  assert(target != EXPR_NONE);
  uint32_t setter_index = next_child(interpreter, target);
  assert(setter_index != EXPR_NONE);
  if (!compound) index_expression = setter_index;

  const Expression *sequence = &interpreter->storage.expressions[index_expression];
  assert(sequence->kind == EXPR_LIST);
  uint32_t do_name = sequence->first_child;
  assert(strcmp(expression_name(interpreter, do_name), "do") == 0);
  uint32_t first_value = next_child(interpreter, do_name);
  assert(first_value != EXPR_NONE);
  uint32_t second_value = next_child(interpreter, first_value);
  assert(second_value != EXPR_NONE);
  assert(next_child(interpreter, second_value) == EXPR_NONE);
  if (compound) {
    assert(next_child(interpreter, index_expression) == call);
  } else if (strcmp(operation, "arr-set") == 0) {
    uint32_t rhs = next_child(interpreter, index_expression);
    assert(rhs != EXPR_NONE);
    assert(next_child(interpreter, rhs) == EXPR_NONE);
  } else {
    assert(next_child(interpreter, index_expression) == EXPR_NONE);
  }

  if (compound) {
    assert(interpreter->storage.expressions[setter_index].kind == EXPR_LIST);
    uint32_t getter_context = interpreter->storage.expressions[setter_index].first_child;
    assert(strcmp(expression_name(interpreter, getter_context), "get-context") == 0);
    assert(next_child(interpreter, getter_context) == EXPR_NONE);
  }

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

// Exercise every parse-time operator spelling. Inspect unreduced initializers
// before reducing them, and verify that reduced assignments store a scalar.
static void check_parse_time_assignments(Interpreter *interpreter) {
  static const struct {
    const char *operator_name;
    const char *function;
    unsigned expected;
  } cases[] = {
    { "+=", "+", 10 },
    { "-=", "-", 6 },
    { "*=", "*", 16 },
    { "/=", "/", 4 },
    { "%=", "mod", 0 },
    { "**=", "pow", 64 },
    { "&&=", "and", 1 },
    { "||=", "or", 1 },
    { "&=", "bit-and", 0 },
    { "|=", "bit-or", 10 },
    { "^=", "bit-xor", 10 },
    { "<<=", "bit-shl", 32 },
    { ">>=", "bit-shr", 2 },
  };
  for (size_t scope = 0; scope < 2; ++scope) {
    const char prefix = scope == 0 ? ':' : '@';
    const char *begin = scope == 0 ? "" : "macro \"test\" args {\n";
    const char *end = scope == 0 ? "" : "}\nexpand-macro \"test\"\n";
    for (size_t strict = 0; strict < 2; ++strict) {
      const char *suffix = strict == 0 ? "" : "!";
      for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char source[512] = {0};
        int size = snprintf(
          source,
          sizeof(source),
          "%s"
          "foo %c=%s 8\n"
          "foo %c%s%s 2\n"
          "macro-assert {type-of foo == %s}\n"
          "macro-assert {foo == %u}\n"
          "descend foo\n"
          "%s",
          begin,
          prefix,
          suffix,
          prefix,
          cases[i].operator_name,
          suffix,
          strict == 0 ? "expr" : "u32",
          cases[i].expected,
          end
        );
        assert(size > 0 && (size_t)size < sizeof(source));
        if (strict == 0) {
          // Inspect the exact mapped function and captured old operand in a
          // separate parse, before any reduction can obscure the syntax.
          char inspection[512] = {0};
          size = snprintf(
            inspection,
            sizeof(inspection),
            "%s"
            "foo %c= 8\n"
            "foo %c%s 2\n"
            "macro-assert {expr-size foo == 3}\n"
            "macro-assert {stringify {expr-get foo 0} == \"%s\"}\n"
            "macro-assert {expr-get foo 1 == 8}\n"
            "macro-assert {expr-get foo 2 == 2}\n"
            "descend foo\n"
            "%s",
            begin,
            prefix,
            prefix,
            cases[i].operator_name,
            cases[i].function,
            end
          );
          assert(size > 0 && (size_t)size < sizeof(inspection));
          check_program(interpreter, inspection, cases[i].expected);
        }
        check_program(interpreter, source, cases[i].expected);
      }
    }
  }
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
    "&=", "|=", "^=", "<<=", ">>=",
  };
  const char *functions[] = {
    "+", "-", "*", "/", "mod", "pow", "and", "or",
    "bit-and", "bit-or", "bit-xor", "bit-shl", "bit-shr",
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

  check_index_do_tree(
    &interpreter,
    "foo[] do {1; 2} += 3\n",
    "arr-set",
    true
  );
  check_index_do_tree(
    &interpreter,
    "$foo[] do {1; 2} *= 3\n",
    "str-set",
    true
  );
  check_index_do_tree(
    &interpreter,
    "foo[] do {1; 2} = 3\n",
    "arr-set",
    false
  );
  check_index_do_tree(
    &interpreter,
    "foo[] do {1; 2}\n",
    "arr-get",
    false
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "var \"foo\" {arr 10 20 30}\n"
    "foo[] do {calls += 1; 1} += 7\n"
    "assert {calls == 1}\n"
    "id foo[1]\n",
    27
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "var \"foo\" {arr 10 20 30}\n"
    "var \"value\" {foo[] do {calls += 1; 1} *= 2}\n"
    "assert {calls == 1}\n"
    "assert {value == 40}\n"
    "id foo[1]\n",
    40
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "var \"foo\" {arr 10 20 30}\n"
    "macro \"modify\" args target {target[] do {calls += 1; 1} += 5}\n"
    "expand-macro \"modify\" foo\n"
    "assert {calls == 1}\n"
    "id foo[1]\n",
    25
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "var \"foo\" {arr 10 20 30}\n"
    "foo[] do {calls += 1; 1} = 9\n"
    "assert {calls == 1}\n"
    "id foo[1]\n",
    9
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "str-new \"foo\" 3\n"
    "$foo[1] = 65\n"
    "$foo[] do {calls += 1; 1} += 2\n"
    "assert {calls == 1}\n"
    "id $foo[1]\n",
    67
  );
  check_program(
    &interpreter,
    "var \"calls\" 0\n"
    "var \"foo\" {arr 10 20 30}\n"
    "var \"value\" {foo[] do {calls += 1; 1}}\n"
    "assert {calls == 1}\n"
    "id value\n",
    20
  );

  check_failure(&interpreter, "foo +=\n", "Assignment is missing a value");
  check_failure(&interpreter, "foo[1] %=\n", "Assignment is missing a value");
  check_failure(&interpreter, "\"foo\" += 1\n", "bare symbol name");
  check_failure(&interpreter, "foo += 1 + 2\n", "Expected a function name");
  check_failure(&interpreter, "foo += 1 %= 2\n", "Expected a function name");

  check_parse_time_assignments(&interpreter);
  check_program(
    &interpreter,
    "BAR := 123\n"
    "foo := 1\n"
    "foo :+= expand BAR\n"
    "macro-assert {expr-get foo 2 == 123}\n"
    "descend foo\n",
    124
  );
  check_program(
    &interpreter,
    "foo := 100\n"
    "macro \"test\" args foo {\n"
    "  foo @+=! 1\n"
    "  macro-assert {foo == 21}\n"
    "  foo :+=! 2\n"
    "  macro-assert {foo == 21}\n"
    "  undefine \"foo\"\n"
    "  macro-assert {foo == 23}\n"
    "}\n"
    "expand-macro \"test\" 20\n"
    "descend foo\n",
    23
  );
  check_program(
    &interpreter,
    "foo :=! 0\n"
    "foo :&&=! {1 / 0}\n"
    "foo :||=! 1\n"
    "foo :||=! {1 / 0}\n"
    "descend foo\n",
    1
  );
  check_program(
    &interpreter,
    "if := 20\n"
    "id :=! {20 + 2}\n"
    "seq := seq {1; 2; 3}\n"
    "macro-assert {expr-is-seq seq}\n"
    "macro-assert {expr-size seq == 3}\n"
    "descend {+ if id}\n",
    42
  );
  check_failure(&interpreter, "foo @= 1\n", "requires an active macro expansion");
  check_failure(&interpreter, "foo[] {1} := 1\n", "bare name");
  check_failure(&interpreter, "foo :=\n", "Assignment is missing a value");
  check_failure(&interpreter, "foo @+=!\n", "Assignment is missing a value");
  check_failure(&interpreter, "\"foo\" := 1\n", "bare name");
  check_failure(&interpreter, "foo[1] := 1\n", "bare name");
  check_failure(&interpreter, "123 := 1\n", "bare name");
  check_failure(&interpreter, "foo :+= 1\n", "undefined parse-time name");

  puts("Confetti compound assignment tests passed");
  return 0;
}
