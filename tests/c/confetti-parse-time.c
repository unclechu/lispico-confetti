#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../lispico/src/evaluate.h"
#include "../../lispico/src/expression.h"
#include "../../lispico/src/source-registry.h"
#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"

static void check_value(Interpreter *interpreter, uint32_t expected) {
  EvalOutcome result = evaluate(interpreter, NULL, NULL);
  if (result.kind != EVAL_OK) fprintf(stderr, "Evaluation failed: %s\n", result.as.fail_msg);
  assert(result.kind == EVAL_OK);
  assert(result.result.kind == SYM_VARIABLE);
  assert(result.result.as.value.type == TYPE_U32);
  assert(result.result.as.value.as.u32 == expected);
  clean_evaluation(interpreter);
  clean_symbols(interpreter);
}

static void check_program(
  Interpreter *interpreter,
  const char *source,
  const ParseTimeDefinition *definitions,
  uint32_t expected,
  size_t instruction_count
) {
  char error[ERR_MSG_SIZE] = {0};
  ProgramMetadata metadata = {0};
  bool success = parse_confetti_source_with_definitions(
    interpreter, source, strlen(source), definitions, &metadata, &error
  );
  if (!success) fprintf(stderr, "Parse failed: %s\nSource:\n%s\n", error, source);
  assert(success);
  assert(metadata.instructions_count == instruction_count);
  check_value(interpreter, expected);
  free_program_metadata(&metadata);
  clean_expressions(interpreter);
}

static void check_failure(
  Interpreter *interpreter,
  const char *source,
  const char *expected
) {
  SourceRegistry registry = { .dynamic = true };
  uint32_t id = UINT32_MAX;
  assert(register_source_file(&registry, "failure.confetti", source, strlen(source), &id));
  ProgramMetadata metadata = {0};
  ParseDiagnostic diagnostic = {0};
  char error[ERR_MSG_SIZE] = {0};
  bool parsed = parse_confetti_source_with_includes_diagnostic_metadata(
    interpreter,
    source,
    strlen(source),
    NULL,
    &registry,
    &metadata,
    &error,
    &diagnostic
  );
  if (parsed) fprintf(stderr, "Unexpected parse success:\n%s\n", source);
  assert(!parsed);
  if (strstr(error, expected) == NULL)
    fprintf(stderr, "Expected: %s\nActual: %s\nSource:\n%s\n", expected, error, source);
  assert(strstr(error, expected) != NULL);
  assert(diagnostic.has_location);
  assert(metadata.instructions_count == 0);
  assert(metadata.instructions == NULL);
  assert(interpreter->expression_count == 0);
  assert(interpreter->expression_allocation_count == 0);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);
}

static void write_file(const char *path, const char *source) {
  FILE *file = fopen(path, "wb");
  assert(file != NULL);
  assert(fwrite(source, 1, strlen(source), file) == strlen(source));
  assert(fclose(file) == 0);
}

