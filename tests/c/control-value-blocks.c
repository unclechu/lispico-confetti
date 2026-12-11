#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/evaluate.h"
#include "../../lispico/src/expression.h"
#include "../../lispico/src/source-location.h"
#include "../../src/confetti-translate.h"

static const char *expression_name(const Interpreter *interpreter, uint32_t index) {
  const Expression *expression = &interpreter->storage.expressions[index];
  if (expression->kind != EXPR_NAME) return NULL;
  const ExpressionAllocation *name = get_expression_allocation(interpreter, expression->data);
  return name != NULL ? name->data : NULL;
}

static const char *call_name(const Interpreter *interpreter, uint32_t index) {
  const Expression *expression = &interpreter->storage.expressions[index];
  if (expression->kind != EXPR_LIST) return NULL;
  return expression_name(interpreter, expression->first_child);
}

static void check_call(
  Interpreter *interpreter,
  const char *source,
  const char *function,
  const char *value_function,
  const char *body_function
) {
  char error[ERR_MSG_SIZE] = {'\0'};
  if (!parse_confetti_source(interpreter, source, strlen(source), &error)) {
    fprintf(stderr, "Parse failed for %s: %s\n", source, error);
    assert(false);
  }
  const Expression *expressions = interpreter->storage.expressions;
  assert(expressions[0].kind == EXPR_LIST);
  uint32_t head = expressions[0].first_child;
  assert(strcmp(expression_name(interpreter, head), function) == 0);
  uint32_t value = expressions[head].next;
  assert(value != EXPR_NONE);
  uint32_t body = expressions[value].next;
  assert(body != EXPR_NONE);
  assert(expressions[body].next == EXPR_NONE);

  const char *value_name = call_name(interpreter, value);
  const char *body_name = call_name(interpreter, body);
  if (value_function != NULL) {
    assert(value_name != NULL);
    assert(strcmp(value_name, value_function) == 0);
  } else {
    assert(value_name == NULL || strcmp(value_name, "do") != 0);
  }
  if (body_function != NULL) {
    assert(body_name != NULL);
    assert(strcmp(body_name, body_function) == 0);
  } else {
    assert(body_name == NULL || strcmp(body_name, "do") != 0);
  }
  clean_expressions(interpreter);
}

static void check_indefinite_repeat(Interpreter *interpreter) {
  const char source[] = "repeat do {break}\n";
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
  const Expression *expressions = interpreter->storage.expressions;
  uint32_t head = expressions[0].first_child;
  assert(strcmp(expression_name(interpreter, head), "repeat") == 0);
  uint32_t body = expressions[head].next;
  assert(body != EXPR_NONE);
  assert(strcmp(call_name(interpreter, body), "do") == 0);
  assert(expressions[body].next == EXPR_NONE);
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
}

static void check_evaluation(Interpreter *interpreter, const char *source) {
  char error[ERR_MSG_SIZE] = {'\0'};
  bool success = parse_confetti_source(interpreter, source, strlen(source), &error);
  if (!success) fprintf(stderr, "Parse failed: %s\n", error);
  assert(success);
  EvalOutcome result = evaluate(interpreter, NULL, NULL);
  if (result.kind != EVAL_OK) fprintf(stderr, "Evaluation failed: %s\n", result.as.fail_msg);
  assert(result.kind == EVAL_OK);
  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
}

