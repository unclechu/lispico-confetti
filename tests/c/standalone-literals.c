#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/evaluate.h"
#include "../../lispico/src/expression.h"
#include "../../src/confetti-translate.h"

static void check_literal(
  Interpreter *interpreter,
  const char *source,
  ExpressionKind expected_kind,
  ValueType expected_type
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
  assert(interpreter->expression_count == 1);
  const Expression *expression = &interpreter->storage.expressions[0];
  assert(expression->kind == expected_kind);
  assert(expression->first_child == EXPR_NONE);
  assert(expression->next == EXPR_NONE);

  EvalOutcome outcome = evaluate(
    interpreter,
    NULL,
    NULL
  );
  if (outcome.kind != EVAL_OK)
    fprintf(stderr, "Evaluation failed: %s\n", outcome.as.fail_msg);
  assert(outcome.kind == EVAL_OK);
  assert(outcome.result.kind == SYM_VARIABLE);
  assert(outcome.result.as.value.type == expected_type);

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
  bool success = parse_confetti_source(
    interpreter,
    source,
    strlen(source),
    &error
  );
  assert(!success);
  assert(strstr(error, message) != NULL);
  assert(interpreter->expression_count == 0);
  assert(interpreter->expression_allocation_count == 0);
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
  EvalOutcome outcome = evaluate(
    interpreter,
    NULL,
    NULL
  );
  if (outcome.kind != EVAL_OK)
    fprintf(stderr, "Evaluation failed: %s\n", outcome.as.fail_msg);
  assert(outcome.kind == EVAL_OK);
  assert(outcome.result.kind == SYM_VARIABLE);
  assert(outcome.result.as.value.type == TYPE_U32);
  assert(outcome.result.as.value.as.u32 == expected);

  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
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

  // Standalone literals emit a single value node, never an EXPR_LIST call.
  check_literal(
    &interpreter,
    "123\n",
    EXPR_U32,
    TYPE_U32
  );
  check_literal(
    &interpreter,
    "-123\n",
    EXPR_I32,
    TYPE_I32
  );
  check_literal(
    &interpreter,
    "123.321\n",
    EXPR_F32,
    TYPE_F32
  );
  check_literal(
    &interpreter,
    "-123.321\n",
    EXPR_F32,
    TYPE_F32
  );
  check_literal(
    &interpreter,
    "+1_234\n",
    EXPR_U32,
    TYPE_U32
  );
  check_literal(
    &interpreter,
    ".5\n",
    EXPR_F32,
    TYPE_F32
  );
  check_literal(
    &interpreter,
    "1e3\n",
    EXPR_F32,
    TYPE_F32
  );
  check_literal(
    &interpreter,
    "\"test\"\n",
    EXPR_STRING,
    TYPE_STRING
  );
  check_literal(
    &interpreter,
    "\"\"\n",
    EXPR_STRING,
    TYPE_STRING
  );
  check_literal(
    &interpreter,
    "\"123\"\n",
    EXPR_STRING,
    TYPE_STRING
  );
  check_literal(
    &interpreter,
    "\"if\"\n",
    EXPR_STRING,
    TYPE_STRING
  );
  check_literal(
    &interpreter,
    "\"a\\\\nb ▪\"\n",
    EXPR_STRING,
    TYPE_STRING
  );

  // An unquoted name alone is still a zero-argument call, not a value.
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(
    &interpreter,
    "foo\n",
    strlen("foo\n"),
    &error
  ));
  assert(interpreter.expression_count == 2);
  assert(interpreter.storage.expressions[0].kind == EXPR_LIST);
  assert(interpreter.storage.expressions[1].kind == EXPR_NAME);
  clean_expressions(&interpreter);

  // An explicit `id` still produces a name reference without a call node.
  assert(parse_confetti_source(
    &interpreter,
    "id foo\n",
    strlen("id foo\n"),
    &error
  ));
  assert(interpreter.expression_count == 1);
  assert(interpreter.storage.expressions[0].kind == EXPR_NAME);
  clean_expressions(&interpreter);

  // Bare symbol references and zero-argument calls retain their distinctions.
  check_program(
    &interpreter,
    "fn \"answer\" {321}\n"
    "assert {id {answer} == 321}\n"
    "fn \"add\" {args {\"a\"; \"b\"}; a + b}\n"
    "assert {add 20 22 == 42}\n"
    "fn \"count\" var-args {id argc}\n"
    "assert {count 123 {2 + 3; 5; \"foo\"; 6} == 5}\n"
    "var \"v\" 42\n"
    "assert {v == 42}\n"
    "assert {str {\"Hello\"; \" \"; \"world\"} == \"Hello world\"}\n"
    "macro \"literal\" args {42; 321}\n"
    "expand-macro \"literal\"\n"
    "assert {id {last-val} == 321}\n"
    "42\n",
    42
  );

  // The context supplies the initial value. Each call then reads the
  // preceding result, including when “_” is an ordinary function argument.
  check_program(
    &interpreter,
    "fn \"double\" immutable-args n { n * 2 }\n"
    "with-context 123 {\n"
    "  _ + 10\n"
    "  double _\n"
    "  _\n"
    "}\n",
    (123 + 10) * 2
  );

  // A bracket index ends before the closing bracket. It must match the
  // same placeholder as an argument whose text ends with a NUL byte.
  check_program(
    &interpreter,
    "var \"items\" { arr 10 20 }\n"
    "1\n"
    "items[_]\n",
    20
  );

  // Quoting preserves a literal underscore. Names containing underscores
  // and the separators inside numeric literals also keep their meaning.
  check_program(
    &interpreter,
    "var \"_n\" 1_000\n"
    "var \"_\" 0\n"
    "7\n"
    "_ = _\n"
    "assert { get \"_\" == 7 }\n"
    "assert { str-size \"_\" == 1 }\n"
    "id _n\n",
    1000
  );

  // The placeholder is already a call and cannot take arguments itself.
  check_invalid(
    &interpreter,
    "_ 1\n",
    "Expected a function name"
  );

  // A literal with additional arguments or a block cannot be called.
  check_invalid(
    &interpreter,
    "\"hello\" 123\n",
    "Expected a function name"
  );
  check_invalid(
    &interpreter,
    "123 {5}\n",
    "Expected a function name"
  );
  check_invalid(
    &interpreter,
    "\"hello\" {5}\n",
    "Expected a function name"
  );
  check_invalid(
    &interpreter,
    "12e+\n",
    "invalid numeric exponent"
  );
  check_invalid(
    &interpreter,
    "123foo\n",
    "invalid numeric literal"
  );

  puts("Confetti standalone literal tests passed");
  return 0;
}