int main(void) {
  static Expression expressions[1024];
  static ExpressionSourceLocation locations[1024];
  static ExpressionAllocation allocations[1024];
  static Symbol symbols[512];
  static EvalRuntimeAllocation runtime[512];
  static uint32_t deferred[64];
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 1024,
    .expression_source_locations = locations,
    .expression_source_location_capacity = 1024,
    .expression_allocations = allocations,
    .expression_allocation_capacity = 1024,
    .symbols = symbols,
    .symbol_capacity = 512,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 512,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 64,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));

  // The reserved helper emits one name atom, not a call or a string.
  const char *operator_reference = "operator {&&}\n";
  char operator_error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(&interpreter, operator_reference,
    strlen(operator_reference), &operator_error));
  assert(interpreter.expression_count == 1);
  const Expression *operator_expression = &interpreter.storage.expressions[0];
  assert(operator_expression->kind == EXPR_NAME);
  assert(operator_expression->first_child == EXPR_NONE);
  assert(strcmp(get_expression_allocation(&interpreter, operator_expression->data)->data, "and") == 0);
  clean_expressions(&interpreter);

  // Inline args work like fn, but the body contributes sibling expressions.
  const char *basic =
    "macro \"foo\" args a b {\n"
    "  1 + a\n"
    "  3 + b\n"
    "}\n"
    "+ 10 {expand-macro \"foo\" 20 30}\n";
  check_program(&interpreter, basic, NULL, 64, 0);
  // Even normalizing a large unused template must not consume runtime slots.
  const uint32_t runtime_capacity = interpreter.storage.expression_capacity;
  interpreter.storage.expression_capacity = 1;
  check_program(&interpreter,
    "macro \"unused\" args a b {a + b; a * b; a - b}\n"
    "macro \"answer\" args 42\n"
    "expand-macro \"answer\"\n", NULL, 42, 0);
  interpreter.storage.expression_capacity = runtime_capacity;

  // Single-expression block works when the expansion produces one node.
  check_program(&interpreter,
    "macro \"twice\" args \"x\" {x + x}\n"
    "id {expand-macro \"twice\" {2 + 3}}\n", NULL, 10, 0);
  check_program(&interpreter,
    "macro \"zero\" args {}\n"
    "+ 10 {expand-macro \"zero\"; id 20}\n", NULL, 30, 0);
  check_program(&interpreter,
    "macro \"outer\" args x {expand-macro \"inner\" x}\n"
    "macro \"inner\" args x {x + 2}\n"
    "expand-macro \"outer\" 40\n", NULL, 42, 0);
  // Macro calls obey the same infix and argument-block rules as runtime calls.
  check_program(&interpreter,
    "macro \"apply\" args operation value {operation value 1}\n"
    "expand-macro \"apply\" {operator {+}; id 41}\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"answer\" args 42\n"
    "assert {expand-macro \"answer\" == 42}\n"
    "assert {42 == expand-macro \"answer\"}\n"
    "assert {id {expand-macro \"answer\" + 1} == 43}\n"
    "id 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"answer\" args operation value {operation 42 value}\n"
    "assert {expand-macro \"answer\" {operator {+}; id 1} == 43}\n"
    "assert {43 == expand-macro \"answer\" {operator {+}; id 1}}\n"
    "assert {expand-macro \"answer\" {operator {-}; id 1} == 41}\n"
    "id 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"apply\" args operation value {operation value 1}\n"
    "fn \"inc\" args x y {x + y}\n"
    "assert {expand-macro \"apply\" inc 41 == 42}\n"
    "assert {42 == expand-macro \"apply\" inc 41}\n"
    "macro \"logic\" args operation a b {operation a b}\n"
    "assert {expand-macro \"logic\" {operator {&&}; id true; id true}}\n"
    "assert {expand-macro \"logic\" {operator {||}; id false; id true}}\n"
    "id 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"one\" args 1\n"
    "macro \"nested\" args n {n + expand-macro \"one\"}\n"
    "var \"v\" 0\n"
    "v = expand-macro \"nested\" 41\n"
    "id v\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"one\" args x {x + 1}\n"
    "macro \"twice\" args x {expand-macro \"one\" x + 1}\n"
    "expand-macro \"twice\" 40\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"generate\" args n {\n"
    "  macro \"inner\" args x {x + n}\n"
    "  expand-macro \"inner\" 12\n"
    "}\n"
    "expand-macro \"generate\" 30\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"make\" args x {macro \"inner\" args x {x + 2}}\n"
    "expand-macro \"make\" 999\n"
    "expand-macro \"inner\" 40\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"identity\" args x x\n"
    "expand-macro \"identity\" 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"explicit\" {args \"x\"; id x}\n"
    "expand-macro \"explicit\" 42\n", NULL, 42, 0); // Explicit braced declaration.
  check_program(&interpreter,
    "macro \"scoped\" args x do {local \"value\" x; id value}\n"
    "expand-macro \"scoped\" 42\n", NULL, 42, 0);

  // Implicit quotation must follow substitution, including forwarded and
  // captured names. Explicit strings never become parameter references.
  check_program(&interpreter,
    "var \"number\" 0; var \"target\" 0\n"
    "macro \"put\" args target value {set \"target\" 7; target = value}\n"
    "macro \"forward\" args x {expand-macro \"put\" x 42}\n"
    "expand-macro \"forward\" number\n"
    "assert {target == 7}; id number\n", NULL, 42, 0);
  check_program(&interpreter,
    "var \"number\" 0\n"
    "macro \"make\" args target {macro \"put\" args value {target = value}}\n"
    "expand-macro \"make\" number; expand-macro \"put\" 42; id number\n", NULL, 42, 0);
  check_program(&interpreter,
    "var \"number\" 0\n"
    "macro \"make\" args target {macro \"put\" args target {target = 42}}\n"
    "expand-macro \"make\" \"ignored\"; expand-macro \"put\" number; id number\n", NULL, 42, 0);
  check_program(&interpreter,
    "arr-new \"numbers\" u32 4; str-new \"text\" 4; var \"i\" 1\n"
    "macro \"fill\" args a s index {\n"
    "  a[0] = 40; a[index] = 41; a[] {id index} = 42\n"
    "  $s[0] = 40; $s[index] = 41; $s[] {id index} = 42\n"
    "  assert {a[0] == 40}; assert {a[index] == 42}; assert {a[] {id index} == 42}\n"
    "  assert {$s[0] == 40}; assert {$s[index] == 42}; assert {$s[] {id index} == 42}\n"
    "  assert {a[] {index - 1} == 40}; assert {$s[] {index - 1} == 40}\n"
    "}\n"
    "expand-macro \"fill\" numbers text i; id numbers[i]\n", NULL, 42, 0);

  // An index parameter can also be substituted with a number, not just a name.
  check_program(&interpreter,
    "arr-new \"numbers\" u32 4; str-new \"text\" 4\n"
    "macro \"put\" args a s i {a[i] = 42; $s[i] = 42; assert {$s[i] == 42}; id a[i]}\n"
    "expand-macro \"put\" numbers text 1\n", NULL, 42, 0);
  // The original positive-mod use case must reach the assignment branch.
  check_program(&interpreter,
    "macro \"positive-mod\" args var-name var divisor {\n"
    "  rebind var-name {mod var {type i32 divisor}}\n"
    "  if {var < type i32 0} then {var = {var + type i32 divisor}}\n"
    "  rebind var-name {type u32 var}\n"
    "}\n"
    "do {local \"number\" {type i32 -81}; expand-macro \"positive-mod\" \"number\" number 123; id number}\n",
    NULL, 42, 0);

  // A quoted target is a private syntax wrapper: after expansion the exact
  // same four runtime nodes are emitted as for `(set \"number\" 42)`.
  char target_error[ERR_MSG_SIZE] = {0};
  const char *target_source =
    "macro \"put\" args target {target = 42}; expand-macro \"put\" number\n";
  assert(parse_confetti_source(&interpreter, target_source, strlen(target_source), &target_error));
  assert(interpreter.expression_count == 4);
  const Expression *target_list = &interpreter.storage.expressions[0];
  assert(target_list->kind == EXPR_LIST);
  const Expression *target_head = &interpreter.storage.expressions[target_list->first_child];
  assert(target_head->kind == EXPR_NAME);
  const Expression *target_name = &interpreter.storage.expressions[target_head->next];
  assert(target_name->kind == EXPR_STRING);
  assert(strcmp(get_expression_allocation(&interpreter, target_name->data)->data, "number") == 0);
  assert(interpreter.storage.expressions[target_name->next].kind == EXPR_U32);
  clean_expressions(&interpreter);

  // Every assignment/read spelling requires an EXPR_NAME after substitution.
  // In particular a string is not a valid name, even if it names a variable.
  const char *target_forms[] = {
    "target = 42",
    "target[0]", "target[index]", "target[] {id index}",
    "target[0] = 42", "target[index] = 42", "target[] {id index} = 42",
    "$target[0]", "$target[index]", "$target[] {id index}",
    "$target[0] = 42", "$target[index] = 42", "$target[] {id index} = 42",
  };
  const char *invalid_targets[] = { "\"number\"", "123", "{1 + 2}" };
  for (size_t form = 0; form < sizeof(target_forms) / sizeof(*target_forms); ++form) {
    for (size_t value = 0; value < sizeof(invalid_targets) / sizeof(*invalid_targets); ++value) {
      char source[512];
      // Supply the invalid target and the valid index as two block arguments.
      snprintf(source, sizeof(source),
        "macro \"bad\" args target index {%s}\nexpand-macro \"bad\" {id %s; id 0}\n",
        target_forms[form], invalid_targets[value]);
      check_failure(&interpreter, source, "expects a bare symbol name");
    }
  }
  check_failure(&interpreter, "123 = 42\n", "expects a bare symbol name");
  check_failure(&interpreter, "123[0]\n", "expects a bare symbol name");
  check_failure(&interpreter, "$123[] {id 0}\n", "expects a bare symbol name");
  check_failure(&interpreter, "\"target\" = 42\n", "expects a bare symbol name");
  check_failure(&interpreter,
    "macro \"put\" args x {x = 42}\n"
    "macro \"forward\" args x {expand-macro \"put\" x}\n"
    "expand-macro \"forward\" \"number\"\n", "expects a bare symbol name");
  check_failure(&interpreter,
    "macro \"make\" args x {macro \"put\" args {x = 42}}\n"
    "expand-macro \"make\" \"number\"; expand-macro \"put\"\n", "expects a bare symbol name");

  // Source definitions and CLI flags form one parse-local set. Earlier
  // siblings in the same normalized expression can change later conditions.
  ParseTimeDefinition debug = { .name = "DEBUG" };
  const char *defined =
    "define \"DEBUG\"\n"
    "define \"DEBUG\"\n"
    "when-not-defined \"LOCAL\" {define \"LOCAL\"}\n"
    "+ 10 {\n"
    "  when-defined \"LOCAL\" {define \"BAR\"; when-defined \"BAR\" 32}\n"
    "  when-not-defined \"DEBUG\" 100\n"
    "}\n";
  check_program(&interpreter, defined, &debug, 42, 0);
  check_program(&interpreter, defined, NULL, 42, 0);
  assert(debug.next == NULL && strcmp(debug.name, "DEBUG") == 0);

  // Explicit do blocks are single runtime expressions, with their own scope.
  // Plain conditional blocks continue to splice their children directly.
  check_program(&interpreter,
    "when-defined \"DEBUG\" do {local \"value\" 40; value + 2}\n",
    &debug, 42, 0);
  check_program(&interpreter,
    "when-not-defined \"DEBUG\" do {local \"value\" 40; value + 2}\n",
    NULL, 42, 0);
  check_program(&interpreter,
    "var \"value\" 42\n"
    "when-defined \"DEBUG\" do {local \"value\" 1; assert {value == 1}}\n"
    "id value\n", &debug, 42, 0);
  check_program(&interpreter,
    "+ 10 {when-defined \"DEBUG\" do {id 99; id 32}}\n", &debug, 42, 0);
  check_program(&interpreter,
    "+ 10 {when-defined \"DEBUG\" {id 12; id 20}}\n", &debug, 42, 0);
  check_program(&interpreter,
    "when-defined \"DEBUG\" do {}\n"
    "when-not-defined \"MISSING\" do {}\n"
    "id 42\n", &debug, 42, 0);
  check_program(&interpreter,
    "when-defined \"MISSING\" do {define \"LEAK\"; operator {foo}; assert false}\n"
    "when-not-defined \"DEBUG\" do {define \"LEAK\"; operator {foo}; assert false}\n"
    "when-not-defined \"LEAK\" 42\n", &debug, 42, 0);
  check_program(&interpreter,
    "when-defined \"DEBUG\" do {define \"INNER\"; when-defined \"INNER\" 42}\n",
    &debug, 42, 0);
  check_program(&interpreter,
    "macro \"choice-do\" args {when-defined \"LATER\" do {id 99; id 42}}\n"
    "define \"LATER\"\nexpand-macro \"choice-do\"\n", NULL, 42, 0);
  check_failure(&interpreter,
    "define \"DEBUG\"\nwhen-defined \"DEBUG\" do {operator {foo}}\n",
    "exactly one bare operator");
  check_failure(&interpreter,
    "when-not-defined \"DEBUG\" do {operator {foo}}\n", "exactly one bare operator");
  check_program(&interpreter,
    "when-defined \"BAR\" 100\nwhen-not-defined \"BAR\" 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "when-defined \"MISSING\" {define \"LEAK\"; define; id 1 + 2 * 3}\n"
    "when-not-defined \"LEAK\" 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "when-defined \"LATER\" 100\ndefine \"LATER\"\nwhen-defined \"LATER\" 42\n",
    NULL, 42, 0);
  check_program(&interpreter,
    "macro \"choose\" args {when-defined \"AFTER\" 42; when-not-defined \"AFTER\" 100}\n"
    "macro \"enable\" args flag {define flag}\n"
    "expand-macro \"enable\" \"AFTER\"\nexpand-macro \"choose\"\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"delayed\" args {define \"NOT_YET\"}\n"
    "when-not-defined \"NOT_YET\" 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"choose\" args {when-defined \"LATER\" 42; "
    "when-not-defined \"LATER\" {id 1 + 2 * 3}}\n"
    "define \"LATER\"\nexpand-macro \"choose\"\n", NULL, 42, 0);
  check_failure(&interpreter, "define\n", "parse-time string name");
  check_failure(&interpreter, "define NAME\n", "parse-time string name");
  check_failure(&interpreter, "define 42\n", "parse-time string name");
  check_failure(&interpreter, "define \"A\" \"B\" \"C\"\n", "parse-time string name");
  check_failure(&interpreter, "define \"\"\n", "nonempty");
  check_failure(&interpreter, "define \"A\\\\0B\"\n", "null bytes");
  check_failure(&interpreter, "define \"-A\"\n", "dash");
  check_failure(&interpreter, "define \"A=B\"\n", "cannot contain");
  check_failure(&interpreter, "define \"FAILED\"\ndefine\n", "parse-time string name");
  check_program(&interpreter, "when-not-defined \"FAILED\" 42\n", NULL, 42, 0);
  check_failure(&interpreter,
    "macro \"bad\" args {when-defined \"LATER\" {operator {foo}}}\n"
    "define \"LATER\"\nexpand-macro \"bad\"\n", "exactly one bare operator");
  check_failure(&interpreter,
    "when-not-defined \"OUTER\" {define \"INNER\"; when-defined \"INNER\" {operator {foo}}}\n",
    "exactly one bare operator");

  interpreter.storage.expression_capacity = 1;
  check_program(&interpreter,
    "define \"ONE\"\ndefine \"ONE\"\nwhen-defined \"ONE\" 42\n", NULL, 42, 0);
  interpreter.storage.expression_capacity = runtime_capacity;
  const char *only_defines = "define \"ONE\"\ndefine \"ONE\"\n";
  assert(parse_confetti_source(&interpreter, only_defines, strlen(only_defines), &operator_error));
  assert(interpreter.expression_count == 0);
  assert(interpreter.expression_allocation_count == 0);
  clean_expressions(&interpreter);

  const char *conditional =
    "when-defined \"DEBUG\" {macro \"choice\" args {id 41}}\n"
    "when-not-defined \"DEBUG\" {macro \"choice\" args {id 42}}\n"
    "expand-macro \"choice\"\n";
  check_program(&interpreter, conditional, &debug, 41, 0);
  check_program(&interpreter, conditional, NULL, 42, 0);
  check_program(&interpreter,
    "when-defined \"MISSING\" {\n"
    "  include \"does-not-exist.confetti\"\n"
    "  expand-macro \"unknown\"\n"
    "  id 1 + 2 * 3\n"
    "  instruction \"ignored\"\n"
    "}\n"
    "when-not-defined \"MISSING\" 42\n", NULL, 42, 0);
  check_program(&interpreter,
    "macro \"choice\" args {\n"
    "  when-defined \"DEBUG\" {id 41}\n"
    "  when-not-defined \"DEBUG\" {id 42}\n"
    "}\n"
    "expand-macro \"choice\"\n", &debug, 41, 0);
  check_program(&interpreter,
    "macro \"value\" args n {instruction \"custom\" n; id n}\n"
    "expand-macro \"value\" 123\n", NULL, 123, 1);

  char error[ERR_MSG_SIZE] = {0};
  ProgramMetadata metadata = {0};
  const char *instructions =
    "instruction \"symbols-capacity\" 4096\n"
    "instruction \"custom\" \"hello\" -7 1.5\n"
    "macro \"metadata\" args n {instruction \"generated\" n}\n"
    "expand-macro \"metadata\" 42\n"
    "id 9\n";
  assert(parse_confetti_source_with_metadata(
    &interpreter, instructions, strlen(instructions), &metadata, &error
  ));
  assert(metadata.instructions_count == 3);
  assert(interpreter.expression_count == 1); // No parse-time wrappers or templates.
  assert(interpreter.storage.expressions[0].kind == EXPR_U32);
  assert(interpreter.storage.expressions[0].data == 9);
  const ProgramInstruction *instruction = metadata.instructions;
  assert(strcmp(instruction->name, "symbols-capacity") == 0);
  assert(instruction->args->value.as.u32 == 4096);
  instruction = instruction->next;
  assert(strcmp(instruction->name, "custom") == 0);
  assert(instruction->argc == 3);
  assert(strcmp(instruction->args->value.as.string.data, "hello") == 0);
  assert(instruction->args->next->value.as.i32 == -7);
  assert(instruction->args->next->next->value.as.f32 == 1.5f);
  instruction = instruction->next;
  assert(strcmp(instruction->name, "generated") == 0);
  assert(instruction->args->value.as.u32 == 42);
  // Reparse must clear metadata, not retain old instructions.
  assert(parse_confetti_source_with_metadata(&interpreter, "id 7\n", 5, &metadata, &error));
  assert(metadata.instructions_count == 0);
  free_program_metadata(&metadata);

  check_failure(&interpreter, "expand-macro \"unknown\" 1\n", "not defined before expansion");
  // Redefinition replaces the visible macro without affecting earlier expansions.
  check_program(
    &interpreter,
    "macro \"x\" args 123\n"
    "var \"first\" {expand-macro \"x\"}\n"
    "macro \"x\" args 42\n"
    "assert {first == 123}\n"
    "expand-macro \"x\"\n",
    NULL,
    42,
    0
  );
  check_failure(&interpreter, "macro \"x\" args a a {id a}\n", "Duplicate macro parameter");
  check_failure(&interpreter, "macro \"x\" {id 1}\n", "requires an (args");
  check_failure(&interpreter, "macro x args {};\n", "resolve to a string");
  check_failure(&interpreter, "macro \"x\" args a {id a}; expand-macro \"x\"\n", "argument count mismatch");
  check_failure(&interpreter,
    "macro \"x\" args {expand-macro \"x\"}; expand-macro \"x\"\n", "Recursive macro expansion");
  check_failure(&interpreter,
    "macro \"x\" args {expand-macro \"y\"}\n"
    "macro \"y\" args {expand-macro \"x\"}\n"
    "expand-macro \"x\"\n", "Recursive macro expansion");
  check_failure(&interpreter, "when-defined DEBUG {id 1}\n", "parse-time string flag");
  check_failure(&interpreter, "instruction \"custom\" variable\n", "strings or numbers");
  check_failure(&interpreter, "instruction \"include-once\" 1\n", "takes no arguments");
  check_failure(&interpreter, "id 1\ninstruction \"include-once\"\n", "must precede source expressions");
  check_failure(&interpreter, "do {instruction \"include-once\"}\n", "must precede source expressions");
  // Grouping requires one source expression, not one emitted expression.
  // The macro contributes two top-level siblings, so the last value is 2.
  check_program(
    &interpreter,
    "macro \"two\" args {id 1; id 2}\n"
    "id {expand-macro \"two\"}\n",
    NULL,
    2,
    0
  );
  // An empty macro expansion in a grouping block contributes no argument.
  check_program(
    &interpreter,
    "macro \"none\" args {}\n"
    "+ 20 {id {expand-macro \"none\"}; 22}\n",
    NULL,
    42,
    0
  );

  check_failure(&interpreter,
    "macro \"apply\" args operation value {operation value 1}\n"
    "41 + expand-macro \"apply\"\n", "argument count mismatch");
  check_failure(&interpreter,
    "macro \"apply\" args operation value {operation value 1}\n"
    "expand-macro \"apply\" + 41\n", "argument count mismatch");
  check_failure(&interpreter,
    "macro \"answer\" args 42\n"
    "expand-macro \"answer\" + 1 == 43\n", "Mixed or unsupported infix operators");
  check_failure(&interpreter, "operator\n", "exactly one bare operator");
  check_failure(&interpreter, "operator +\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {foo}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {\"+\"}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {+ -}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {+; -}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {+ {}}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator {1 + 2}\n", "exactly one bare operator");
  check_failure(&interpreter, "operator value 1\n", "exactly one bare operator");
  check_failure(&interpreter, "42 == operator {foo}\n", "exactly one bare operator");

  // Definitions are parse-local. Repeated parsing never preserves a macro.
  const char *saved = "macro \"saved\" args {}\n";
  assert(parse_confetti_source(&interpreter, saved, strlen(saved), &error));
  check_failure(&interpreter, "expand-macro \"saved\"\n", "not defined before expansion");

  // Included definitions and metadata share the parse state. An include-once
  // file can include itself and is also skipped through a hard-link alias.
  char directory[] = "/tmp/lispico-confetti-parse-time-XXXXXX";
  assert(mkdtemp(directory) != NULL);
  char main_path[256], lib_path[256], alias_path[256], values_path[256];
  snprintf(main_path, sizeof(main_path), "%s/main.confetti", directory);
  snprintf(lib_path, sizeof(lib_path), "%s/lib.confetti", directory);
  snprintf(alias_path, sizeof(alias_path), "%s/alias.confetti", directory);
  snprintf(values_path, sizeof(values_path), "%s/values.confetti", directory);
  write_file(lib_path,
    "when-defined \"ROOT_FLAG\" {define \"CHILD_FLAG\"}\n"
    "instruction \"custom\" 3\n"
    "when-not-defined \"SKIP\" {instruction \"include-once\"}\n"
    "include \"lib.confetti\"\n"
    "macro \"value\" args n {n + 1}\n"
    "macro \"with-include\" args {include \"values.confetti\"}\n"
    "macro \"fail\" args {assert false}\n");
  assert(link(lib_path, alias_path) == 0);
  write_file(values_path, "define \"FROM_EXPANDED_INCLUDE\"\nid 41\n");
  const char *source =
    "define \"ROOT_FLAG\"\n"
    "include \"lib.confetti\"\n"
    "include \"alias.confetti\"\n"
    "expand-macro \"value\" 41\n"
    "+ 1 {expand-macro \"with-include\"}\n"
    "when-not-defined \"CHILD_FLAG\" {assert false}\n"
    "when-not-defined \"FROM_EXPANDED_INCLUDE\" {assert false}\n";
  write_file(main_path, source);
  SourceRegistry registry = { .dynamic = true };
  uint32_t id = UINT32_MAX;
  assert(register_source_file(&registry, main_path, source, strlen(source), &id));
  ParseDiagnostic diagnostic = {0};
  assert(parse_confetti_source_with_includes_diagnostic_metadata(
    &interpreter, source, strlen(source), main_path, &registry, &metadata, &error, &diagnostic
  ));
  assert(registry.count == 3); // root, lib, generated include; no skipped occurrences.
  assert(metadata.instructions_count == 2);
  check_value(&interpreter, 42);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);

  source = "include \"lib.confetti\"\nexpand-macro \"fail\"\n";
  write_file(main_path, source);
  registry = (SourceRegistry) { .dynamic = true };
  assert(register_source_file(&registry, main_path, source, strlen(source), &id));
  assert(parse_confetti_source_with_includes_diagnostic_metadata(
    &interpreter, source, strlen(source), main_path, &registry, &metadata, &error, &diagnostic
  ));
  EvalOutcome result = evaluate(&interpreter, NULL, NULL);
  assert(result.kind == EVAL_FAIL);
  const ExpressionSourceLocation *failure = get_expression_source_location(
    &interpreter, result.failure_expression_index
  );
  assert(failure != NULL);
  assert(strcmp(get_source_file(&registry, failure->source_id)->path, lib_path) == 0);
  FILE *trace = tmpfile();
  assert(trace != NULL);
  print_macro_expansion_trace(trace, &registry, result.failure_expression_index);
  rewind(trace);
  char line[512] = {0};
  assert(fgets(line, sizeof(line), trace) != NULL);
  assert(strstr(line, "Expanded from") != NULL);
  assert(strstr(line, "main.confetti:2:1") != NULL);
  fclose(trace);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);

  // With no map, the included buffer is freed before the expansion uses it.
  interpreter.storage.expression_source_locations = NULL;
  interpreter.storage.expression_source_location_capacity = 0;
  source = "include \"lib.confetti\"\nexpand-macro \"value\" 41\n";
  write_file(main_path, source);
  assert(parse_confetti_source_with_includes_diagnostic_metadata(
    &interpreter, source, strlen(source), main_path, NULL, &metadata, &error, &diagnostic
  ));
  check_value(&interpreter, 42);
  free_program_metadata(&metadata);
  clean_expressions(&interpreter);
  assert(unlink(main_path) == 0);
  assert(unlink(alias_path) == 0);
  assert(unlink(lib_path) == 0);
  assert(unlink(values_path) == 0);
  assert(rmdir(directory) == 0);
  puts("Confetti parse-time tests passed");
  return 0;
}