int main(void) {
  static Expression expressions[4096] = {0};
  static ExpressionSourceLocation locations[4096] = {0};
  static ExpressionAllocation allocations[4096] = {0};
  static Symbol symbols[1024] = {0};
  static EvalRuntimeAllocation runtime[2048] = {0};
  static uint32_t deferred[128] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 4096,
    .expression_source_locations = locations,
    .expression_source_location_capacity = 4096,
    .expression_allocations = allocations,
    .expression_allocation_capacity = 4096,
    .symbols = symbols,
    .symbol_capacity = 1024,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 2048,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 128,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));

  check_call(&interpreter, "while {1 < 2} then {id 3}\n", "while", "<", NULL);
  check_call(&interpreter, "while do {1; id 2} then {id 3}\n", "while", "do", NULL);
  check_call(&interpreter, "while do {1; id 2} do {id 3}\n", "while", "do", "do");
  check_call(&interpreter, "while true then do {id 3}\n", "while", NULL, "do");
  check_call(&interpreter, "repeat {1 + 2} then {id 3}\n", "repeat", "+", NULL);
  check_call(&interpreter, "repeat do {1; id 2} then {id 3}\n", "repeat", "do", NULL);
  check_call(&interpreter, "repeat do {1; id 2} do {id 3}\n", "repeat", "do", "do");
  check_call(&interpreter, "repeat 2 then do {id 3}\n", "repeat", NULL, "do");
  check_call(&interpreter, "with-context {1 + 2} then {get-context}\n", "with-context", "+", NULL);
  check_call(&interpreter, "with-context do {1; id 2} then {get-context}\n", "with-context", "do", NULL);
  check_call(&interpreter, "with-context do {1; id 2} do {get-context}\n", "with-context", "do", "do");
  check_call(&interpreter, "if do {1; id true} then {id 3}\n", "if", "do", NULL);
  check_call(&interpreter, "if do {1; id true} do {id 3}\n", "if", "do", "do");
  check_indefinite_repeat(&interpreter);

  // `when` is not a control-form alias; `then` requires an `if` chain.
  check_invalid(&interpreter, "when {true} then {id 3}\n", "without `if`");
  check_invalid(&interpreter, "if do {id true} then {1; 2}\n", "multiple expressions");
  check_invalid(&interpreter, "while do {id true} then {}\n", "Empty expression block");
  check_invalid(&interpreter, "repeat do {id 2} then {1; 2}\n", "multiple expressions");
  check_invalid(&interpreter, "with-context do {id 2} then {}\n", "Empty expression block");
  check_invalid(&interpreter, "if do {id true}\n", "must be followed");
  check_invalid(&interpreter, "while do {id true}\n", "requires a condition");

  // Nested `else if` clauses also accept an explicit sequence condition.
  check_evaluation(
    &interpreter,
    "var \"result\" 0\n"
    "if false then {fail \"unreachable\"} else if do {id true} then {result = 42}\n"
    "assert {result == 42}\n"
  );
  // A named call with inline arguments can supply the first operand of a
  // multiline operator chain. `id` must see the chain as one expression,
  // not as several unrelated native Confetti directives.
  check_evaluation(
    &interpreter,
    "var \"foo\" \"foo\"; freeze \"foo\"\n"
    "var \"bar\" \"bar\"; freeze \"bar\"\n"
    "var \"baz\" \"baz\"; freeze \"baz\"\n"
    "assert {\n"
    "  id {\n"
    "    is-frozen foo\n"
    "    && is-frozen bar\n"
    "    && is-frozen baz\n"
    "  }\n"
    "  \"Not frozen\"\n"
    "}\n"
    "assert {\n"
    "  is-frozen foo\n"
    "  && is-frozen bar\n"
    "  \"Not frozen\"\n"
    "}\n"
    "assert {\n"
    "  id {is-frozen foo; || never-called 1}\n"
    "}\n"
    "assert {id {str-size \"hello\"; + str-size \"world\"} == 10}\n"
    "assert {id {str-size \"hello\"; == 5}}\n"
    "assert {id {str-size \"hello\"; & 1} == 1}\n"
  );
  check_evaluation(
    &interpreter,
    "macro \"check-reduced\" args buf buf-index x y seq {\n"
    "  macro-assert {\n"
    "    id {\n"
    "      id {type-of buf != expr}\n"
    "      && id {type-of buf-index != expr}\n"
    "      && id {type-of x != expr}\n"
    "      && id {type-of y != expr}\n"
    "    }\n"
    "    \"Arguments must be reduced\"\n"
    "  }\n"
    "}\n"
    "expand-macro \"check-reduced\" buffer 0 1 2\n"
    "macro-assert {id {id {type-of 1 == u32}; || error \"unreachable\"}}\n"
    "id 42\n"
  );
  check_invalid(
    &interpreter,
    "macro \"check-reduced\" args x {\n"
    "  macro-assert {id {id {type-of x != expr}; && id {type-of 1 == u32}}; \"Must be reduced\"}\n"
    "}\n"
    "expand-macro \"check-reduced\" {1 + 2}\n",
    "Must be reduced"
  );

  // A chain with different operators is still invalid without grouping,
  // and a genuine two-expression block must still be rejected.
  check_invalid(
    &interpreter,
    "id {str-size \"a\"; + 1; * 2}\n",
    "Mixed or unsupported infix operators"
  );
  check_invalid(
    &interpreter,
    "id {str-size \"a\"; str-size \"b\"}\n",
    "Block contains multiple expressions"
  );
  check_invalid(
    &interpreter,
    "id {str-size \"a\"; + 1 2}\n",
    "Block contains multiple expressions"
  );

  // Complete prefix calls with numeric operands are not continuations.
  // An explicit `id` remains the disambiguator for other prefix calls.
  check_evaluation(
    &interpreter,
    "var \"value\" 10\n"
    "+ 1 2\n"
    "assert {id {last-val} == 3}\n"
    "str-size \"abcd\"\n"
    "id {+ value 2}\n"
    "assert {id {last-val} == 12}\n"
    "value = 4\n"
    "+ 1 2\n"
    "assert {value == 4}\n"
  );
  puts("Confetti control value block tests passed");
  return 0;
}
