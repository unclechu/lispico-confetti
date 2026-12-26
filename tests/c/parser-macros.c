#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../lispico/src/evaluate.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/source-registry.h"
#include "../../lispico/src/storage.h"

static void check_program(
  Interpreter *interpreter,
  const char *source,
  const ParseTimeDefinition *definitions,
  uint32_t expected,
  size_t instruction_count,
  bool mapped
) {
  ExpressionSourceLocation *saved_locations =
    interpreter->storage.expression_source_locations;
  uint32_t saved_capacity = interpreter->storage.expression_source_location_capacity;
  if (!mapped) {
    interpreter->storage.expression_source_locations = NULL;
    interpreter->storage.expression_source_location_capacity = 0;
  }
  SourceRegistry registry = { .dynamic = true };
  if (mapped) {
    uint32_t source_id = UINT32_MAX;
    assert(register_source_file(
      &registry,
      "macro-example.confetti",
      source,
      strlen(source),
      &source_id
    ));
    assert(source_id == 0);
  }
  char error[ERR_MSG_SIZE] = {'\0'};
  ProgramMetadata metadata = {0};
  ParseDiagnostic diagnostic = {0};
  bool success = parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    interpreter,
    source,
    strlen(source),
    NULL,
    mapped ? &registry : NULL,
    definitions,
    &metadata,
    &error,
    &diagnostic
  );
  if (!success) fprintf(stderr, "Parse failed: %s\nSource: %s\n", error, source);
  assert(success);
  assert(metadata.instructions_count == instruction_count);
  EvalOutcome result = evaluate(interpreter, NULL, NULL);
  if (result.kind != EVAL_OK)
    fprintf(stderr, "Evaluation failed: %s\nSource: %s\n", result.as.fail_msg, source);
  assert(result.kind == EVAL_OK);
  assert(result.result.kind == SYM_VARIABLE);
  assert(result.result.as.value.type == TYPE_U32);
  assert(result.result.as.value.as.u32 == expected);
  free_program_metadata(&metadata);
  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
  clean_source_registry(&registry);
  interpreter->storage.expression_source_locations = saved_locations;
  interpreter->storage.expression_source_location_capacity = saved_capacity;
}

static void check_parse_failure_impl(
  Interpreter *interpreter,
  const char *source,
  const char *expected,
  bool mapped,
  bool exact
) {
  ExpressionSourceLocation *saved_locations =
    interpreter->storage.expression_source_locations;
  uint32_t saved_capacity = interpreter->storage.expression_source_location_capacity;
  if (!mapped) {
    interpreter->storage.expression_source_locations = NULL;
    interpreter->storage.expression_source_location_capacity = 0;
  }
  SourceRegistry registry = { .dynamic = true };
  if (mapped) {
    uint32_t source_id = UINT32_MAX;
    assert(register_source_file(
      &registry,
      "macro-failure.confetti",
      source,
      strlen(source),
      &source_id
    ));
  }
  ProgramMetadata metadata = {0};
  ParseDiagnostic diagnostic = {0};
  char error[ERR_MSG_SIZE] = {'\0'};
  bool parsed = parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    interpreter,
    source,
    strlen(source),
    NULL,
    mapped ? &registry : NULL,
    NULL,
    &metadata,
    &error,
    &diagnostic
  );
  if (parsed) fprintf(stderr, "Unexpected parse success: %s\n", source);
  assert(!parsed);
  bool matches = exact ? strcmp(error, expected) == 0 : strstr(error, expected) != NULL;
  if (!matches)
    fprintf(stderr, "Source: %s\nExpected: %s\nActual: %s\n", source, expected, error);
  assert(matches);
  assert(diagnostic.has_location);
  assert(interpreter->expression_count == 0);
  assert(interpreter->expression_allocation_count == 0);
  assert(metadata.instructions_count == 0);
  assert(metadata.instructions == NULL && metadata.instructions_tail == NULL);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);
  interpreter->storage.expression_source_locations = saved_locations;
  interpreter->storage.expression_source_location_capacity = saved_capacity;
}

static void check_parse_failure(
  Interpreter *interpreter,
  const char *source,
  const char *expected,
  bool mapped
) {
  check_parse_failure_impl(interpreter, source, expected, mapped, false);
}

static void write_file(const char *path, const char *source) {
  FILE *file = fopen(path, "wb");
  assert(file != NULL);
  size_t size = strlen(source);
  assert(fwrite(source, 1, size, file) == size);
  assert(fclose(file) == 0);
}

int main(void) {
  static Expression expressions[1024] = {0};
  static ExpressionSourceLocation locations[1024] = {0};
  static ExpressionAllocation allocations[1024] = {0};
  static Symbol symbols[512] = {0};
  static EvalRuntimeAllocation runtime[512] = {0};
  static uint32_t deferred[64] = {0};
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

  // Indirect expansion differs only in how it obtains the lookup key.
  const char *indirect_source =
    "items := seq {1; seq {2; seq {seq {}; 3; seq 4}}; seq {5; seq 6}}\n"
    "direct := expand items\n"
    "indirect := expand-from {str \"it\" \"ems\"}\n"
    "macro-assert {expr-is-seq indirect}\n"
    "macro-assert {show direct == show indirect}\n"
    "macro-assert {expr-size indirect == 3}\n"
    "macro-assert {expr-is-seq {expr-get {expr-get indirect 1; 1}}}\n"
    "empty := seq {}; saved := expand-from \"empty\"\n"
    "macro-assert {expr-is-seq saved}; macro-assert {expr-size saved == 0}\n"
    "wrapped := immutable-ref \"hello\"\n"
    "alias := wrapped\n"
    "macro-assert {type-of {expand-from \"alias\"} == name}\n"
    "macro-assert {show {expand-from \"wrapped\"} == show {expand wrapped}}\n"
    "macro-assert {expr-get {expand-from \"wrapped\"; 1} == \"hello\"}\n"
    "macro \"unwrap\" var-args {arg @= macro-get-arg 0;\n"
    "  arg @= expand-from {stringify arg}; macro-assert {expr-get arg 1 == \"hello\"}}\n"
    "expand-macro \"unwrap\" wrapped\n"
    "signed := -1; float := 0.5; text := \"hi\"\n"
    "macro-assert {type-of {expand-from \"signed\"} == i32}\n"
    "macro-assert {type-of {expand-from \"float\"} == f32}\n"
    "macro-assert {type-of {expand-from \"text\"} == s}\n"
    "number := 42; key := \"number\"\n"
    "macro-assert {expand-from key == 42}\n"
    "macro-assert {kind-of \"expand-from\" == native-fn-kind}\n"
    "macro \"inspect\" var-args {macro-assert {argc == 3};\n"
    "  macro-assert {expr-is-seq {macro-get-arg 1}}}\n"
    "expand-macro \"inspect\" {macro-splice {expand-from \"items\"}}\n"
    "macro \"one\" args x {macro-assert {argc == 1}; macro-assert {expr-is-seq x}}\n"
    "expand-macro \"one\" {expand-from \"items\"}\n"
    "macro \"first\" args a b {id a}\n"
    "macro \"forward\" args xs {expand-macro \"first\" {macro-splice {expand-from \"xs\"}}}\n"
    "assert {expand-macro \"forward\" {seq {42; descend MISSING}} == 42}\n"
    "macro \"local\" args k {local-define \"number\" 40; id {expand-from k} + 2}\n"
    "assert {expand-macro \"local\" \"number\" == 42}\n"
    "calculation := {20 + 22}\n"
    "macro-assert {expand-from {str \"calcu\" \"lation\"} == 42}\n"
    "macro \"unused\" args x {42}\n"
    "assert {expand-macro \"unused\" {expand-from \"MISSING\"} == 42}\n"
    "count := 0\n"
    "macro \"key-maker\" args {define-reduced \"count\" {count + 1}; \"number\"}\n"
    "once := expand-from {expand-macro \"key-maker\"}\n"
    "macro-assert {count == 1}; macro-assert {once == 42}\n"
    "expand-from key";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(&interpreter, indirect_source, NULL, 42, 0, mapped);
    check_parse_failure(
      &interpreter,
      "expand-from",
      "expects exactly one string expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from \"x\" \"y\"",
      "expects exactly one string expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from 1",
      "expects a string key",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from {type name \"x\"}",
      "expects a string key",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from \"\"",
      "key must be nonempty",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from {str-from-chars 120 0 121}",
      "key must be nonempty",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from {str \"mis\" \"sing\"}",
      "references an undefined parse-time name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "expand-from := 1; expand-from \"x\"",
      "non-function parse-time binding",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "x := 1; bad := expand-from 1",
      "expects a string key",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"m\" var-args {42}; expand-macro \"m\" {macro-splice {expand-from \"missing\"}}",
      "undefined parse-time name",
      mapped
    );
  }

  // Reduced initializers are snapshots, including captured macro results.
  const char *reduced_source =
    "macro-assert {kind-of \"define-reduced\" == native-fn-kind}\n"
    "macro-assert {kind-of \"local-define-reduced\" == native-fn-kind}\n"
    "define \"TREE\" {20 + 22}\n"
    "define-reduced {str \"VA\" \"LUE\"; id TREE}\n"
    "macro-assert {type-of TREE == expr}\n"
    "macro-assert {type-of VALUE == u32}\n"
    "define-reduced \"NAME\" {type name \"VALUE\"}\n"
    "macro-assert {type-of NAME == name}\n"
    "macro-assert {stringify NAME == \"VALUE\"}\n"
    "define-reduced \"TEXT\" {str \"a\" \"b\"}\n"
    "define-reduced \"TEXT\" TEXT\n"
    "macro-assert {TEXT == \"ab\"}\n"
    "define \"COUNT\" 0\n"
    "macro \"compute\" {args; define-reduced \"COUNT\" {COUNT + 1}; 20 + 22}\n"
    "define-reduced \"VALUE\" {expand-macro \"compute\"}\n"
    "macro-assert {COUNT == 1}\n"
    "define \"i\" 100\n"
    "macro \"local\" {\n"
    "  args \"i\"\n"
    "  local-define-reduced \"i\" {i + 1}\n"
    "  macro-repeat 2 {local-define-reduced \"i\" {i + 1}}\n"
    "  macro-assert {i == 42}\n"
    "  macro-defer {macro-assert {i == 42}}\n"
    "  define-reduced \"REF\" {define-ref \"i\"}\n"
    "  descend i\n"
    "}\n"
    "define \"RESULT\" {expand-macro \"local\" 39}\n"
    "macro-assert {i == 100}\n"
    "macro-assert {kind-of REF == empty-kind}\n"
    "macro-assert {RESULT == VALUE}\n"
    "descend RESULT\n";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(&interpreter, reduced_source, NULL, 42, 0, mapped);
    check_parse_failure(
      &interpreter,
      "define-reduced \"X\"",
      "(define-reduced) expects",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define-reduced \"X\" 1 2",
      "(define-reduced) expects",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define-reduced 1 2",
      "string name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "local-define-reduced \"X\" 1",
      "active macro expansion",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"m\" {args; local-define-reduced \"X\"}\n"
      "expand-macro \"m\"",
      "(local-define-reduced) expects",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define-reduced \"X\" seq {id 1}",
      "not intended",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"define-reduced\" 1\n"
      "define-reduced \"X\" 2",
      "non-function parse-time binding",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"m\" {args; local-define \"local-define-reduced\" 1; local-define-reduced \"X\" 2}\n"
      "expand-macro \"m\"",
      "non-function parse-time binding",
      mapped
    );
  }

  // Captured output is owned syntax, including deferred and nested results.
  const char *capture_source =
    "macro \"empty\" {args}\n"
    "macro \"multi\" {args; id 10; macro-defer {id 30}; id 20}\n"
    "macro \"scalar\" {args; id 42}\n"
    "macro \"sum\" {args; 20 + 22}\n"
    "macro-assert {expr-is-seq {expand-macro \"empty\"}}\n"
    "macro-assert {expr-size {expand-macro \"empty\"} == 0}\n"
    "macro-assert {expr-size {expand-macro \"multi\"} == 3}\n"
    "macro-assert {== {expr-get {expand-macro \"multi\"; id 2}; id 30}}\n"
    "macro-assert {type-of {expand-macro \"scalar\"} == u32}\n"
    "macro-assert {expand-macro \"sum\" == 42}\n"
    "define \"A\" \"old\"\n"
    "macro \"mutate\" {args; define \"A\" \"new\"; id \"old\"}\n"
    "macro-assert {A == expand-macro \"mutate\"}\n"
    "macro-assert {A == \"new\"}\n"
    "define \"TREE\" {41 + 1}\n"
    "macro \"index\" {args; undefine \"TREE\"; id 1}\n"
    "define \"PART\" {expr-get TREE {expand-macro \"index\"}}\n"
    "macro-assert {PART == 41}\n"
    "macro \"raw\" {args; expr {id seq; id 1; id 2}}\n"
    "define \"RAW\" {expand-macro \"raw\"}\n"
    "macro-assert {expr-is-seq RAW == 0}\n"
    "macro-assert {expr-size RAW == 3}\n"
    "macro \"local\" {\n"
    "  args\n"
    "  local-define \"x\" {expand-macro \"sum\"}\n"
    "  macro-assert {expr-size x == 3}\n"
    "  macro-defer {macro-assert {x == 42}}\n"
    "  expand x\n"
    "}\n"
    "define \"RESULT\" {expand-macro \"local\"}\n"
    "define \"COUNT\" 0\n"
    "define \"KEY\" 42\n"
    "macro \"key\" {args; define \"COUNT\" {descend {COUNT + 1}}; str \"K\" \"EY\"}\n"
    "macro-assert {get {expand-macro \"key\"} == 42}\n"
    "macro-assert {COUNT == 1}\n"
    "descend RESULT\n";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(&interpreter, capture_source, NULL, 42, 0, mapped);
    check_parse_failure(
      &interpreter,
      "define \"X\" {expand-macro \"missing\"}",
      "not defined before expansion",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"r\" {args; local-define \"x\" {expand-macro \"r\"}}; define \"X\" "
      "{expand-macro \"r\"}",
      "Recursive macro expansion",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"f\" {args; id 1; error \"captured failure\"}; define \"X\" {expand-macro "
      "\"f\"}",
      "captured failure",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"e\" {args}; define \"X\" {expr-get {expand-macro \"e\"; id 0}}",
      "out of bounds",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"expand-macro\" 1; define \"X\" {expand-macro \"missing\"}",
      "non-function parse-time binding",
      mapped
    );
  }
  char capture_error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(
    &interpreter,
    capture_source,
    strlen(capture_source),
    &capture_error
  ));
  assert(interpreter.expression_count == 1);
  assert(interpreter.expression_allocation_count == 0);
  assert(expressions[0].kind == EXPR_U32 && expressions[0].data == 42);
  clean_expressions(&interpreter);

  // Local scopes must unwind on failure, and reference strings must survive
  // replacement and removal of the definitions they identify.
  static const struct {
    const char *source;
    const char *diagnostic;
  } local_failures[] = {
    {
      "local-define \"x\" 1",
      "requires an active macro expansion",
    },
    {
      "descend {define-ref}",
      "expects exactly one string key",
    },
    {
      "descend {define-ref 1}",
      "expects a string key",
    },
    {
      "descend {define-ref \"\"}",
      "key must be nonempty",
    },
    {
      "descend {define-ref \"missing\"}",
      "requires a visible definition",
    },
    {
      "descend {define-ref \"+\"}",
      "requires a visible definition",
    },
    {
      "macro \"m\" args {}; descend {define-ref \"m\"}",
      "requires a visible definition",
    },
    {
      "define \"x\" 1; macro \"m\" args x {descend {define-ref \"x\"}}; expand-macro "
      "\"m\" 2",
      "requires a visible definition",
    },
    {
      "macro \"m\" {args; local-define \"x\" 1 2}; expand-macro \"m\"",
      "expects a parse-time string name",
    },
    {
      "macro \"m\" {args; local-define \"x\" 1; macro-defer {error \"deferred "
      "failure\"}}; expand-macro \"m\"",
      "deferred failure",
    },
    {
      "macro \"m\" {args; local-define \"+\" 1; descend {1 + 2}}; expand-macro \"m\"",
      "Attempt to call a non-function",
    },
    {
      "macro \"m\" {args; id 1}; macro \"n\" {args; local-define \"m\" 1; expand-macro "
      "\"m\"}; expand-macro \"n\"",
      "Macro is not defined before expansion",
    },
  };
  for (int mapped = 0; mapped <= 1; mapped++) {
    for (size_t i = 0; i < (sizeof(local_failures) / sizeof(local_failures[0])); i++) {
      check_parse_failure(
        &interpreter,
        local_failures[i].source,
        local_failures[i].diagnostic,
        mapped
      );
    }
    check_program(
      &interpreter,
      "macro \"m\" args x {local-define \"copy\" x; define \"REF\" {descend {define-ref "
      "\"copy\"}}; local-define \"copy\" 42; macro-assert {get REF == 42}; define "
      "\"RESULT\" copy}; expand-macro \"m\" 1; macro-assert {kind-of REF == empty-kind}; "
      "expand RESULT",
      NULL,
      42,
      0,
      mapped
    );
  }

  // Inspection failures must roll back parser storage and leave it reusable.
  static const struct {
    const char *source;
    const char *diagnostic;
  } expression_failures[] = {
    {
      "expr-flatten-seq",
      "expects exactly one argument",
    },
    {
      "expr-flatten-seq {seq {}; seq {}}",
      "expects exactly one argument",
    },
    {
      "expr-flatten-seq 42",
      "expects an expr operand",
    },
    {
      "expr-flatten-seq missing",
      "name is not defined",
    },
    {
      "define \"expr-flatten-seq\" 1; expr-flatten-seq {seq {}}",
      "Attempt to call a non-function",
    },
    {
      "descend {expr-size {expr-flatten-seq 1}}",
      "expects an expr operand",
    },
    {
      "expr-get {1 + 2}",
      "expects exactly two arguments",
    },
    {
      "expr-get {1 + 2; id 0; id 1}",
      "expects exactly two arguments",
    },
    {
      "expr-get {1 + 2; id 3}",
      "index is out of bounds",
    },
    {
      "define \"EMPTY\" seq {}; expr-get EMPTY 0",
      "index is out of bounds",
    },
    {
      "expr-get {1 + 2; id 4294967295}",
      "index is out of bounds",
    },
    {
      "expr-get {1 + 2; id -1}",
      "index must be u32",
    },
    {
      "expr-get {1 + 2; id 1.0}",
      "index must be u32",
    },
    {
      "expr-get {1 + 2; \"1\"}",
      "index must be u32",
    },
    {
      "expr-get 123 0",
      "expects an expr operand",
    },
    {
      "descend {expr-size 123}",
      "expects an expr operand",
    },
    {
      "descend {expr-is-seq \"x\"}",
      "expects an expr operand",
    },
    {
      "descend {expr-size}",
      "expects exactly one argument",
    },
    {
      "descend {expr-is-seq {seq {}; seq {}}}",
      "expects exactly one argument",
    },
    {
      "descend {expr-size missing}",
      "name is not defined",
    },
    {
      "descend {expr-size {operator {+}}}",
      "can’t inspect parse-time function",
    },
    {
      "macro \"m\" args seq {}; descend {expr-is-seq m}",
      "can’t inspect bound macro",
    },
    {
      "define \"expr-get\" 1; expr-get {1 + 2; id 0}",
      "Attempt to call a non-function",
    },
    {
      "define \"expr-size\" 1; descend {expr-size {1 + 2}}",
      "Attempt to call a non-function",
    },
    {
      "define \"expr-is-seq\" 1; descend {expr-is-seq {seq {}}}",
      "Attempt to call a non-function",
    },
  };
  for (int mapped = 0; mapped <= 1; mapped++) {
    for (
      size_t i = 0;
      i < (sizeof(expression_failures) / sizeof(expression_failures[0]));
      i++
    ) {
      check_parse_failure(
        &interpreter,
        expression_failures[i].source,
        expression_failures[i].diagnostic,
        mapped
      );
    }
    // A selected expression is owned independently of its source definition.
    check_program(
      &interpreter,
      "define \"TREE\" {1 + {6 * 7}}; "
      "define \"PART\" {expr-get TREE 2}; "
      "undefine \"TREE\"; expand PART",
      NULL,
      42,
      0,
      mapped
    );
  }

  // Flattened syntax owns its tree and preserves the caller’s argument environment.
  for (int mapped = 0; mapped <= 1; mapped++) {
    check_program(
      &interpreter,
      "define \"TREE\" {+ {id 1; seq {2; seq {3; 4}}}}; "
      "define \"FLAT\" {expr-flatten-seq TREE}; "
      "macro-assert {expr-size TREE == 3}; "
      "macro-assert {expr-size FLAT == 5}; "
      "macro \"flatten\" args x {local-define \"flat\" {expr-flatten-seq x}; expand flat}; "
      "undefine \"TREE\"; + {expand FLAT; expand-macro \"flatten\" {seq {10; seq {20; 2}}}}",
      NULL,
      42,
      0,
      mapped
    );
  }

  // Restricted string operations must reject invalid bytes, types, arity
  // and ranges. The failure helper also checks parser cleanup and reuse.
  static const struct {
    const char *source;
    const char *diagnostic;
  } string_failures[] = {
    {
      "descend {str-from-chars 65 256}",
      "out of range",
    },
    {
      "descend {str-from-chars 4294967295}",
      "out of range",
    },
    {
      "descend {str-from-chars 65 -1}",
      "u32 bytes",
    },
    {
      "descend {str-from-chars 65 1.0}",
      "u32 bytes",
    },
    {
      "descend {str-from-chars {id 65; str \"x\" \"y\"}}",
      "u32 bytes",
    },
    {
      "descend {str-from-chars {id 65; println \"no\"}}",
      "parse-time",
    },
    {
      "descend {str-slice \"abc\" 3 1}",
      "out of bounds",
    },
    {
      "descend {str-slice \"abc\" 4 0}",
      "out of bounds",
    },
    {
      "descend {str-slice \"abc\" 4294967295 4294967295}",
      "out of bounds",
    },
    {
      "descend {str-slice \"abc\" 1 4294967295}",
      "out of bounds",
    },
    {
      "descend {str-slice \"abc\" -1 0}",
      "u32 starting index",
    },
    {
      "descend {str-slice \"abc\" 0 1.0}",
      "u32 length",
    },
    {
      "descend {str-slice 123 0 1}",
      "expects a string",
    },
    {
      "descend {str-slice \"abc\" 1}",
      "expects exactly 3",
    },
    {
      "descend {str-slice \"abc\" 1 1 1}",
      "expects exactly 3",
    },
    {
      "descend {str-take \"abc\" 4}",
      "out of bounds",
    },
    {
      "descend {str-take \"abc\" -1}",
      "u32 byte count",
    },
    {
      "descend {str-take 123 1}",
      "expects a string",
    },
    {
      "descend {str-take \"abc\"}",
      "expects exactly 2",
    },
    {
      "descend {str-take \"abc\" 1 2}",
      "expects exactly 2",
    },
    {
      "descend {str-drop \"abc\" 4}",
      "out of bounds",
    },
    {
      "descend {str-drop \"abc\" 1.0}",
      "u32 byte count",
    },
    {
      "descend {str-drop 123 0}",
      "expects a string",
    },
    {
      "descend {str-drop \"abc\"}",
      "expects exactly 2",
    },
    {
      "descend {str-drop \"abc\" 1 2}",
      "expects exactly 2",
    },
    {
      "descend {str-slice {str \"a\" \"b\"; id 1; id 2}}",
      "out of bounds",
    },
  };
  for (int mapped = 0; mapped <= 1; ++mapped) {
    for (size_t i = 0; i < (sizeof(string_failures) / sizeof(string_failures[0])); ++i) {
      check_parse_failure(
        &interpreter,
        string_failures[i].source,
        string_failures[i].diagnostic,
        mapped
      );
    }
  }

  // Block-supplied names and forwarded actual arguments use the same restricted
  // evaluator as direct calls. The excluded body is not evaluated.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "define {str \"K\" \"EY\"; \"foo-bar\"}; "
      "macro {str \"foo\" \"-bar\"; args \"a\" \"b\" \"c\"; a + b + c}; "
      "macro \"generate\" args suffix {"
      "macro {str \"generated-\" suffix; args \"x\"; id x}}; "
      "expand-macro \"generate\" \"name\"; "
      "macro \"forward\" var-args target {"
      "when-defined {str \"K\" \"EY\"; expand-macro target {10; macro-get-arg 1; 2}}}; "
      "when-not-defined {str \"K\" \"EY\"; error \"excluded\"}; "
      "when-defined {str \"NO\" \"NE\"; include {println \"unreached\"}}; "
      "assert {expand-macro \"forward\" KEY {10 + 20} == 42}; "
      "undefine {str \"K\" \"EY\"}; "
      "when-not-defined {str \"K\" \"EY\"; "
      "expand-macro {str \"generated-\" \"name\"; 42}}",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(&interpreter, "macro {str \"\" \"\"; args}", "nonempty", mapped);
    check_parse_failure(&interpreter, "expand-macro {str \"x\" \"\\\\0\"}", "null bytes", mapped);
    check_parse_failure(&interpreter, "when-defined 123 {id 1}", "parse-time string", mapped);
    check_parse_failure(&interpreter, "macro {type name \"x\"; args}", "string", mapped);
    check_parse_failure(&interpreter, "expand-macro {println \"x\"}", "string", mapped);
    check_program(
      &interpreter,
      "macro \"x\" args 1; macro {str \"\" \"x\"; args; 42}; expand-macro \"x\"",
      NULL,
      42,
      0,
      mapped
    );
  }

  // A successful parse-time assertion leaves neither its condition nor its
  // diagnostic fragments in the runtime expression table.
  const char *assertion_source = "macro-assert {1; str \"unused\"}; 42";
  char assertion_error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(
    &interpreter,
    assertion_source,
    strlen(assertion_source),
    &assertion_error
  ));
  assert(interpreter.expression_count == 1);
  assert(interpreter.expression_allocation_count == 0);
  assert(expressions[0].kind == EXPR_U32);
  assert(expressions[0].data == 42);
  assert(expressions[0].first_child == EXPR_NONE);
  assert(expressions[0].next == EXPR_NONE);
  clean_expressions(&interpreter);

  // Variadic macro arguments are raw caller syntax. Indexed access may emit
  // that syntax directly or resolve it inside a restricted expression.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "macro \"sum\" var-args first {\n"
      "  macro-assert {argc == 3}\n"
      "  expr {\n"
      "    operator {+}\n"
      "    id first\n"
      "    define \"i\" 1\n"
      "    macro-while i < argc seq {\n"
      "      macro-get-arg i\n"
      "      define \"i\" {descend {i + 1}}\n"
      "    }\n"
      "    undefine \"i\"\n"
      "  }\n"
      "}\n"
      "expand-macro \"sum\" {10; 10 + 20; 2}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"count\" var-args {descend argc}\n"
      "expr {operator {+}; expand-macro \"count\"; expand-macro \"count\" 1 2 3; 39}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"inspect\" var-args {\n"
      "  macro-assert {stringify {macro-get-arg 0} == \"0x2A\"}\n"
      "  macro-assert {type-of {macro-get-arg 0} == u32}\n"
      "  macro-assert {type-of {macro-get-arg 1} != u32}\n"
      "  macro-assert {get \"argc\" == 2}\n"
      "  descend {macro-get-arg 0 + 0}\n"
      "}\n"
      "expand-macro \"inspect\" {0x2A; println \"not evaluated\"}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"inner\" var-args {\n"
      "  macro-assert {argc == 1}\n"
      "  macro-get-arg 0\n"
      "}\n"
      "macro \"outer\" var-args {\n"
      "  macro-assert {argc == 2}\n"
      "  expand-macro \"inner\" {macro-get-arg {argc - 1}}\n"
      "}\n"
      "expand-macro \"outer\" {error \"unused\"; 20 + 22}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"inner\" args x {descend {x + argc}}\n"
      "macro \"outer\" var-args {\n"
      "  expand-macro \"inner\" {macro-get-arg {argc - 1}}\n"
      "}\n"
      "expand-macro \"outer\" 0 41",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"deferred\" var-args {\n"
      "  macro-defer {macro-get-arg {argc - 1}}\n"
      "  macro-get-arg 0\n"
      "}\n"
      "expr {operator {+}; expand-macro \"deferred\" 10 32}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"generate\" var-args {\n"
      "  macro \"inner\" var-args x {\n"
      "    macro-assert {argc == 2}\n"
      "    x + {macro-get-arg 1}\n"
      "  }\n"
      "}\n"
      "expand-macro \"generate\" 1 2 3\n"
      "expand-macro \"inner\" 20 22",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"generate\" args x {\n"
      "  macro \"inner\" var-args {x + {macro-get-arg 0}}\n"
      "}\n"
      "macro \"outer\" var-args {expand-macro \"generate\" {macro-get-arg 0}}\n"
      "expand-macro \"outer\" 20\n"
      "expand-macro \"inner\" 22",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "define \"argc\" 99\n"
      "var \"argc\" 40\n"
      "macro \"count\" args x {\n"
      "  macro-assert {argc == 1}\n"
      "  expr {operator {+}; id argc; descend argc; id x}\n"
      "}\n"
      "expand-macro \"count\" 1",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"shadow\" var-args argc {\n"
      "  macro-assert {argc == 40}\n"
      "  argc + {macro-get-arg 1}\n"
      "}\n"
      "expand-macro \"shadow\" 40 2",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"count\" var-args {\n"
      "  macro-assert {argc == 1}\n"
      "  define \"argc\" 42\n"
      "  macro-assert {argc == 42}\n"
      "  undefine \"argc\"\n"
      "  expr {operator {+}; descend argc; macro-get-arg 0}\n"
      "}\n"
      "expand-macro \"count\" 41",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"apply\" var-args {\n"
      "  expr {macro-get-arg 0; macro-get-arg 1; macro-get-arg 2}\n"
      "}\n"
      "expand-macro \"apply\" {operator {+}; 20; 22}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pick\" var-args {macro-get-arg 0}\n"
      "expand-macro \"pick\" 42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"skip\" var-args {\n"
      "  macro-if false {macro-get-arg 100}\n"
      "  macro-repeat 0 {macro-get-arg 100}\n"
      "  42\n"
      "}\n"
      "expand-macro \"skip\"",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pick\" var-args {macro-get-arg {argc - 1}}\n"
      "expand-macro \"pick\" 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 "
      "0 0 0 0 0 0 0 0 0 0 0 0 0 0 42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"splice\" var-args {macro-assert {argc == 1}; macro-get-arg 0}; "
      "expr {operator {+}; expand-macro \"splice\" {seq {20; 22}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pick\" var-args {macro-get-arg {macro-get-arg 0}}; "
      "expand-macro \"pick\" 1 42",
      NULL,
      42,
      0,
      mapped
    );
    // Explicit argument splicing precedes arity checks and preserves caller scope.
    check_program(
      &interpreter,
      "XS := seq {10; 20}\n"
      "macro \"sum\" args a b c d {macro-assert {argc == 4}; expr "
      "{operator {+}; id a; id b; macro-get-arg 2; id d}}\n"
      "expand-macro \"sum\" 1 {macro-splice XS; macro-splice {seq {11}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pair\" args a b {a + macro-get-arg 1}\n"
      "macro \"outer\" args x {expand-macro \"pair\" {macro-splice {seq {id "
      "x; x + 2}}}}\n"
      "expand-macro \"outer\" 20",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pair\" args a b {a + b}\n"
      "macro \"forward\" args xs {expand-macro \"pair\" {macro-splice xs}}\n"
      "expand-macro \"forward\" {seq {20; 22}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pair\" args a b {a + b}\n"
      "macro \"forward\" var-args {expand-macro \"pair\" {macro-splice "
      "{macro-get-arg 0}}}\n"
      "expand-macro \"forward\" {seq {20; 22}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"ignore\" args a b {id a}\n"
      "expand-macro \"ignore\" {macro-splice {seq {42; descend "
      "UNDEFINED}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"none\" args {descend {argc + 42}}\n"
      "expand-macro \"none\" {macro-splice {seq {}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "XS := seq {seq {20; 22}}\n"
      "macro \"sum\" args x {macro-assert {argc == 1}; expr {operator {+};"
      " id x}}\n"
      "expand-macro \"sum\" {macro-splice XS}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "XS := seq {seq {20; 22}}\n"
      "macro \"sum\" args a b {a + b}\n"
      "expand-macro \"sum\" {macro-splice {expr-flatten-seq XS}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"make\" args {20; 22}\n"
      "macro \"sum\" args a b {a + b}\n"
      "expand-macro \"sum\" {macro-splice {expand-macro \"make\"}}",
      NULL,
      42,
      0,
      mapped
    );
    // Stored names must not capture the receiving macro’s formal parameter.
    check_program(
      &interpreter,
      "XS := seq {id x; 22}\n"
      "var \"x\" 20\n"
      "macro \"sum\" args x a b {a + b}\n"
      "expand-macro \"sum\" 999 {macro-splice XS}",
      NULL,
      42,
      0,
      mapped
    );
    // Capture may retire the already selected callee while supplying its actuals.
    check_program(
      &interpreter,
      "macro \"pair\" args a b {a + b}\n"
      "macro \"replace\" args {macro \"pair\" args a b {100}; 20; 22}\n"
      "assert {expand-macro \"pair\" {macro-splice {expand-macro \"replace\"}} == 42}\n"
      "assert {expand-macro \"pair\" 20 22 == 100}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pair\" args a b {a + b}\n"
      "macro \"outer\" args x {\n"
      "  macro \"inner\" args y {\n"
      "    expand-macro \"pair\" {macro-splice {seq {id x; id y}}}\n"
      "  }\n"
      "}\n"
      "expand-macro \"outer\" 20\n"
      "expand-macro \"inner\" 22",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"later\" args x {macro-defer {x + macro-get-arg 0}}\n"
      "expand-macro \"later\" {macro-splice {seq {21}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {42}\n"
      "expand-macro \"x\" {macro-splice MISSING}",
      "name is not defined",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {42}\n"
      "define \"macro-splice\" 1\n"
      "expand-macro \"x\" {macro-splice {seq {1}}}",
      "non-function parse-time binding",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-splice {seq {1}}",
      "requires a direct (expand-macro) argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {42}\n"
      "expand-macro \"x\" {macro-splice}",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {42}\n"
      "expand-macro \"x\" {macro-splice 1 2}",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {42}\n"
      "expand-macro \"x\" {macro-splice 1}",
      "expects a structural seq operand",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {42}\n"
      "expand-macro \"x\" {macro-splice {1 + 2}}",
      "expects a structural seq operand",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" args a {id a}\n"
      "expand-macro \"x\" {macro-splice {seq {1; 2}}}",
      "Macro argument count mismatch",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args a {id a}\n"
      "expand-macro \"x\" {macro-splice {seq {}}}",
      "Macro argument count mismatch",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-get-arg 0",
      "requires an active macro expansion",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {macro-get-arg 0}",
      "requires an active macro expansion",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args a b {id a}; expand-macro \"x\" 1",
      "argument count mismatch",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args a a {id a}",
      "Duplicate macro parameter",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {macro-get-arg}; expand-macro \"x\"",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {macro-get-arg 0 1}; expand-macro \"x\" 1",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {macro-get-arg -1}; expand-macro \"x\" 1",
      "index must be u32",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {macro-get-arg 0.0}; expand-macro \"x\" 1",
      "index must be u32",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {macro-get-arg 1}; expand-macro \"x\" 1",
      "out of bounds",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {descend {macro-get-arg 0}}; expand-macro \"x\" "
      "{println \"no\"}",
      "parse-time",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"x\" var-args {macro-get-arg 0}; expand-macro \"x\"",
      "out of bounds",
      mapped
    );
  }

  // Restricted names do not reserve ordinary runtime call heads. The two
  // environments have independent values even when their names are identical.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "define \"shared\" 123\n"
      "var \"shared\" 456\n"
      "assert {get \"shared\" == 456}\n"
      "assert {descend {get \"shared\"} == 123}\n"
      "assert {show 1_000 == \"SYM_VARIABLE(TYPE_U32(1000))\"}\n"
      "assert {descend {show 1_000} == \"TYPE_U32(1_000)\"}\n"
      "assert {str {\"runtime\"; type s shared} == \"runtime456\"}\n"
      "macro-assert {str {\"parse\"; type s shared} == \"parse123\"}\n"
      "fn \"is-defined\" {7}\n"
      "assert {id {is-defined} == 7}\n"
      "assert {descend {kind-of \"shared\" != empty-kind}}\n"
      "fn \"macro-type\" {8}\n"
      "assert {id {macro-type} == 8}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
  }

  // Old value-function spellings are not aliases in parse-time expressions.
  static const char *const removed_functions[] = {
    "type-is",
    "type-is-not",
    "is-defined",
    "not-defined",
    "macro-get",
    "macro-is-defined",
    "macro-not-defined",
    "macro-type",
    "macro-bit-cast",
    "macro-type-is",
    "macro-type-is-not",
    "macro-stringify",
    "macro-show",
    "macro-str",
    "macro-str-len",
    "macro-str-size",
    "macro-str-char",
    "macro-env-var-has",
    "macro-env-var-read",
    "env-var-has",
    "env-var-read",
  };
  for (size_t i = 0; i < sizeof(removed_functions) / sizeof(*removed_functions); ++i) {
    char source[128] = {0};
    snprintf(source, sizeof(source), "descend {%s 1}", removed_functions[i]);
    for (int mapped = 0; mapped <= 1; ++mapped) {
      check_parse_failure(&interpreter, source, "Unsupported parse-time expression", mapped);
    }
  }

  // The condition and excluded branch must not occupy runtime slots.
  const char *conditional_source =
    "macro-if false {error \"excluded\"}; "
    "macro-if {true || get \"missing\"} seq {1; 2} else {error}; "
    "macro-if false seq {99; 100} else macro-if true then {3}";
  assert(parse_confetti_source(
    &interpreter,
    conditional_source,
    strlen(conditional_source),
    &assertion_error
  ));
  assert(interpreter.expression_count == 3);
  assert(interpreter.expression_allocation_count == 0);
  uint32_t conditional_index = 0;
  for (uint32_t expected = 1; expected <= 3; ++expected) {
    assert(conditional_index != EXPR_NONE);
    assert(expressions[conditional_index].kind == EXPR_U32);
    assert(expressions[conditional_index].data == expected);
    assert(expressions[conditional_index].first_child == EXPR_NONE);
    conditional_index = expressions[conditional_index].next;
  }
  assert(conditional_index == EXPR_NONE);
  clean_expressions(&interpreter);

  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "macro-if true seq {instruction \"include-once\"; define \"FLAG\" 20} "
      "else {error \"excluded\"}; macro-if false seq {undefine \"FLAG\"; "
      "include \"missing.confetti\"; instruction \"ignored\"}; "
      "+ 1 {macro-if {FLAG == 20} then {seq {20; 21}} else {error}}",
      NULL,
      42,
      1,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"choose\" args x {macro-if {type-of x == u32} seq {define \"TEMP\" {descend x}; "
      "macro-defer {macro-if {TEMP == 40} seq {descend TEMP; undefine \"TEMP\"} "
      "else {error \"late\"}}; 2} else {macro-defer {error \"excluded\"}}}; "
      "+ {expand-macro \"choose\" 40}; macro-assert {kind-of \"TEMP\" == empty-kind}",
      NULL,
      42,
      0,
      mapped
    );
    // An implicit `then` accepts the same source expression and may splice
    // several runtime siblings, including through an else-macro-if chain.
    check_program(
      &interpreter,
      "macro \"pair\" args seq {20; 21}; "
      "+ 1 {macro-if 10 > 2 {expand-macro \"pair\"} else {error}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro-if false {error} else macro-if 10 > 2 {42} else {error}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro-if true {42} else macro-if 1 + 2 * 3 {error}",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if true {1; 2}",
      "Block contains multiple expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if true {}",
      "Empty expression block",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if then {42}",
      "requires a condition",
      mapped
    );
    check_program(
      &interpreter,
      "+ 1 {macro-if true do {100; 41} else seq {99; 100}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro-if false then {error}; instruction \"include-once\"; 42",
      NULL,
      42,
      1,
      mapped
    );
    // Normalization errors inside excluded branches and later conditions are
    // deferred, but an explicitly single-expression block still has one item.
    check_program(
      &interpreter,
      "macro-if true then {42} else macro-if {1 + 2 * 3} then {error} "
      "else {1 + 2 * 3}",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if {id true}",
      "requires a branch block",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if true then {1; 2}",
      "Block contains multiple expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if true then {42} else {}",
      "Empty expression block",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if \"text\" then {42}",
      "condition must be a numeric value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if {println \"a\"} then {42}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if true seq {1; instruction \"include-once\"}",
      "must precede source expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-if true then {1}; instruction \"include-once\"",
      "must precede source expressions",
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "macro-if true seq {instruction \"partial\"; \"owned\"; error \"selected\"} "
      "else {error \"excluded\"}",
      "selected",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "if false then {macro-if true then {error \"parse time\"}}",
      "parse time",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro-if true seq {error \"first\"; 1 + 2 * 3}",
      "first",
      mapped,
      true
    );
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  // Only the six emitted literals survive; loop control operands and
  // definition updates must not occupy runtime expression slots.
  const char *loop_source =
    "define \"i\" 1; macro-repeat 2 seq {descend i; define \"i\" {descend {i + 1}}; "
    "descend i; define \"i\" {descend {i + 1}}}; "
    "macro-while i <= 6 seq {descend i; define \"i\" {descend {i + 1}}}";
  assert(parse_confetti_source(
    &interpreter,
    loop_source,
    strlen(loop_source),
    &assertion_error
  ));
  assert(interpreter.expression_count == 6);
  assert(interpreter.expression_allocation_count == 0);
  uint32_t loop_index = 0;
  for (uint32_t expected = 1; expected <= 6; ++expected) {
    assert(loop_index != EXPR_NONE);
    assert(expressions[loop_index].kind == EXPR_U32);
    assert(expressions[loop_index].data == expected);
    assert(expressions[loop_index].first_child == EXPR_NONE);
    loop_index = expressions[loop_index].next;
  }
  assert(loop_index == EXPR_NONE);
  clean_expressions(&interpreter);

  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "define \"n\" 3; 30 + {macro-repeat n seq {descend n; define \"n\" {descend {n + 1}}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "define \"i\" 0; macro-repeat 5000 {define \"i\" {descend {i + 1}}}; macro-assert {i == "
      "5000}; 42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "define \"i\" 0; 30 + {macro-repeat 2 seq {macro-while i < 3 seq {2; define \"i\" "
      "{descend {i + 1}}}; define \"i\" 0}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro-repeat 0 seq {error \"unreached\"; include \"missing.confetti\"}; "
      "macro-while false {error \"unreached\"}; instruction \"include-once\"; 42",
      NULL,
      42,
      1,
      mapped
    );
    check_program(
      &interpreter,
      "macro-repeat 3 seq {}; macro-while 0.0 seq {}; macro-repeat 1 then {instruction "
      "\"include-once\"}; 42",
      NULL,
      42,
      1,
      mapped
    );
    check_program(
      &interpreter,
      "2 + {macro-repeat 2 do {100; 20}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"loop\" args n {macro-defer {undefine \"i\"}; define \"i\" 0; macro-repeat "
      "n seq {macro-defer {descend i}; descend i; define \"i\" {descend {i + 1}}}}; 30 + "
      "{expand-macro \"loop\" 3}; macro-assert {kind-of \"i\" == empty-kind}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "define \"cond\" -1; macro-while cond {define \"cond\" 0}; define \"cond\" 0.5; "
      "macro-while {id cond} then {define \"cond\" 0.0}; 42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "define \"i\" 0; macro-while i < 2 seq {macro-if i == 1 {42}; define \"i\" {descend {i + 1}}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pair\" args seq {10; 11}; + {macro-repeat {1 + 1} then {expand-macro "
      "\"pair\"}}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro-repeat 0 seq {1 + 2 * 3}; macro-while false {1 + 2 * 3}; 42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat 1",
      "requires a branch block",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-while true",
      "requires a branch block",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat -1 {42}",
      "count must be a u32 value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat 1.0 {42}",
      "count must be a u32 value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat \"1\" {42}",
      "count must be a u32 value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-while \"1\" {42}",
      "condition must be a numeric value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"cond\" {descend true}; macro-while cond {define \"cond\" \"invalid\"}",
      "condition must be a numeric value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat 1025 {1}",
      "Expression capacity exceeded",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat 1 {1}; instruction \"include-once\"",
      "must precede source expressions",
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "define \"i\" 0; macro-repeat 3 seq {define \"i\" {descend {i + 1}}; macro-if i == 2 {error "
      "\"later iteration\"}}; error \"after loop\"",
      "later iteration",
      mapped,
      true
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat 1 {1; 2}",
      "Block contains multiple expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-while false {}",
      "Empty expression block",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-repeat {1 + 1}",
      "requires a branch block",
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "macro-repeat 1 seq {error \"first\"; 1 + 2 * 3}",
      "first",
      mapped,
      true
    );
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  // Every deferred block is one LIFO entry. Its children retain source order,
  // and only the five emitted literals occupy runtime expression slots.
  const char *defer_source =
    "macro \"ordered\" args {macro-defer {4; 5}; macro-defer {2; 3}; macro-defer {}; 1}; "
    "expand-macro \"ordered\"";
  assert(parse_confetti_source(
    &interpreter, defer_source, strlen(defer_source), &assertion_error
  ));
  assert(interpreter.expression_count == 5);
  assert(interpreter.expression_allocation_count == 0);
  uint32_t deferred_index = 0;
  for (uint32_t expected = 1; expected <= 5; ++expected) {
    assert(deferred_index != EXPR_NONE);
    assert(expressions[deferred_index].kind == EXPR_U32);
    assert(expressions[deferred_index].data == expected);
    assert(expressions[deferred_index].first_child == EXPR_NONE);
    deferred_index = expressions[deferred_index].next;
  }
  assert(deferred_index == EXPR_NONE);
  clean_expressions(&interpreter);

  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "macro \"inner\" args key {macro-defer {undefine key}; "
      "macro-defer {descend {get key}}; define {id key; 20}; 1}; "
      "macro \"outer\" args x {define \"TEMP\" {descend x}; "
      "macro-defer {undefine \"TEMP\"}; macro-defer {descend TEMP}; "
      "expand-macro \"inner\" \"OTHER\"; "
      "macro-assert {kind-of \"OTHER\" == empty-kind}; define \"TEMP\" 21}; "
      "+ {expand-macro \"outer\" 100}; macro-assert {kind-of \"TEMP\" == empty-kind}",
      NULL,
      42,
      0,
      mapped
    );
    // An authored deferred operand retains its macro’s binding environment.
    check_program(
      &interpreter,
      "macro \"identity\" args value {id value; 2}; "
      "macro \"outer\" args x {macro-defer {descend x}; expand-macro \"identity\" {seq {}}; 3}; "
      "+ {expand-macro \"outer\" 37}",
      NULL,
      42,
      0,
      mapped
    );
    // An ordinary list does not own defers. The deferred result is appended
    // outside that list; a nested invocation during cleanup owns its own stack.
    check_program(
      &interpreter,
      "macro \"inner\" args {macro-defer 30; 10}; "
      "macro \"outer\" args {do {macro-defer {expand-macro \"inner\"}; 2}}; "
      "+ {expand-macro \"outer\"}",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"skip\" args {when-defined \"NEVER\" {macro-defer {error}}; "
      "macro-defer {descend late}; define \"late\" 42}; expand-macro \"skip\"",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(&interpreter, "macro-defer 1", "active macro expansion", mapped);
    check_parse_failure(
      &interpreter,
      "macro \"bad\" args {macro-defer {error \"deferred\"}; error \"body\"}; "
      "expand-macro \"bad\"",
      "body",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"bad\" args {macro-defer {error \"older\"}; "
      "macro-defer {error \"newer\"; error \"later\"}}; expand-macro \"bad\"",
      "newer",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"bad\" args {macro-defer {macro-defer 1}}; expand-macro \"bad\"",
      "cannot register while the macro is exiting",
      mapped
    );
  }

  // Splice raw actual arguments only when substituted, preserving bindings.
  // Definitions and instructions within a splice take effect in source order.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "macro \"splice\" args value seq {seq {}; id value; 2}; "
      "macro \"forward\" args value seq {expand-macro \"splice\" value}; "
      "macro \"apply\" args operation {operation 3 4}; "
      "macro \"identity\" args value {id value}; "
      "seq {define \"SEQ_TEST\"; instruction \"first\"; "
      "when-defined \"SEQ_TEST\" seq {instruction \"second\"}; "
      "when-not-defined \"SEQ_TEST\" seq {error \"unselected\"}}; "
      "+ 1 {expand-macro \"forward\" 10; expand-macro \"apply\" seq; "
      "expand-macro \"identity\" {seq {20; 2}}; seq {}}",
      NULL,
      42,
      2,
      mapped
    );
    // A single source expression in a grouping block may expand to any
    // number of siblings. An empty expansion is not an implicit `do`.
    check_program(
      &interpreter,
      "1 + {seq {2; 3}} + {seq {}} + 36",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro \"pair\" args seq {20; 21}; 1 + {expand-macro \"pair\"}",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "seq {instruction \"partial\"; \"allocated\"; "
      "macro \"abort\" args seq {seq {error \"splice failure\"}}; expand-macro \"abort\"}",
      "splice failure",
      mapped,
      true
    );
    // A transparent wrapper cannot make a late include-once declaration valid.
    check_parse_failure(
      &interpreter,
      "seq {1; instruction \"include-once\"}",
      "must precede source expressions",
      mapped
    );
    // Keep source-level grouping restrictions even though emitted arity is free.
    check_parse_failure(
      &interpreter,
      "id {1; 2}",
      "Block contains multiple expressions",
      mapped
    );
    // A failed splice must leave the interpreter available for another parse.
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  const char *basic =
    "macro \"foo\" args \"a\" \"b\" {* a 2; * b 4; + a 5}; + 10 {expand-macro \"foo\" 20 30}";
  check_program(&interpreter, basic, NULL, 195, 0, true);
  check_program(&interpreter, basic, NULL, 195, 0, false);

  check_program(
    &interpreter,
    "macro \"twice\" args \"x\" {+ x x}; expand-macro \"twice\" {+ 2 3}",
    NULL,
    10,
    0,
    true
  );
  check_program(
    &interpreter,
    "macro \"zero\" args {}; + 10 {expand-macro \"zero\"; id 20}",
    NULL,
    30,
    0,
    true
  );
  check_program(
    &interpreter,
    "macro \"nested\" args \"n\" {expand-macro \"plus\" n}; "
    "macro \"plus\" args \"v\" {+ v 10}; "
    "expand-macro \"nested\" 32",
    NULL,
    42,
    0,
    true
  );
  check_program(
    &interpreter,
    "macro \"outer\" args \"x\" {expand-macro \"inner\" x}; "
    "macro \"inner\" args \"x\" {+ x 2}; "
    "expand-macro \"outer\" 40",
    NULL,
    42,
    0,
    true
  );
  check_program(
    &interpreter,
    "macro \"operator\" args \"f\" \"x\" {f x 1}; expand-macro \"operator\" {operator {+}; id 41}",
    NULL,
    42,
    0,
    false
  );

  check_program(
    &interpreter,
    "macro \"one\" args \"x\" {+ x 1}; expand-macro \"one\" {40 + 1}",
    NULL,
    42,
    0,
    true
  );
  check_program(
    &interpreter,
    "macro \"generate\" args \"n\" {macro \"inner\" args \"x\" {+ x n}; "
    "expand-macro \"inner\" 12}; "
    "expand-macro \"generate\" 30",
    NULL,
    42,
    0,
    true
  );
  check_program(
    &interpreter,
    "macro \"make\" args \"x\" {macro \"inner\" args \"x\" {+ x 2}}; "
    "expand-macro \"make\" 999; "
    "expand-macro \"inner\" 40",
    NULL,
    42,
    0,
    true
  );

  // Duplicate host flags must all be masked without changing the borrowed list.
  char host_name[] = "DEBUG";
  ParseTimeDefinition other = { .name = "OTHER" };
  ParseTimeDefinition duplicate = { .name = "DEBUG", .next = &other };
  ParseTimeDefinition host = { .name = host_name, .next = &duplicate };
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "assert {descend {kind-of \"DEBUG\" != empty-kind}}\n"
      "undefine \"DEBUG\"\n"
      "undefine \"DEBUG\"\n"
      "assert {descend {kind-of \"DEBUG\" == empty-kind}}\n"
      "when-defined \"DEBUG\" {error \"unexpected DEBUG\"}\n"
      "when-not-defined \"DEBUG\" {define \"LOCAL\"}\n"
      "when-defined \"MISSING\" {undefine \"LOCAL\"}\n"
      "assert {descend {kind-of \"LOCAL\" != empty-kind}}\n"
      "macro \"disable\" args flag {undefine flag}\n"
      "macro \"forward\" args flag {expand-macro \"disable\" flag}\n"
      "expand-macro \"forward\" \"LOCAL\"\n"
      "assert {descend {kind-of \"LOCAL\" == empty-kind}}\n"
      "define \"DEBUG\"\n"
      "assert {descend {kind-of \"DEBUG\" != empty-kind}}\n"
      "when-defined \"DEBUG\" {undefine \"DEBUG\"}\n"
      "assert {descend {kind-of \"DEBUG\" == empty-kind}}\n"
      "assert {descend {kind-of \"OTHER\" != empty-kind}}\n"
      "assert {descend {or 1 {undefine \"OTHER\"}}}\n"
      "assert {descend {kind-of \"OTHER\" != empty-kind}}\n"
      "42\n",
      &host,
      42,
      0,
      mapped
    );
    // The host list must survive both flag changes and subsequent parses.
    assert(host.name == host_name && strcmp(host_name, "DEBUG") == 0);
    assert(host.next == &duplicate && duplicate.next == &other);
    assert(strcmp(duplicate.name, "DEBUG") == 0 && strcmp(other.name, "OTHER") == 0);
    assert(other.next == NULL);
    check_program(
      &interpreter,
      "descend {kind-of \"DEBUG\" != empty-kind}",
      &host,
      1,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine",
      "(undefine) expects exactly one parse-time string name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine 1",
      "(undefine) expects exactly one parse-time string name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine \"A\" \"B\"",
      "(undefine) expects exactly one parse-time string name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine {type u32 1}",
      "(undefine) expects exactly one parse-time string name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine \"\"",
      "must be nonempty",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine \"a\\\\0b\"",
      "contain no null bytes",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine \"-A\"",
      "cannot start with a dash",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; undefine \"A=B\"",
      "cannot contain",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; macro \"disable\" args flag {undefine flag};"
      " expand-macro \"disable\" 1",
      "(undefine) expects exactly one parse-time string name",
      mapped
    );
  }

  // Typed host values and source overrides use the same parse-time namespace.
  // The host numeric value omits its spelling to exercise canonical formatting.
  ParseTimeDefinition typed_host = {
    .name = "HOST",
    .value = { .kind = EXPR_U32, .data = 41u },
  };
  ParseTimeDefinition host_flag = { .name = "HOST-FLAG" };
  ParseTimeDefinition earlier_host = { .name = "HOST", .next = &typed_host };
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "assert {descend {HOST == 41}}\n"
      "define \"HOST\" 42\n"
      "assert {descend {HOST == 42}}\n"
      "define \"HOST\" {descend {type i32 HOST}}\n"
      "assert {descend {HOST == {type i32 42}}}\n"
      "define \"HOST\" {descend HOST}\n"
      "assert {id {descend {show HOST}} == \"TYPE_I32(42)\"}\n"
      "undefine \"HOST\"\n"
      "assert {descend {kind-of \"HOST\" == empty-kind}}\n"
      "define \"HOST\"\n"
      "assert {descend {id HOST}}\n"
      "define \"ZERO\" 0\n"
      "assert {descend {kind-of \"ZERO\" != empty-kind}}\n"
      "assert {id {descend {or ZERO}} == 0}\n"
      "when-defined \"ZERO\" {define \"TEXT\" \"a\\\\0b\"}\n"
      "assert {descend {TEXT == \"a\\\\0b\"}}\n"
      "define \"TEXT\" {descend {str TEXT \"c\"}}\n"
      "assert {descend {TEXT == \"a\\\\0bc\"}}\n"
      "define \"COPY\" {descend TEXT}\n"
      "undefine \"TEXT\"\n"
      "assert {descend {COPY == \"a\\\\0bc\"}}\n"
      "define \"EMPTY\" \"\"\n"
      "assert {descend {kind-of \"EMPTY\" != empty-kind}}\n"
      "define \"N\" 1_000\n"
      "assert {id {descend {stringify N}} == \"1_000\"}\n"
      "define \"N\" 1000\n"
      "assert {id {descend {stringify N}} == \"1000\"}\n"
      "define \"N\" 1.25\n"
      "assert {id {descend {show N}} == \"TYPE_F32(1.25)\"}\n"
      "define \"foo\" 123\n"
      "define \"bar\" {descend foo}\n"
      "define \"baz\" {descend {type name \"foo\"}}\n"
      "define \"copy-name\" {descend baz}\n"
      "assert {descend {bar == 123}}\n"
      "assert {id {descend {show baz}} == \"TYPE_NAME(foo)\"}\n"
      "assert {id {descend {show copy-name}} == \"TYPE_NAME(foo)\"}\n"
      "macro \"save\" args value {define \"SAVED-NAME\" {descend value}}\n"
      "macro \"forward\" args value {expand-macro \"save\" value}\n"
      "expand-macro \"forward\" {descend {type name \"unbound\"}}\n"
      "assert {id {descend {show SAVED-NAME}} == \"TYPE_NAME(unbound)\"}\n"
      "assert {id {descend {stringify {descend {type name \"unbound\"}}}} == \"unbound\"}\n"
      "define \"N\" {descend {type name {str \"some-\" \"name\"}}}\n"
      "define \"some-name\" 99\n"
      "assert {id {descend {show N}} == \"TYPE_NAME(some-name)\"}\n"
      "var \"some-name\" 9\n"
      "assert {id {descend {id N}} == 9}\n"
      "define \"PARAM\" \"global\"\n"
      "define \"SUFFIX\" \"there\"\n"
      "macro \"shadow\" args PARAM {\n"
      "  assert {id {descend {str PARAM \" \" SUFFIX}} == \"hi there\"}\n"
      "  assert {descend {type-of PARAM == s}}\n"
      "  define \"SAVED\" {descend PARAM}\n"
      "}\n"
      "expand-macro \"shadow\" \"hi\"\n"
      "assert {descend {PARAM == \"global\"}}\n"
      "assert {descend {SAVED == \"hi\"}}\n"
      "when-defined \"ABSENT\" {define \"PARAM\" 0}\n"
      "assert {descend {PARAM == \"global\"}}\n"
      "define \"PARAM\" {descend {or {0; 1; error \"unreachable\"}}}\n"
      "assert {descend {id PARAM}}\n"
      "42\n",
      &earlier_host,
      42,
      0,
      mapped
    );
    // Redefinition and removal must never mutate host storage across parses.
    assert(typed_host.value.kind == EXPR_U32 && typed_host.value.data == 41u);
    assert(typed_host.value.text == NULL && typed_host.next == NULL);
    assert(earlier_host.next == &typed_host && earlier_host.value.kind == 0);
    check_program(
      &interpreter,
      "assert {descend {HOST == 41}}; 42",
      &earlier_host,
      42,
      0,
      mapped
    );
    // Global values are available to explicit parse-time operations, but
    // must not replace ordinary names, call heads or forwarded syntax.
    check_program(
      &interpreter,
      "define \"value\" 100\n"
      "define \"+\" {operator {-}}\n"
      "var \"value\" 40\n"
      "var \"HOST\" 12\n"
      "macro \"forward\" args p {\n"
      "  macro-assert {type-of p == name}\n"
      "  macro-assert {stringify p == \"value\"}\n"
      "  id p\n"
      "}\n"
      "macro \"outer\" args x {\n"
      "  value = 40\n"
      "  assert {id {value + x} == 42}\n"
      "  assert {HOST == 12}\n"
      "  assert {expand HOST == 41}\n"
      "  macro-assert {get \"value\" == 100}\n"
      "  assert {descend value == 100}\n"
      "  assert {expand value == 100}\n"
      "  assert {expand-macro \"forward\" value == 40}\n"
      "  define \"SAVED-BARE\" value\n"
      "  define \"SAVED-EXPLICIT\" {expand value}\n"
      "  macro \"generated\" args {value + x}\n"
      "  local-define \"value\" 10\n"
      "  local-define \"+\" {operator {-}}\n"
      "  assert {id {value + x} == 8}\n"
      "  undefine \"value\"\n"
      "  undefine \"+\"\n"
      "  assert {id {value + x} == 42}\n"
      "}\n"
      "expand-macro \"outer\" 2\n"
      "assert {expand SAVED-BARE == 40}\n"
      "assert {expand SAVED-EXPLICIT == 100}\n"
      "assert {expand-macro \"generated\" == 42}\n"
      "42",
      &typed_host,
      42,
      0,
      mapped
    );
    // Parameter bindings and subsequent definitions take precedence in encounter order.
    check_program(
      &interpreter,
      "define \"x\" 1\n"
      "macro \"inner\" args x {assert {descend {x == 7}}; define \"x\" 4}\n"
      "macro \"outer\" args x {\n"
      "  assert {descend {x == 2}}\n"
      "  define \"x\" 1\n"
      "  assert {descend {x == 1}}\n"
      "  expand-macro \"inner\" 7\n"
      "  assert {descend {x == 4}}\n"
      "  define \"x\" {descend {show x}}\n"
      "  assert {descend {x == \"TYPE_U32(4)\"}}\n"
      "  assert {descend {type-of x == s}}\n"
      "  undefine \"x\"\n"
      "  assert {descend {x == 2}}\n"
      "  define \"x\" 3\n"
      "}\n"
      "expand-macro \"outer\" 2\n"
      "assert {descend {x == 3}}\n"
      "macro \"host\" args HOST {\n"
      "  assert {descend {HOST == 7}}\n"
      "  define \"HOST\" 41\n"
      "  assert {descend {HOST == 41}}\n"
      "}\n"
      "expand-macro \"host\" 7\n"
      "42",
      &earlier_host,
      42,
      0,
      mapped
    );
    // Restating an initial host flag is also a new definition, not a no-op.
    check_program(
      &interpreter,
      "macro \"shadow-host\" args HOST-FLAG {\n"
      "  assert {descend {HOST-FLAG == 2}}\n"
      "  define \"HOST-FLAG\"\n"
      "  assert {descend {HOST-FLAG == 1}}\n"
      "  undefine \"HOST-FLAG\"\n"
      "  assert {descend {HOST-FLAG == 2}}\n"
      "}\n"
      "expand-macro \"shadow-host\" 2; 42",
      &host_flag,
      42,
      0,
      mapped
    );
    // Both key types use the same ordered lookup. String keys can be longer
    // than runtime symbol names, since they are never emitted as name nodes.
    check_program(
      &interpreter,
      "define \"value\" 42\n"
      "define \"key\" {descend {str \"val\" \"ue\"}}\n"
      "macro-assert {get \"value\" == 42}\n"
      "macro-assert {get key == 42}\n"
      "macro-assert {get {str \"val\" \"ue\"} == 42}\n"
      "define \"long-parse-time-definition-key-beyond-the-runtime-symbol-name-limit-123\" 42\n"
      "macro-assert {get "
      "\"long-parse-time-definition-key-beyond-the-runtime-symbol-name-limit-123\" == 42}\n"
      "macro \"check\" args value {\n"
      "  macro-assert {get \"value\" == 7; show value}\n"
      "  define \"value\" 42\n"
      "  macro-assert {get \"value\" == 42}\n"
      "}\n"
      "expand-macro \"check\" 7\n"
      "macro \"apply\" args operation {operation 1}\n"
      "expand-macro \"apply\" macro-assert\n"
      "macro-assert -1\n"
      "macro-assert 0.5 \"\"\n"
      "macro-assert {or {1; get \"missing\"}}\n"
      "when-defined \"MISSING\" {macro-assert 0}\n"
      "macro \"unused\" args {macro-assert 0}\n"
      "+ 40 {macro-assert 1; 2}",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "macro-assert 0",
      "(macro-assert) assertion failed",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro-assert 0 \"\" \"\"",
      "(macro-assert) assertion failed",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "define \"value\" 0; macro-assert {id value; \"Expected \"; show value}",
      "(macro-assert) assertion failed: Expected TYPE_U32(0)",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro-assert -0.0 \"a\\\\0b\" \"ignored\"",
      "(macro-assert) assertion failed: a",
      mapped,
      true
    );
    check_parse_failure(
      &interpreter,
      "macro-assert",
      "expects at least 1 argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-assert \"not numeric\"",
      "condition must be a numeric value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-assert 1 123",
      "message must be a parse-time string",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-assert 0 \"a\\\\0b\" 123",
      "message must be a parse-time string",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-assert {println \"abc\"}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro-assert {1; get \"missing\"}",
      "references an undefined parse-time name",
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "macro \"require\" args value {macro-assert {value > 0; show value}}; "
      "expand-macro \"require\" 0",
      "(macro-assert) assertion failed: TYPE_U32(0)",
      mapped,
      true
    );
    // Direct references require a visible variable, but stored and supplied
    // name ASTs retain their spelling even when they designate other kinds.
    check_program(
      &interpreter,
      "define \"foo\" 123\n"
      "define \"ALIAS\" foo\n"
      "define \"UNBOUND\" missing\n"
      "define \"NAME\" {descend {type name \"foo\"}}\n"
      "macro \"m\" args seq {}\n"
      "macro-assert {type-of foo == u32}\n"
      "macro-assert {show foo == \"TYPE_U32(123)\"}\n"
      "macro-assert {stringify foo == \"123\"}\n"
      "macro-assert {type-of ALIAS == name}\n"
      "macro-assert {show ALIAS == \"TYPE_NAME(foo)\"}\n"
      "macro-assert {stringify ALIAS == \"foo\"}\n"
      "macro-assert {show UNBOUND == \"TYPE_NAME(missing)\"}\n"
      "macro-assert {stringify UNBOUND == \"missing\"}\n"
      "macro-assert {show {descend ALIAS} == \"TYPE_U32(123)\"}\n"
      "macro-assert {show {descend NAME} == \"TYPE_NAME(foo)\"}\n"
      "macro-assert {stringify {descend NAME} == \"foo\"}\n"
      "macro \"inspect\" args x text typed {\n"
      "  macro-assert {type-of x == name}\n"
      "  macro-assert {stringify x == text}\n"
      "  macro-assert {show x == typed}\n"
      "  macro-assert {type-of {macro-get-arg 0} == name}\n"
      "  macro-assert {show {macro-get-arg 0} == typed}\n"
      "  macro-assert {stringify {macro-get-arg 0} == text}\n"
      "}\n"
      "expand-macro \"inspect\" missing \"missing\" \"TYPE_NAME(missing)\"\n"
      "expand-macro \"inspect\" foo \"foo\" \"TYPE_NAME(foo)\"\n"
      "expand-macro \"inspect\" m \"m\" \"TYPE_NAME(m)\"\n"
      "expand-macro \"inspect\" str-size \"str-size\" \"TYPE_NAME(str-size)\"\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type-of unknown-name}",
      "(type-of) name is not defined",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type-of str-size}",
      "(type-of) can’t inspect parse-time function (use (kind-of))",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"m\" args seq {}; descend {type-of m}",
      "(type-of) can’t inspect bound macro (use (kind-of))",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {show unknown-name}",
      "(show) name is not defined",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {show str-size}",
      "(show) can’t inspect parse-time function (use (kind-of))",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"m\" args seq {}; descend {show m}",
      "(show) can’t inspect bound macro (use (kind-of))",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {stringify unknown-name}",
      "(stringify) name is not defined",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {stringify str-size}",
      "(stringify) can’t inspect parse-time function (use (kind-of))",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"m\" args seq {}; descend {stringify m}",
      "(stringify) can’t inspect bound macro (use (kind-of))",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {when-defined \"FOO\" 123}",
      "(when-defined) is not intended to be used inside parse-time expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {macro \"m\" args seq {}}",
      "(macro) is not intended to be used inside parse-time expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {kind-of {type name \"foo\"}}",
      "(kind-of) expects a string key",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"str-size\" 123; descend {str-size \"a\"}",
      "non-function parse-time binding",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "undefine \"str-size\"; descend {str-size \"a\"}",
      "non-function parse-time binding",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"when-defined\" 123; when-defined \"FOO\" 1",
      "non-function parse-time binding",
      mapped
    );
    check_program(
      &interpreter,
      "macro \"m\" args 1\n"
      "when-not-defined \"m\" {error \"Missing macro\"}\n"
      "when-not-defined \"str-size\" {error \"Missing native function\"}\n"
      "macro \"inspect\" args m {\n"
      "  macro-assert {kind-of \"m\" == var-kind}\n"
      "  when-not-defined \"m\" {error \"Missing argument\"}\n"
      "}\n"
      "expand-macro \"inspect\" 0\n"
      "macro-assert {kind-of \"m\" == macro-kind}\n"
      "undefine \"m\"\n"
      "when-defined \"m\" {error \"Removed macro is visible\"}\n"
      "undefine \"str-size\"\n"
      "when-defined \"str-size\" {error \"Removed native function is visible\"}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {macro-assert 1}",
      "(macro-assert) is not intended to be used inside parse-time expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"foo\" 42; descend {get \"foo\\\\0bar\"}",
      "key must be nonempty and contain no NUL bytes",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {get \"\"}",
      "key must be nonempty and contain no NUL bytes",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {get \"missing\"}",
      "references an undefined parse-time name",
      mapped
    );
    // The computed key can borrow the very definition being replaced or removed.
    check_program(
      &interpreter,
      "define \"key\" {descend {str \"some-\" \"name\"}}\n"
      "define {id key; 123}\n"
      "define {str \"b\" \"ar\"; 321}\n"
      "assert {descend {bar == 321}}\n"
      "define \"target\" {descend {type name key}}\n"
      "assert {id {100 + descend {get target}} == 223}\n"
      "assert {descend {get {type name \"some-name\"}} == 123}\n"
      "define \"alias\" {descend {type name \"target\"}}\n"
      "assert {descend {show {descend {get alias}}} == \"TYPE_NAME(some-name)\"}\n"
      "assert {descend {get {get alias}} == 123}\n"
      "macro \"get-arg\" args x {descend {get {type name \"x\"}}}\n"
      "assert {expand-macro \"get-arg\" 42 == 42}\n"
      "define \"self\" \"self\"; define self 8\n"
      "assert {descend {self == 8}}\n"
      "define \"self\" \"self\"; undefine self\n"
      "assert {descend {kind-of \"self\" == empty-kind}}\n"
      "undefine {str \"some-\" \"name\"}\n"
      "assert {descend {kind-of \"some-name\" == empty-kind}}\n"
      "assert {descend {or 1 {get {type name \"missing\"}}}}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure_impl(
      &interpreter,
      "macro \"test\" args foo {define \"foo\" {descend {show foo}}; error {show foo}}; "
      "expand-macro \"test\" {descend {1 < 2}}",
      "TYPE_STRING(\"TYPE_U32(1)\")",
      mapped,
      true
    );
    check_parse_failure(
      &interpreter,
      "descend {get}",
      "expects exactly one parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {get {type name \"x\"; type name \"y\"}}",
      "expects exactly one parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {get 123}",
      "expects a name or string value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"ref\" {descend {type name \"missing\"}}; descend {get ref}",
      "(get) references an undefined parse-time name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define {str \"\"; 1}",
      "must be nonempty",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define {str \"a\\\\0\" \"b\"; 1}",
      "contain no null bytes",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define {println \"key\"; 1}",
      "expects a parse-time string name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "\"partial\"; define \"X\" {descend {println \"abc\"}}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"bar\" {descend unknown-name}",
      "Unbound macro parameter",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"foo\" 123; undefine \"foo\"; define \"bar\" {descend foo}",
      "Unbound macro parameter",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"value\" 123; "
      "macro \"save\" args value {define \"bar\" {descend value}}; "
      "macro \"forward\" args arg {expand-macro \"save\" arg}; "
      "expand-macro \"forward\" {println \"unreducible\"}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"X\" 42; undefine \"X\"; descend {id X}",
      "Unbound macro parameter",
      mapped
    );
  }

  ParseTimeDefinition debug = { .name = "DEBUG" };
  const char *conditional =
    "when-defined \"DEBUG\" {macro \"choice\" args {id 41}}; "
    "when-not-defined \"DEBUG\" {macro \"choice\" args {id 42}}; "
    "expand-macro \"choice\"";
  check_program(&interpreter, conditional, &debug, 41, 0, true);
  check_program(&interpreter, conditional, NULL, 42, 0, true);
  check_program(
    &interpreter,
    "macro \"value\" args \"n\" {instruction \"custom\" n; id n}; expand-macro \"value\" 123",
    NULL,
    123,
    1,
    true
  );
  check_program(
    &interpreter,
    "macro \"choose\" args {when-defined \"DEBUG\" {id 41}; "
    "when-not-defined \"DEBUG\" {id 42}}; "
    "expand-macro \"choose\"",
    &debug,
    41,
    0,
    true
  );

  check_parse_failure(
    &interpreter,
    "expand-macro \"unknown\" 1",
    "not defined before expansion",
    true
  );
  check_program(
    &interpreter,
    "macro \"x\" args 1; macro \"x\" args 42; expand-macro \"x\"",
    NULL,
    42,
    0,
    true
  );
  check_parse_failure(
    &interpreter,
    "macro \"x\" {id 1; id 2}",
    "requires an (args",
    true
  );
  check_parse_failure(
    &interpreter,
    "macro \"x\" args \"a\" \"a\" {id a}",
    "Duplicate macro parameter",
    true
  );
  check_parse_failure(
    &interpreter,
    "macro \"x\" args \"a\" {id a}; expand-macro \"x\"",
    "argument count mismatch",
    true
  );
  check_parse_failure(
    &interpreter,
    "macro \"x\" args {expand-macro \"x\"}; expand-macro \"x\"",
    "Recursive macro expansion",
    true
  );
  check_parse_failure(
    &interpreter,
    "macro \"x\" args {expand-macro \"y\"}; macro \"y\" args {expand-macro \"x\"}; expand-macro "
    "\"x\"",
    "Recursive macro expansion",
    true
  );
  check_parse_failure(
    &interpreter,
    "macro \"x\" args \"a\" {id a}; expand-macro \"x\" 1 2",
    "argument count mismatch",
    false
  );

  // Expansion growth is charged to the final expression table, not a
  // separate unbounded intermediary. Failure leaves parser storage empty.
  const char *prefix = "macro \"grow\" args {id 1; id 2; id 3}; ";
  const char *call = "expand-macro \"grow\"; ";
  size_t prefix_size = strlen(prefix);
  size_t call_size = strlen(call);
  size_t count = 400;
  size_t source_size = prefix_size + (count * call_size);
  char *large_source = malloc(source_size + 1u);
  assert(large_source != NULL);
  memcpy(large_source, prefix, prefix_size);
  size_t offset = prefix_size;
  for (size_t i = 0; i < count; ++i) {
    memcpy(large_source + offset, call, call_size);
    offset += call_size;
  }
  large_source[offset] = '\0';
  check_parse_failure(
    &interpreter,
    large_source,
    "Expression capacity exceeded",
    true
  );
  free(large_source);

  // The forms disappear entirely; even positive i32 values retain their kind.
  const char *literal_ast =
    "descend {type i32 123}; descend {type f32 123}; descend {type u32 -0}; descend {stringify "
    "1_000}";
  char literal_error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(&interpreter, literal_ast, strlen(literal_ast), &literal_error));
  assert(interpreter.expression_count == 4);
  assert(interpreter.expression_allocation_count == 1);
  assert(expressions[0].kind == EXPR_I32 && expressions[0].data == 123);
  assert(expressions[1].kind == EXPR_F32);
  float converted_float;
  memcpy(&converted_float, &expressions[1].data, sizeof(converted_float));
  assert(converted_float == 123.0f);
  assert(expressions[2].kind == EXPR_U32 && expressions[2].data == 0);
  assert(expressions[3].kind == EXPR_STRING);
  assert(allocations[expressions[3].data].length == 5);
  assert(memcmp(allocations[expressions[3].data].data, "1_000", 6) == 0);
  for (uint32_t i = 0; i < 4; ++i) {
    assert(expressions[i].first_child == EXPR_NONE);
    assert(expressions[i].next == (i == 3 ? EXPR_NONE : i + 1u));
  }
  clean_expressions(&interpreter);

  // Both forms emit the same name, not a string or a runtime conversion call.
  const char *name_ast =
    "descend {type name \"smth\"}\n"
    "descend {type name {str \"sm\" \"th\"}}";
  assert(parse_confetti_source(
    &interpreter,
    name_ast,
    strlen(name_ast),
    &literal_error
  ));
  assert(interpreter.expression_count == 2);
  assert(interpreter.expression_allocation_count == 1); // Identical name text is shared.
  assert(expressions[0].kind == EXPR_NAME);
  assert(expressions[1].kind == EXPR_NAME);
  assert(expressions[0].data == expressions[1].data);
  assert(expressions[0].first_child == EXPR_NONE);
  assert(expressions[1].first_child == EXPR_NONE);
  assert(expressions[0].next == 1);
  assert(expressions[1].next == EXPR_NONE);
  assert(allocations[expressions[0].data].length == 4);
  assert(strcmp(allocations[expressions[0].data].data, "smth") == 0);
  clean_expressions(&interpreter);

  // Generated names keep their exact bytes through nested transformations,
  // macro forwarding and emission. They are never substituted a second time.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "var \"smth\" 42\n"
      "assert {id {descend {type name \"smth\"}} == 42}\nassert {descend {type name \"smth\"} == "
      "42}\n"
      "assert {descend {stringify {descend {type name \"smth\"}}} == \"smth\"}\n"
      "assert {descend {show {descend {type name \"smth\"}}} == \"TYPE_NAME(smth)\"}\n"
      "assert {descend {== {type name \"smth\"; type name \"smth\"}}}\n"
      "macro \"kind\" args x {descend {type-of x == name}}\n"
      "macro \"forward\" args x t {expand-macro \"kind\" {descend {type t x}}}\n"
      "assert {expand-macro \"forward\" \"smth\" name}\n"
      "macro \"same-spelling\" args smth {descend {type name \"smth\"}}\n"
      "assert {expand-macro \"same-spelling\" 1 == 42}\n"
      "macro \"invoke\" args op {op 1 2}\n"
      "assert {expand-macro \"invoke\" {descend {type name \"+\"}} == 3}\n"
      "var \"a b\" 7; var \"123\" 8\n"
      "assert {id {descend {type name \"a b\"}} == 7}\n"
      "assert {id {descend {type name \"123\"}} == 8}\n"
      "assert {descend {stringify {descend {type name {type s 123}}}} == \"123\"}\n"
      "when-defined \"OFF\" {descend {type name \"\"}}\n"
      "assert {descend {or 1 {type name \"\"}}}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );

    // Exercise both sides of the symbol name size limit, including the NUL
    // terminator. The generated source strings below use the same test data.
    char name[SYMBOL_NAME_SIZE + 1u] = {'\0'}; // +1 to test an oversized name.
    memset(name, 'x', SYMBOL_NAME_SIZE);
    char source[EXPR_TEXT_SIZE] = {'\0'};
    snprintf(source, sizeof(source), "descend {stringify {descend {type name \"%s\"}}}", name);
    check_parse_failure(&interpreter, source, "nonempty name", mapped);
    name[SYMBOL_NAME_SIZE - 1u] = '\0'; // -1 reserves the name’s NUL byte.
    snprintf(
      source,
      sizeof(source),
      "assert {descend {stringify {descend {type name \"%s\"}}} == \"%s\"}; 42",
      name,
      name
    );
    check_program(&interpreter, source, NULL, 42, 0, mapped);
    check_parse_failure(
      &interpreter,
      "descend {type name \"\"}",
      "nonempty name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type name \"a\\\\0b\"}",
      "nonempty name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type name 123}",
      "expects a string literal",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type name foo}",
      "expects a string literal",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type name {println \"foo\"}}",
      "expects a string literal",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {id unknown}",
      "Unbound macro parameter",
      mapped
    );
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  // Only the ten resulting literals survive the parse. No restricted
  // operation, wrapper, function name, or intermediate string reaches the AST.
  const char *descended_ast =
    "descend {and 1 2}\n"
    "descend {or}\n"
    "descend {str \"a\\\\0\" \"b\"}\n"
    "descend {type i32 42}\n"
    "descend {type-of {descend {1 < 2}} == u32}\n"
    "descend {type-of 1 != u32}\n"
    "descend {kind-of {str \"tr\" \"ue\"} != empty-kind}\n"
    "descend {kind-of \"false\" == empty-kind}\n"
    "descend {kind-of {stringify {descend {type name \"true\"}}} != empty-kind}\n"
    "descend {kind-of {stringify {descend {type name \"missing\"}}} == empty-kind}";
  assert(parse_confetti_source(
    &interpreter,
    descended_ast,
    strlen(descended_ast),
    &literal_error
  ));
  assert(interpreter.expression_count == 10);
  assert(interpreter.expression_allocation_count == 1);
  assert(expressions[0].kind == EXPR_U32 && expressions[0].data == 1);
  assert(expressions[1].kind == EXPR_U32 && expressions[1].data == 0);
  assert(expressions[2].kind == EXPR_STRING);
  assert(allocations[expressions[2].data].length == 3);
  assert(memcmp(allocations[expressions[2].data].data, "a\0b", 4) == 0);
  assert(expressions[3].kind == EXPR_I32 && expressions[3].data == 42);
  assert(expressions[4].kind == EXPR_U32 && expressions[4].data == 1);
  assert(expressions[5].kind == EXPR_U32 && expressions[5].data == 0);
  assert(expressions[6].kind == EXPR_U32 && expressions[6].data == 1);
  assert(expressions[7].kind == EXPR_U32 && expressions[7].data == 0);
  assert(expressions[8].kind == EXPR_U32 && expressions[8].data == 1);
  assert(expressions[9].kind == EXPR_U32 && expressions[9].data == 1);
  for (uint32_t j = 0; j < 10; ++j) {
    assert(expressions[j].first_child == EXPR_NONE);
    // The following literal is the next sibling; the tenth terminates the list.
    assert(expressions[j].next == (j == 9 ? EXPR_NONE : (j + 1u)));
  }
  clean_expressions(&interpreter);

  // Establish a deterministic process environment before parsing either form.
  assert(setenv("LISPICO_MACRO_TEST_PRESENT", "original", 1) == 0);
  assert(setenv("LISPICO_MACRO_TEST_EMPTY", "", 1) == 0);
  assert(unsetenv("LISPICO_MACRO_TEST_MISSING") == 0);
  const char *environment_ast =
    "descend {has-env-var \"LISPICO_MACRO_TEST_PRESENT\"}\n"
    "descend {has-env-var \"LISPICO_MACRO_TEST_MISSING\"}\n"
    "descend {read-env-var \"LISPICO_MACRO_TEST_PRESENT\"}\n"
    "descend {read-env-var \"LISPICO_MACRO_TEST_EMPTY\" \"a\\\\0b\"}";
  assert(parse_confetti_source(
    &interpreter,
    environment_ast,
    strlen(environment_ast),
    &literal_error
  ));
  // The result is four literal entries, not environment function calls.
  assert(interpreter.expression_count == 4);
  assert(interpreter.expression_allocation_count == 2);
  assert(expressions[0].kind == EXPR_U32 && expressions[0].data == 1);
  assert(expressions[1].kind == EXPR_U32 && expressions[1].data == 0);
  assert(expressions[2].kind == EXPR_STRING);
  assert(expressions[3].kind == EXPR_STRING);
  // Changing the environment after parsing cannot alter the emitted string.
  assert(setenv("LISPICO_MACRO_TEST_PRESENT", "changed", 1) == 0);
  assert(allocations[expressions[2].data].length == 8);
  assert(memcmp(allocations[expressions[2].data].data, "original", 8) == 0);
  assert(allocations[expressions[3].data].length == 3);
  assert(memcmp(allocations[expressions[3].data].data, "a\0b", 4) == 0);
  for (uint32_t j = 0; j < 4; ++j) {
    assert(expressions[j].first_child == EXPR_NONE);
    // Each literal is followed by the next sibling, except the final one.
    assert(expressions[j].next == (j == 3 ? EXPR_NONE : (j + 1u)));
  }
  clean_expressions(&interpreter);
  assert(setenv("LISPICO_MACRO_TEST_PRESENT", "original", 1) == 0);

  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "define \"KEY\" {descend {str \"LISPICO_MACRO_TEST_\" \"PRESENT\"}}\n"
      "macro-assert {has-env-var KEY}\n"
      "macro-assert {has-env-var \"LISPICO_MACRO_TEST_EMPTY\"}\n"
      "macro-assert {read-env-var KEY \"unused\" == \"original\"}\n"
      "macro-assert {read-env-var \"LISPICO_MACRO_TEST_EMPTY\" == \"\"}\n"
      "macro-assert {read-env-var {\"LISPICO_MACRO_TEST_MISSING\";\n"
      "  str \"fall\" \"back\"} == \"fallback\"}\n"
      "macro-assert {type-of {descend {read-env-var KEY}} == s}\n"
      "macro-assert {or {id true; read-env-var \"LISPICO_MACRO_TEST_MISSING\"}}\n"
      "macro \"read\" args key {descend {read-env-var key}}\n"
      "assert {expand-macro \"read\" \"LISPICO_MACRO_TEST_PRESENT\" == \"original\"}\n"
      "2 + descend {has-env-var KEY}",
      NULL,
      3,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {has-env-var}",
      "expects exactly one",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {has-env-var \"x\" \"y\"}",
      "expects exactly one",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var}",
      "expects 1 or 2",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var \"x\" \"y\" \"z\"}",
      "expects 1 or 2",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {has-env-var 1}",
      "must be a parse-time string",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {has-env-var \"\"}",
      "Invalid environment variable name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var \"a=b\"}",
      "Invalid environment variable name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var \"a\\\\0b\"}",
      "Invalid environment variable name",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var \"LISPICO_MACRO_TEST_PRESENT\" 1}",
      "default must be a parse-time string",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var \"LISPICO_MACRO_TEST_MISSING\"}",
      "is not set",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {has-env-var {type name \"foo\"}}",
      "must be a parse-time string",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {read-env-var {println \"a\" \"b\"}}",
      "Unsupported parse-time expression",
      mapped
    );
  }
  assert(unsetenv("LISPICO_MACRO_TEST_PRESENT") == 0);
  assert(unsetenv("LISPICO_MACRO_TEST_EMPTY") == 0);

  // Exercise the restricted evaluator with and without source maps. Every
  // failed parse must discard any emitted expressions and partial metadata.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "assert {descend {and}}\n"
      "define \"BOOL-VALUE\" -2\n"
      "macro \"bool-check\" args BOOL-VALUE {macro-assert {not BOOL-VALUE}}\n"
      "expand-macro \"bool-check\" 0\n"
      "macro-assert {xor BOOL-VALUE 0 0.0}\n"
      "macro-assert {id {str {type s {not false}}} == \"1\"}\n"
      "macro-assert {or {id true; xor {get \"MISSING\"}}}\n"
      "macro-assert {not {and {id false; not {get \"MISSING\"}}}}\n"
      "assert {descend {or} == 0}\n"
      "assert {descend {and 2 -1 0.5}}\n"
      "assert {descend {and 1 0 {error \"unreachable\"}} == 0}\n"
      "assert {descend {or 0 -1 {type-of unknown == u32}}}\n"
      "assert {descend {or 1 {1 == 1.0; str-len \"abc\"}}}\n"
      "assert {descend {and 0 {type u32 -1}} == 0}\n"
      "assert {descend {or 1 {define \"UNREACHABLE\"}}}\n"
      "assert {descend {kind-of \"UNREACHABLE\" == empty-kind}}\n"
      "assert {descend {kind-of \"LATER\" == empty-kind}}\n"
      "define \"LATER\"\n"
      "assert {descend {kind-of \"LATER\" != empty-kind}}\n"
      "assert {descend {kind-of {str \"LA\" \"TER\"} != empty-kind}}\n"
      "assert {descend {kind-of \"LATER\" == empty-kind} == 0}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "assert {descend {1_000 == 1000}}\n"
      "assert {descend {1 != 2}}\n"
      "assert {descend {-2 < -1}}\n"
      "assert {descend {-1 <= -1}}\n"
      "assert {descend {2.0 > 1.0}}\n"
      "assert {descend {2.0 >= 2.0}}\n"
      "assert {descend {1 > 2} == 0}\n"
      "assert {descend {1 == type u32 1.0}}\n"
      "assert {descend {\"a\" < \"ab\"}}\n"
      "assert {descend {\"a\\\\0c\" > \"a\\\\0b\"}}\n"
      "assert {descend {\"a\\\\0b\" != \"a\"}}\n"
      "assert {descend {\"a\\\\0b\" == str \"a\\\\0\" \"b\"}}\n"
      "assert {descend {and {3 >= 2; or {0; 2 <= 2}}}}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    // Type predicates classify actual syntax without evaluating its lists.
    check_program(
      &interpreter,
      "macro-assert {== expr 101}\n"
      "macro-assert {type-of {20 + 22} == expr}\n"
      "macro-assert {type-of {1 / 0} == expr}\n"
      "macro-assert {type-of {foo 123} == expr}\n"
      "macro-assert {type-of {expr {}} == expr}\n"
      "macro \"inspect\" args x {\n"
      "  macro-assert {type-of x == expr}\n"
      "  macro-assert {type-of x != u32}\n"
      "}\n"
      "expand-macro \"inspect\" {20 + 22}\n"
      "expand-macro \"inspect\" {1 / 0}\n"
      "expand-macro \"inspect\" {get \"MISSING\"}\n"
      "expand-macro \"inspect\" {expr {}}\n"
      "expand-macro \"inspect\" {type i32 1}\n"
      "macro \"forward\" var-args {\n"
      "  macro-assert {type-of {macro-get-arg 0} == expr}\n"
      "  expand-macro \"inspect\" {macro-get-arg 0}\n"
      "}\n"
      "macro \"outer\" args x {expand-macro \"forward\" x}\n"
      "expand-macro \"outer\" {1 / 0}\n"
      "macro \"reduce\" var-args x {\n"
      "  macro-assert {type-of x == expr}\n"
      "  macro-assert {type-of {descend x} == u32}\n"
      "  macro-assert {type-of {descend {macro-get-arg 0}} == u32}\n"
      "  macro-assert {type-of {descend {x + 1}} == u32}\n"
      "  macro-assert {x == 21}\n"
      "  descend {x * 2}\n"
      "}\n"
      "assert {expand-macro \"reduce\" {10 + 11} == 42}\n"
      "macro \"literal\" var-args x {\n"
      "  macro-assert {type-of x == u32}\n"
      "  macro-assert {type-of {macro-get-arg 0} == u32}\n"
      "  macro-assert {type-of x != expr}\n"
      "}\n"
      "expand-macro \"literal\" {descend {20 + 22}}\n"
      "expand-macro \"literal\" 42\n"
      "define \"VALUE\" 42\n"
      "expand-macro \"literal\" {descend VALUE}\n"
      "macro \"shadow\" args x {\n"
      "  macro-assert {type-of x == expr}\n"
      "  define \"x\" 1\n"
      "  macro-assert {type-of x == u32}\n"
      "  undefine \"x\"\n"
      "  macro-assert {type-of x == expr}\n"
      "}\n"
      "expand-macro \"shadow\" {1 / 0}\n"
      "macro \"deferred\" args x {\n"
      "  macro-defer {macro-assert {type-of x == expr}}\n"
      "}\n"
      "expand-macro \"deferred\" {1 / 0}\n"
      "macro \"head\" var-args {\n"
      "  expand-macro \"inspect\" {expr {macro-get-arg 999; 1}}\n"
      "}\n"
      "expand-macro \"head\"\n"
      "macro \"generate-inspect\" args x {\n"
      "  macro \"generated-inspect\" args {macro-assert {type-of x == expr}}\n"
      "}\n"
      "expand-macro \"generate-inspect\" {1 / 0}\n"
      "expand-macro \"generated-inspect\"\n"
      "macro \"generate-value\" args x {\n"
      "  macro \"generated-value\" args {macro-assert x}\n"
      "}\n"
      "expand-macro \"generate-value\" {type-of {descend {20 + 22}} == u32}\n"
      "expand-macro \"generated-value\"\n"
      "macro \"capture-index\" args x {\n"
      "  macro \"captured-index\" args {macro-assert {type-of x == expr}}\n"
      "}\n"
      "macro \"forward-index\" var-args {expand-macro \"capture-index\" {macro-get-arg 0}}\n"
      "expand-macro \"forward-index\" {1 / 0}\n"
      "expand-macro \"captured-index\"\n"
      "define \"expr\" {descend u32}\n"
      "macro-assert {type-of 1 == expr}\n"
      "macro-assert {type-of {foo} == 101}\n"
      "undefine \"expr\"\n"
      "macro-assert {kind-of \"expr\" == empty-kind}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type expr 1}",
      "expects target type",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"reduce-fail\" args x {macro-assert {type-of {descend x} == u32}}\n"
      "expand-macro \"reduce-fail\" {1 / 0}",
      "division by zero",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "macro \"index-fail\" var-args {macro-assert {type-of {macro-get-arg 1} == expr}}\n"
      "expand-macro \"index-fail\" 1",
      "out of bounds",
      mapped
    );
    // Initial type definitions are ordinary values below explicit host entries.
    ParseTimeDefinition type_override = {
      .name = "u32",
      .value = { .kind = EXPR_U32, .data = TYPE_STRING },
    };
    check_program(
      &interpreter,
      "descend {type-of {descend {1 < 2}} == u32}",
      NULL,
      1,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "descend {type-of \"text\" == u32}",
      &type_override,
      1,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "undefine \"u32\"; descend {kind-of \"u32\" == empty-kind}",
      &type_override,
      1,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "descend {type-of {descend {1 < 2}} == u32}",
      NULL,
      1,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "descend {type-of 1 == 99}",
      NULL,
      0,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {arg-type-is 1 u32}",
      "Unsupported parse-time expression",
      mapped
    );
    check_program(
      &interpreter,
      "macro \"kind\" args x t {descend {type-of x == t}}\n"
      "macro \"not-kind\" args x t {descend {type-of x != t}}\n"
      "macro \"forward-kind\" args x {expand-macro \"kind\" {descend {type i32 x}; id i32}}\n"
      "assert {expand-macro \"kind\" foo name}\n"
      "assert {expand-macro \"kind\" true name}\n"
      "assert {expand-macro \"kind\" \"foo\" s}\n"
      "assert {expand-macro \"kind\" 10 u32}\n"
      "assert {expand-macro \"kind\" 1 u32}\n"
      "assert {expand-macro \"kind\" -1 i32}\n"
      "assert {expand-macro \"kind\" 0.5 f32}\n"
      "assert {expand-macro \"not-kind\" foo u32}\n"
      "assert {expand-macro \"not-kind\" {println \"abc\"; id u32}}\n"
      "assert {expand-macro \"kind\" {descend {1 == 1}; id u32}}\n"
      "assert {expand-macro \"forward-kind\" 1000}\n"
      "macro \"equal\" args a b {descend {a == b}}\n"
      "macro \"forward-equal\" args a b {expand-macro \"equal\" a b}\n"
      "assert {expand-macro \"forward-equal\" foo foo}\n"
      "assert {expand-macro \"equal\" foo bar == 0}\n"
      "assert {expand-macro \"equal\" {descend {type i32 1}; descend {type i32 1}}}\n"
      "macro \"operator-test\" args op a b {descend {op a b}}\n"
      "assert {expand-macro \"operator-test\" {operator {>}; 5; 2}}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "assert {descend {str} == \"\"}\n"
      "assert {descend {str \"a\\\\0\" \"b\"} == \"a\\\\0b\"}\n"
      "assert {id {descend {str {\"a\"; str \"b\" \"c\"}}}\n"
      "  == \"abc\"\n"
      "}\n"
      "assert {descend {type s {3 > 2}} == \"1\"}\n"
      "assert {descend {show {descend {3 == 2}}} == \"TYPE_U32(0)\"}\n"
      "assert {descend {stringify {descend {or 0 1}}} == \"1\"}\n"
      "assert {descend {type i32 1} == type i32 1}\n"
      "macro \"describe\" args arg1 arg2 {\n"
      "  descend {\n"
      "    str {\n"
      "      stringify arg1\n"
      "      \" is greater than \"\n"
      "      stringify arg2\n"
      "      \": \"\n"
      "      type s {arg1 > arg2}\n"
      "    }\n"
      "  }\n"
      "}\n"
      "assert {expand-macro \"describe\" 1_000 20 == \"1_000 is greater than 20: 1\"}\n"
      "assert {expand-macro \"describe\" 20 1_000 == \"20 is greater than 1_000: 0\"}\n"
      "var \"runtime-value\" 3\n"
      "assert {runtime-value > 2}\n"
      "assert {and runtime-value 1}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "descend {kind-of \"DEBUG\" != empty-kind}",
      &debug,
      1,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "descend {kind-of \"DEBUG\" != empty-kind}",
      NULL,
      0,
      0,
      mapped
    );
    // Stored ASTs own the captured syntax and preserve its expansion boundary.
    check_program(
      &interpreter,
      "define \"FOO\" {2 + x}\n"
      "macro \"save\" args x {define \"SAVED\" {expand FOO}}\n"
      "expand-macro \"save\" {5 - 3}\n"
      "undefine \"FOO\"\n"
      "var \"x\" 40\n"
      "expand SAVED",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "define \"TREE\" seq {1 + 2; println \"owned\"}\n"
      "define \"TREE\" {descend {1 / 0}}",
      "division by zero",
      mapped
    );
    check_program(
      &interpreter,
      "define \"LATER\"\n"
      "assert {id {2 + descend {kind-of {str \"LA\" \"TER\"} != empty-kind}} == 3}\n"
      "assert {descend {kind-of \"ABSENT\" == empty-kind}}\n"
      "define \"KEY\" \"LATER\"\n"
      "macro-assert {kind-of KEY != empty-kind}\n"
      "define \"NAME-KEY\" {descend {type name {str \"LA\" \"TER\"}}}\n"
      "macro-assert {kind-of {stringify NAME-KEY} != empty-kind}\n"
      "macro-assert {id {kind-of {stringify NAME-KEY} == empty-kind} == 0}\n"
      "undefine \"LATER\"\n"
      "macro-assert {kind-of {stringify NAME-KEY} == empty-kind}\n"
      "macro-assert {id {kind-of {stringify NAME-KEY} != empty-kind} == 0}\n"
      "macro \"presence\" args key {"
      "macro-assert {kind-of {stringify {descend key}} == empty-kind}}\n"
      "expand-macro \"presence\" NAME-KEY\n"
      "macro-assert {type-of true == u32}\n"
      "macro-assert {false == 0}\n"
      "define \"CONVERSION\" {descend i32}\n"
      "macro-assert {type-of {descend {type CONVERSION 42}} == i32}\n"
      "macro-assert {type-of {descend {type {get \"f32\"; 42}}} == f32}\n"
      "macro-assert {type 4 42 == \"42\"}\n"
      "macro-assert {type-of {descend {type {1 < 2; 42}}} == u32}\n"
      "define \"T\" {descend u32}\n"
      "macro \"convert\" args T {\n"
      "  macro-assert {type-of {descend {type T 42}} == i32}\n"
      "  define \"T\" {descend s}\n"
      "  macro-assert {type T 42 == \"42\"}\n"
      "  undefine \"T\"\n"
      "  macro-assert {type-of {descend {type T 42}} == i32}\n"
      "}\n"
      "expand-macro \"convert\" i32\n"
      "define \"true\" 0\n"
      "macro-assert {true == 0}\n"
      "undefine \"false\"\n"
      "macro-assert {kind-of \"false\" == empty-kind}\n"
      "define \"false\" 0\n"
      "define \"true\" 1\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {is-not-defined \"true\"}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type 99 1}",
      "expects target type",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "undefine \"u32\"; descend {type u32 1}",
      "expects target type",
      mapped
    );
    // Forty string fragments exceed the runtime call argument limit.
    check_program(
      &interpreter,
      "assert {descend {str "
      "\"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" "
      "\"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" "
      "\"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" "
      "\"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\" \"x\""
      "} == \"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\"}; 42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend",
      "expects exactly one parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend 1 2",
      "expects exactly one parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {println \"abc\"}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {1 == 1.0}",
      "requires operands of the same type",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {\"1\" == 1}",
      "requires operands of the same type",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {== 1}",
      "expects exactly two arguments",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {unknown == unknown}",
      "Unbound macro parameter",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {and 1 \"yes\"}",
      "condition must be a numeric value",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {or 0 {println \"abc\"}}",
      "Unsupported parse-time expression",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {kind-of \"\" != empty-kind}",
      "key must be nonempty",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {kind-of 1 != empty-kind}",
      "expects a string key",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {kind-of \"a\\\\0b\" != empty-kind}",
      "contain no NUL bytes",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {kind-of}",
      "expects exactly one string key",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {type-of 1 2}",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; macro \"test\" args x {des"
      "cend {type-of x == bad}}; expand-macro \"test\" 1",
      "Unbound macro parameter",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; macro \"test\" args a b {d"
      "escend {a < b}}; expand-macro \"test\" foo bar",
      "Cannot order names",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; macro \"test\" args a b {d"
      "escend {a == b}}; expand-macro \"test\" foo \"foo\"",
      "requires operands of the same type",
      mapped
    );
    check_program(
      &interpreter,
      "var \"foo\" 42; macro \"test\" args a {descend {id a}}; "
      "expand-macro \"test\" foo",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {str \"a\" 1}",
      "all arguments must be parse-time strings",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {str \"a\" {error \"unreachable\"}}",
      "(error) is not intended to be used inside parse-time expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; descend {and 1 {define \"UNREACHABLE\"}}",
      "is not intended to be used inside parse-time expressions",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "instruction \"partial\" \"data\"; \"partial\"; error {str {\"great"
      "er: \"; type s {1 > 0}}}",
      "greater: 1",
      mapped
    );
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  // Literal transformations compose without invoking the runtime evaluator.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "assert { descend {stringify +1_000} == \"+1_000\" };\n"
      "assert { descend {stringify -0} == \"-0\" };\n"
      "assert { descend {stringify 1_234.5_0} == \"1_234.5_0\" };\n"
      "assert { descend {stringify 1.25e+3} == \"1.25e+3\" };\n"
      "assert { descend {stringify {descend {type name \"missing\"}}} == \"missing\" };\n"
      "assert { descend {stringify \"a\\\\0b\"} == \"a\\\\0b\" };\n"
      "assert { descend {show 123_000} == \"TYPE_U32(123_000)\" };\n"
      "assert { descend {show -1_000} == \"TYPE_I32(-1_000)\" };\n"
      "assert { descend {show 1.25e+3} == \"TYPE_F32(1.25e+3)\" };\n"
      "assert { descend {show {descend {type name \"missing\"}}} == \"TYPE_NAME(missing)\" };\n"
      "assert { descend {show \"foo\"} == \"TYPE_STRING(\\\"foo\\\")\" };\n"
      "assert { descend {show {descend { type i32 123 }}} == \"TYPE_I32(123)\" };\n"
      "assert { descend {stringify {descend { type f32 123 }}} == \"123\" };\n"
      "assert { descend {type s 1_000_000} == \"1000000\" };\n"
      "assert { descend {type i32 -1.9} == -1 };\n"
      "assert { descend {type u32 \"4294967295\"} == u32-max };\n"
      "assert { descend {type f32 \"1.25e+3\"} == 1250.0 };\n"
      "assert { descend {type s { type i32 123 }} == \"123\" };\n"
      "assert { descend {type s \"a\\\\0b\"} == \"a\\\\0b\" };\n"
      "assert { descend {show {descend { type f32 1.25 }}} == \"TYPE_F32(1.25)\" };\n"
      "assert { descend {type s 0.1} == type s 0.1 };\n"
      "macro \"inner-literal\" args x { descend {show x} };\n"
      "macro \"forward-literal\" args x { expand-macro \"inner-literal\" x };\n"
      "macro \"forward-converted\" args x t { expand-macro \"inner-literal\" { descend {type t x} "
      "} };\n"
      "macro \"forward-string\" args x { expand-macro \"inner-literal\" { descend {stringify x} } "
      "};\n"
      "assert { expand-macro \"forward-literal\" +1_000 == \"TYPE_U32(+1_000)\" };\n"
      "assert { expand-macro \"forward-converted\" 1_000 i32 == \"TYPE_I32(1000)\" };\n"
      "assert { expand-macro \"forward-string\" 1_000 == \"TYPE_STRING(\\\"1_000\\\")\" };\n"
      "macro \"invoke-literal\" args op arg { descend {op arg} };\n"
      "assert { expand-macro \"invoke-literal\" show foo == \"TYPE_NAME(foo)\" };\n"
      "when-defined \"OFF\" { descend {type u32 -1} };\n"
      "macro \"unused-literal\" args { descend {show {descend { str-len \"abc\" }}} };\n"
      "assert { descend {type u32 123} == type u32 123 };\n"
      "assert { descend {type i32 123} == type i32 123 };\n"
      "assert { descend {type f32 123} == type f32 123 };\n"
      "assert { descend {type s 123} == type s 123 };\n"
      "assert { descend {type u32 -0} == type u32 -0 };\n"
      "assert { descend {type i32 -0} == type i32 -0 };\n"
      "assert { descend {type f32 -0} == type f32 -0 };\n"
      "assert { descend {type s -0} == type s -0 };\n"
      "assert { descend {type u32 123.75} == type u32 123.75 };\n"
      "assert { descend {type i32 123.75} == type i32 123.75 };\n"
      "assert { descend {type f32 123.75} == type f32 123.75 };\n"
      "assert { descend {type s 123.75} == type s 123.75 };\n"
      "assert { descend {type u32 \"123\"} == type u32 \"123\" };\n"
      "assert { descend {type i32 \"123\"} == type i32 \"123\" };\n"
      "assert { descend {type f32 \"123\"} == type f32 \"123\" };\n"
      "assert { descend {type s \"123\"} == type s \"123\" };\n"
      "assert { descend {stringify 1\\_000} == \"1\\\\\\\\_000\" };\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {stringify}",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {stringify 1 2}",
      "expects exactly one argument",
      mapped
    );
    check_parse_failure(&interpreter, "descend {show}", "expects exactly one argument", mapped);
    check_parse_failure(&interpreter, "descend {show 1 2}", "expects exactly one argument", mapped);
    check_parse_failure(
      &interpreter,
      "descend {type i32}",
      "expects exactly two arguments",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type i32 1 2}",
      "expects exactly two arguments",
      mapped
    );
    check_parse_failure(&interpreter, "descend {type void 1}", "expects target type", mapped);
    check_parse_failure(&interpreter, "descend {type \"i32\" 1}", "expects target type", mapped);
    check_parse_failure(
      &interpreter,
      "descend {type i32 missing}",
      "expects a scalar literal",
      mapped
    );
    check_parse_failure(&interpreter, "descend {type u32 -1}", "out of range", mapped);
    check_parse_failure(&interpreter, "descend {type i32 2147483648}", "out of range", mapped);
    check_parse_failure(&interpreter, "descend {type i32 2147483648.0}", "out of range", mapped);
    check_parse_failure(&interpreter, "descend {type u32 4294967296.0}", "out of range", mapped);
    check_parse_failure(
      &interpreter,
      "descend {type i32 \"bad\"}",
      "invalid numeric string",
      mapped
    );
    check_parse_failure(&interpreter, "descend {type f32 \"1e999\"}", "out of range", mapped);
    check_program(
      &interpreter,
      "macro-assert {stringify {println \"abc\"} == \"println \\\\\\\"abc\\\\\\\"\"}\n"
      "define \"ITEMS\" seq {1; seq {}; seq {2; 3}}\n"
      "macro-assert {stringify ITEMS == \"1\\\\n2\\\\n3\"}\n"
      "define \"EMPTY\" {seq {}}\n"
      "macro-assert {stringify EMPTY == \"\"}\n"
      "define \"TREE\" {1 / 0}\n"
      "macro-assert {stringify TREE == \"expr {\\\\n  id /\\\\n  1\\\\n  0\\\\n}\"}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_program(
      &interpreter,
      "macro-assert {show {1 + 2} == \"TYPE_EXPR(expr {\\\\n  id +\\\\n  1\\\\n  2\\\\n})\"}\n"
      "macro-assert {show {descend {1 + 2}} == \"TYPE_U32(3)\"}\n"
      "define \"FOO\" {expr {id smth; id 1; id 2}}\n"
      "macro-assert {stringify FOO == \"smth 1 2\"}\n"
      "macro-assert {show FOO == \"TYPE_EXPR(smth 1 2)\"}\n"
      "fn \"smth\" args a b {a + b}\n"
      "assert {expand FOO == 3}\n"
      "macro-assert {show {seq {}} == \"TYPE_EXPR(seq {})\"}\n"
      "define \"NESTED\" seq {1; seq {2; 3}; 4}\n"
      "macro-assert {show NESTED == str {\"TYPE_EXPR(seq {\\\\n  1\\\\n  seq {\\\\n\"; "
      "\"    2\\\\n    3\\\\n  }\\\\n  4\\\\n})\"}}\n"
      "macro-assert {stringify NESTED == \"1\\\\n2\\\\n3\\\\n4\"}\n"
      "macro-assert {expr-size NESTED == 3}\n"
      "define \"CALL\" {expr {id seq; 1; 2; 3}}\n"
      "macro-assert {not {expr-is-seq CALL}}\n"
      "macro-assert {expr-size CALL == 4}\n"
      "fn \"seq\" args a b c {+ a b c}\n"
      "assert {expand CALL == 6}\n"
      "42",
      NULL,
      42,
      0,
      mapped
    );
    check_parse_failure(
      &interpreter,
      "descend {type i32 { println \"abc\" }}",
      "expects a scalar literal",
      mapped
    );
    check_parse_failure(
      &interpreter,
      "error { type i32 1 }",
      "arguments must be parse-time strings",
      mapped
    );
    check_parse_failure(&interpreter, "error \"a\\\\0b\" { type u32 -1 }", "out of range", mapped);
    check_parse_failure_impl(
      &interpreter,
      "error { id \"Expected \"; type s 100; id \", got \"; show -1_000; id \" (\"; stringify "
      "+2_000; id \")\" }",
      "Expected 100, got TYPE_I32(-1_000) (+2_000)", mapped, true
    );
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  // Polymorphic diagnostics inspect syntax using the native stringify rules.
  const struct {
    const char *source;
    const char *expected;
  } poly_errors[] = {
    {
      "error-poly",
      "Parse-time error"
    },
    {
      "error-poly \"\"",
      ""
    },
    {
      "error-poly {\"Got \"; id 1_000; \" / \"; id -2.5; \" / \"; descend {20 + 22}}",
      "Got 1_000 / -2.5 / 42"
    },
    {
      "error-poly {1 / 0}",
      "expr {\n  id /\n  1\n  0\n}"
    },
    {
      "TREE := seq {song seq {id a-minor; id a-minor}}\nerror-poly {expr-get TREE 0}",
      "song {\n  seq {\n    id a-minor\n    id a-minor\n  }\n}"
    },
    {
      "define \"TREE\" seq {1; seq {2; 3}}; error-poly TREE",
      "1\n2\n3"
    },
    {
      "error-poly {descend {type name \"foo\"}}",
      "foo"
    },
    {
      "error-poly unknown",
      "(error-poly) name is not defined"
    },
    {
      "error-poly {id +}",
      "(error-poly) can’t inspect parse-time function (use (kind-of))"
    },
    {
      "macro \"m\" {args}; error-poly m",
      "(error-poly) can’t inspect bound macro (use (kind-of))"
    },
    {
      "error-poly \"a\\\\0b\" 1",
      "a"
    },
    {
      "error-poly \"a\\\\0b\" unknown",
      "(error-poly) name is not defined"
    },
    {
      "define \"stringify\" 0; error-poly 42",
      "42"
    },
    {
      "define \"error-poly\" 0; error-poly 42",
      "Attempt to call a non-function parse-time binding"
    },
    {
      "macro \"m\" args x {error-poly \"Got: \" x}; expand-macro \"m\" {1 + 2}",
      "Got: expr {\n  id +\n  1\n  2\n}"
    },
    {
      "define \"COUNT\" 0; macro \"m\" {args; define-reduced \"COUNT\" {COUNT + 1}; 42}; "
      "error-poly {expand-macro \"m\"; \":\"; id COUNT}",
      "42:1"
    },
    {
      "descend {error-poly 42}",
      "(error-poly) is not intended to be used inside parse-time expressions"
    },
  };
  for (int mapped = 0; mapped <= 1; ++mapped) {
    for (size_t i = 0; i < (sizeof(poly_errors) / sizeof(*poly_errors)); ++i) {
      check_parse_failure_impl(
        &interpreter,
        poly_errors[i].source,
        poly_errors[i].expected,
        mapped,
        true
      );
    }
  }

  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_program(
      &interpreter,
      "macro-assert {kind-of \"error-poly\" == native-fn-kind}; "
      "macro-if 0 {error-poly 1}; 42",
      NULL,
      42,
      0,
      mapped
    );
    char source[ERR_MSG_SIZE * 3u] = {0};
    char expected[ERR_MSG_SIZE] = {0};
    memset(expected, 'x', sizeof(expected) - 1u); // Reserve the terminating `\0`.
    size_t used = (size_t)snprintf(source, sizeof(source), "error-poly");
    // Use several short literals to exceed the diagnostic capacity without
    // depending on the maximum length of an individual source token.
    for (size_t i = 0; i < (ERR_MSG_SIZE / 64u) + 1u; ++i) {
      assert(used + 67u < sizeof(source));
      source[used] = ' ';
      ++used;
      source[used] = '"';
      ++used;
      memset(source + used, 'x', 64u);
      used += 64u;
      source[used] = '"';
      ++used;
    }
    strcpy(source + used, "");
    check_parse_failure_impl(&interpreter, source, expected, mapped, true);
    strcpy(source + used, " unknown");
    check_parse_failure_impl(
      &interpreter,
      source,
      "(error-poly) name is not defined",
      mapped,
      true
    );
  }

  // `error` is parse-time only: validate every argument, including forwarded
  // syntax, and preserve the ordinary parser’s failure-atomic cleanup.
  for (int mapped = 0; mapped <= 1; ++mapped) {
    check_parse_failure_impl(
      &interpreter,
      "error \"one\" \"\" \" two\" \"!\"",
      "one two!",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error \"\"",
      "",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error",
      "Parse-time error",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "instruction \"partial\" \"metadata\"; id \"allocated\"; error",
      "Parse-time error",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "+ 1 {error}",
      "Parse-time error",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro \"abort\" args {error}; expand-macro \"abort\"",
      "Parse-time error",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "when-not-defined \"OFF\" {error}",
      "Parse-time error",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error \"prefix\" 42",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error runtime-name",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error {println \"never\"}",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error {println 42}",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error {instruction \"never\"}",
      "(instruction) is not intended to be used inside parse-time expressions",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error \"a\\\\0b\" \"c\"",
      "a",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error \"a\\\\0b\" 1",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "+ 1 {error \"nested\"}",
      "nested",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "if false {error \"parse time\"}",
      "parse time",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "define \"ON\"; when-defined \"ON\" {error \"selected\"}",
      "selected",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "when-not-defined \"OFF\" {error \"selected\"}",
      "selected",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro \"inner\" args x {error \"<\" x \">\"}; "
      "macro \"outer\" args y {expand-macro \"inner\" y}; "
      "expand-macro \"outer\" \"forwarded\"",
      "<forwarded>",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro \"bad\" args x {error x}; expand-macro \"bad\" {println \"not literal\"}",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "macro \"invoke\" args op {op \"substituted head\"}; expand-macro \"invoke\" error",
      "substituted head",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "instruction \"partial\" \"metadata\"; id \"allocated\"; error \"abort\"",
      "abort",
      mapped,
      true
    );
    check_program(
      &interpreter,
      "define \"ON\"; when-not-defined \"ON\" {error 123}; "
      "when-defined \"OFF\" {error {str \"unused\"}}; "
      "when-defined \"OFF\" {error}; "
      "macro \"unused\" args {error \"unused\"}; 42",
      NULL,
      42,
      0,
      mapped
    );

    // More than EVAL_ARG_CAPACITY fragments, exceeding the diagnostic buffer.
    // All fragments must still be validated after the buffer becomes full.
    char long_error[ERR_MSG_SIZE * 3u] = {0};
    char expected[ERR_MSG_SIZE] = {0};
    memset(expected, 'x', sizeof(expected) - 1u);
    size_t used = (size_t)snprintf(long_error, sizeof(long_error), "error");
    for (size_t i = 0; i < EVAL_ARG_CAPACITY + 1u; ++i) {
      assert(used + 67u < sizeof(long_error));
      long_error[used++] = ' ';
      long_error[used++] = '"';
      memset(long_error + used, 'x', 64u);
      used += 64u;
      long_error[used++] = '"';
    }
    strcpy(long_error + used, "");
    check_parse_failure_impl(&interpreter, long_error, expected, mapped, true);
    strcpy(long_error + used, " 1");
    check_parse_failure_impl(
      &interpreter, long_error, "(error) arguments must be parse-time strings", mapped, true
    );

    // Reuse the same fragments for a failed assertion. The diagnostic prefix
    // counts towards the buffer limit, and later fragments still need validation.
    const char assertion_head[] = "macro-assert 0";
    size_t old_head_length = sizeof("error") - 1u; // -1 excludes `\0`.
    size_t new_head_length = sizeof(assertion_head) - 1u; // -1 excludes `\0`.
    size_t fragments_length = used - old_head_length;
    memmove(
      long_error + new_head_length,
      long_error + old_head_length,
      fragments_length
    );
    memcpy(long_error, assertion_head, new_head_length);
    used = new_head_length + fragments_length;
    strcpy(long_error + used, "");
    const char assertion_prefix[] = "(macro-assert) assertion failed: ";
    // Replace the initial diagnostic bytes, leaving the remaining `x`s intact.
    memcpy(expected, assertion_prefix, sizeof(assertion_prefix) - 1u); // Exclude `\0`.
    check_parse_failure_impl(&interpreter, long_error, expected, mapped, true);
    strcpy(long_error + used, " 1");
    check_parse_failure_impl(
      &interpreter,
      long_error,
      "(macro-assert) message must be a parse-time string",
      mapped,
      true
    );
    check_program(&interpreter, "42", NULL, 42, 0, mapped);
  }

  // An expression generated in an included template uses the definition’s
  // original source location and records its expansion call site.
  char dir[] = "/tmp/lispico-confetti-macro-XXXXXX";
  assert(mkdtemp(dir) != NULL);
  char macro_path[256] = {'\0'};
  char source_path[256] = {'\0'};
  char include_path[256] = {'\0'};
  snprintf(macro_path, sizeof(macro_path), "%s/macros.confetti", dir);
  snprintf(source_path, sizeof(source_path), "%s/main.confetti", dir);
  snprintf(include_path, sizeof(include_path), "%s/included.confetti", dir);
  write_file(macro_path, "macro \"fail\" args {assert false}\n");
  write_file(include_path, "42\n");
  const char *source =
    "include \"macros.confetti\"\n"
    "expand-macro \"fail\"\n";
  write_file(source_path, source);
  SourceRegistry registry = { .dynamic = true };
  uint32_t main_id = UINT32_MAX;
  assert(register_source_file(
    &registry,
    source_path,
    source,
    strlen(source),
    &main_id
  ));
  char error[ERR_MSG_SIZE] = {'\0'};
  ProgramMetadata metadata = {0};
  ParseDiagnostic diagnostic = {0};
  assert(parse_confetti_source_with_includes_diagnostic_metadata(
    &interpreter,
    source,
    strlen(source),
    source_path,
    &registry,
    &metadata,
    &error,
    &diagnostic
  ));
  EvalOutcome result = evaluate(&interpreter, NULL, NULL);
  assert(result.kind == EVAL_FAIL);
  const ExpressionSourceLocation *failure = get_expression_source_location(
    &interpreter,
    result.failure_expression_index
  );
  assert(failure != NULL);
  const SourceFile *original = get_source_file(&registry, failure->source_id);
  assert(original != NULL);
  assert(strstr(original->path, "macros.confetti") != NULL);
  FILE *trace_file = tmpfile();
  assert(trace_file != NULL);
  print_macro_expansion_trace(
    trace_file,
    &registry,
    result.failure_expression_index
  );
  rewind(trace_file);
  char trace[512] = {'\0'};
  assert(fgets(trace, sizeof(trace), trace_file) != NULL);
  assert(strstr(trace, "Expanded from") != NULL);
  assert(strstr(trace, "main.confetti:2:1") != NULL);
  fclose(trace_file);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);
  registry = (SourceRegistry) { .dynamic = true };

  const char *including =
    "macro \"with-include\" args {include \"included.confetti\"}; + 1 {expand-macro "
    "\"with-include\"}";
  write_file(source_path, including);
  assert(register_source_file(
    &registry,
    source_path,
    including,
    strlen(including),
    &main_id
  ));
  assert(parse_confetti_source_with_includes_diagnostic_metadata(
    &interpreter,
    including,
    strlen(including),
    source_path,
    &registry,
    &metadata,
    &error,
    &diagnostic
  ));
  result = evaluate(&interpreter, NULL, NULL);
  assert(result.kind == EVAL_OK);
  assert(result.result.as.value.as.u32 == 43);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);
  // Definitions from an included file survive immediate source-buffer
  // release when expression source mapping is disabled.
  const char *unmapped =
    "include \"macros.confetti\"; expand-macro \"value\" 41";
  write_file(macro_path, "macro \"value\" args \"n\" {+ n 1}\n");
  write_file(source_path, unmapped);
  interpreter.storage.expression_source_locations = NULL;
  interpreter.storage.expression_source_location_capacity = 0;
  assert(parse_confetti_source_with_includes_diagnostic_metadata(
    &interpreter,
    unmapped,
    strlen(unmapped),
    source_path,
    NULL,
    &metadata,
    &error,
    &diagnostic
  ));
  result = evaluate(&interpreter, NULL, NULL);
  assert(result.kind == EVAL_OK);
  assert(result.result.as.value.as.u32 == 42);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);
  free_program_metadata(&metadata);
  interpreter.storage.expression_source_locations = locations;
  interpreter.storage.expression_source_location_capacity = 1024;

  // Preserve the actual include failure and nested expansion trace.
  const char *error_include = "include \"included.confetti\"";
  write_file(include_path, "error \"included \" \"message\"");
  const char *error_macro = "include \"macros.confetti\"\nexpand-macro \"outer\"";
  write_file(
    macro_path,
    "macro \"inner\" args {error \"expanded\"}; macro \"outer\" args {expand-macro \"inner\"}"
  );
  for (int mapped = 0; mapped <= 1; ++mapped) {
    interpreter.storage.expression_source_locations = mapped ? locations : NULL;
    interpreter.storage.expression_source_location_capacity = mapped ? 1024 : 0;
    const char *programs[] = {error_include, error_macro};
    for (size_t i = 0; i < 2; ++i) {
      const char *program = programs[i];
      registry = (SourceRegistry) { .dynamic = true };
      if (mapped)
        assert(register_source_file(&registry, source_path, program, strlen(program), &main_id));
      assert(!parse_confetti_source_with_includes_diagnostic_metadata(
        &interpreter, program, strlen(program), source_path,
        mapped ? &registry : NULL, &metadata, &error, &diagnostic
      ));
      assert(strcmp(error, i == 0 ? "included message" : "expanded") == 0);
      assert(diagnostic.has_location);
      assert(interpreter.expression_count == 0 && interpreter.expression_allocation_count == 0);
      assert(metadata.instructions_count == 0);
      if (i == 0) {
        assert(strcmp(diagnostic.path, include_path) == 0);
        assert(diagnostic.location.line == 1 && diagnostic.location.column == 1);
        assert(strstr(diagnostic.include_trace, "main.confetti:1:1") != NULL);
      } else {
        assert(strcmp(diagnostic.path, source_path) == 0);
        assert(diagnostic.location.line == 2 && diagnostic.location.column == 1);
        if (mapped) {
          assert(strstr(diagnostic.macro_trace, "macros.confetti:1:") != NULL);
          assert(strstr(diagnostic.macro_trace, "main.confetti:2:1") != NULL);
        } else assert(diagnostic.macro_trace[0] == '\0');
      }
      free_program_metadata(&metadata);
      clean_source_registry(&registry);
    }
  }
  interpreter.storage.expression_source_locations = locations;
  interpreter.storage.expression_source_location_capacity = 1024;

  // Numeric lexemes remain owned by macros after an included buffer is released.
  write_file(
    macro_path,
    "macro \"show-included\" args x { descend {show x} }; macro \"forward-included\" args { "
    "expand-macro \"show-included\" 1.25e+3 }"
  );
  const char *literal_include = "include \"macros.confetti\"; assert { expand-macro \"forward-included\" == \"TYPE_F32(1.25e+3)\" }; 42";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    interpreter.storage.expression_source_locations = mapped ? locations : NULL;
    interpreter.storage.expression_source_location_capacity = mapped ? 1024 : 0;
    registry = (SourceRegistry) { .dynamic = true };
    if (mapped)
      assert(register_source_file(&registry, source_path, literal_include, strlen(literal_include), &main_id));
    assert(parse_confetti_source_with_includes_diagnostic_metadata(
      &interpreter, literal_include, strlen(literal_include), source_path,
      mapped ? &registry : NULL, &metadata, &error, &diagnostic
    ));
    result = evaluate(&interpreter, NULL, NULL);
    assert(result.kind == EVAL_OK && result.result.as.value.as.u32 == 42);
    clean_evaluation(&interpreter);
    clean_symbols(&interpreter);
    clean_expressions(&interpreter);
    free_program_metadata(&metadata);
    clean_source_registry(&registry);
  }
  interpreter.storage.expression_source_locations = locations;
  interpreter.storage.expression_source_location_capacity = 1024;

  // Generated includes contribute captured AST without consuming runtime slots.
  write_file(include_path, "id 41; descend x");
  const char *capture_include =
    "macro \"capture-include\" {args; local-define \"x\" 1; include \"included.confetti\"}; "
    "define \"CAPTURED\" {expand-macro \"capture-include\"}; "
    "macro-assert {expr-size CAPTURED == 2}; "
    "descend {expr-get CAPTURED 0 + expr-get CAPTURED 1}";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    interpreter.storage.expression_source_locations = mapped ? locations : NULL;
    interpreter.storage.expression_source_location_capacity = mapped ? 1024 : 0;
    registry = (SourceRegistry) { .dynamic = true };
    if (mapped) {
      assert(register_source_file(
        &registry,
        source_path,
        capture_include,
        strlen(capture_include),
        &main_id
      ));
    }
    assert(parse_confetti_source_with_includes_diagnostic_metadata(
      &interpreter,
      capture_include,
      strlen(capture_include),
      source_path,
      mapped ? &registry : NULL,
      &metadata,
      &error,
      &diagnostic
    ));
    assert(interpreter.expression_count == 1);
    assert(interpreter.expression_allocation_count == 0);
    assert(expressions[0].kind == EXPR_U32 && expressions[0].data == 42);
    clean_expressions(&interpreter);
    free_program_metadata(&metadata);
    clean_source_registry(&registry);
  }
  interpreter.storage.expression_source_locations = locations;
  interpreter.storage.expression_source_location_capacity = 1024;

  // An included splice can opt in to include-once before emitting its first
  // expression. The second include contributes nothing, and its definition
  // remains visible to later siblings in the parent splice.
  write_file(
    include_path,
    "macro-if true seq {seq {}; undefine \"ABSENT\"; instruction \"include-once\"; "
    "define \"FROM_SEQ\"; 20; 21} else {error \"excluded\"}"
  );
  const char *include_splice =
    "1 + {macro-if true seq {macro-repeat 2 {include \"included.confetti\"}; "
    "when-not-defined \"FROM_SEQ\" {error}} else {include \"missing.confetti\"}}";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    interpreter.storage.expression_source_locations = mapped ? locations : NULL;
    interpreter.storage.expression_source_location_capacity = mapped ? 1024 : 0;
    registry = (SourceRegistry) { .dynamic = true };
    if (mapped) {
      assert(register_source_file(
        &registry,
        source_path,
        include_splice,
        strlen(include_splice),
        &main_id
      ));
    }
    assert(parse_confetti_source_with_includes_diagnostic_metadata(
      &interpreter,
      include_splice,
      strlen(include_splice),
      source_path,
      mapped ? &registry : NULL,
      &metadata,
      &error,
      &diagnostic
    ));
    assert(interpreter.expression_count == 5); // List, `+`, and three operands.
    assert(metadata.instructions_count == 1);
    assert(strcmp(metadata.instructions->name, "include-once") == 0);
    result = evaluate(&interpreter, NULL, NULL);
    assert(result.kind == EVAL_OK);
    assert(result.result.as.value.as.u32 == 42);
    clean_evaluation(&interpreter);
    clean_symbols(&interpreter);
    clean_expressions(&interpreter);
    free_program_metadata(&metadata);
    clean_source_registry(&registry);
  }
  interpreter.storage.expression_source_locations = locations;
  interpreter.storage.expression_source_location_capacity = 1024;

  // Observe the flag changes on both sides of the include boundary. All six
  // predicates are true, including the host flag removed by the included file.
  ParseTimeDefinition include_host = { .name = "HOST" };
  write_file(
    include_path,
    "define \"FROM_INCLUDE\" {descend FROM_PARENT}; descend {FROM_INCLUDE == \"shared\"}; "
    "undefine \"FROM_PARENT\"; undefine \"HOST\"; descend {kind-of \"HOST\" == empty-kind}"
  );
  const char *included_condition =
    "define \"FROM_PARENT\" \"shared\"; "
    "+ {descend {kind-of \"FROM_INCLUDE\" == empty-kind}; include \"included.confetti\"; "
    "descend {FROM_INCLUDE == \"shared\"}; descend {kind-of \"FROM_PARENT\" == empty-kind}; "
    "descend {kind-of \"HOST\" == empty-kind}}";
  for (int mapped = 0; mapped <= 1; ++mapped) {
    interpreter.storage.expression_source_locations = mapped ? locations : NULL;
    interpreter.storage.expression_source_location_capacity = mapped ? 1024 : 0;
    registry = (SourceRegistry) { .dynamic = true };
    if (mapped) {
      assert(register_source_file(
        &registry,
        source_path,
        included_condition,
        strlen(included_condition),
        &main_id
      ));
    }
    assert(parse_confetti_source_with_includes_diagnostic_metadata_definitions(
      &interpreter,
      included_condition,
      strlen(included_condition),
      source_path,
      mapped ? &registry : NULL,
      &include_host,
      &metadata,
      &error,
      &diagnostic
    ));
    // One call, its name, and the six descended u32 literals.
    assert(interpreter.expression_count == 8);
    result = evaluate(&interpreter, NULL, NULL);
    assert(result.kind == EVAL_OK);
    assert(result.result.as.value.as.u32 == 6);
    clean_evaluation(&interpreter);
    clean_symbols(&interpreter);
    clean_expressions(&interpreter);
    free_program_metadata(&metadata);
    clean_source_registry(&registry);
  }
  interpreter.storage.expression_source_locations = locations;
  interpreter.storage.expression_source_location_capacity = 1024;

  // An included file can redefine a currently bound macro parameter.
  write_file(include_path, "define {str \"x\"; 42}");
  const char *included_shadow =
    "macro \"read\" args x {assert {descend {x == 1}}; "
    "include \"included.confetti\"; descend {id x}}; expand-macro \"read\" 1";
  registry = (SourceRegistry) { .dynamic = true };
  assert(register_source_file(
    &registry,
    source_path,
    included_shadow,
    strlen(included_shadow),
    &main_id
  ));
  assert(parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    &interpreter,
    included_shadow,
    strlen(included_shadow),
    source_path,
    &registry,
    NULL,
    &metadata,
    &error,
    &diagnostic
  ));
  result = evaluate(&interpreter, NULL, NULL);
  assert(result.kind == EVAL_OK);
  assert(result.result.as.value.as.u32 == 42);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);

  // Included syntax is freed before the enclosing invocation exits. Its
  // deferred registration must own the syntax and resolve definitions late.
  write_file(include_path, "macro-defer {descend LATE; undefine \"LATE\"}");
  const char *included_defer =
    "macro \"read\" args {include \"included.confetti\"; define \"LATE\" 42}; "
    "expand-macro \"read\"; macro-assert {kind-of \"LATE\" == empty-kind}";
  registry = (SourceRegistry) { .dynamic = true };
  assert(register_source_file(
    &registry,
    source_path,
    included_defer,
    strlen(included_defer),
    &main_id
  ));
  assert(parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    &interpreter,
    included_defer,
    strlen(included_defer),
    source_path,
    &registry,
    NULL,
    &metadata,
    &error,
    &diagnostic
  ));
  assert(interpreter.expression_count == 1);
  assert(expressions[0].kind == EXPR_U32 && expressions[0].data == 42);
  assert(registry.expression_macro_traces != NULL);
  const MacroExpansionTrace *defer_trace = registry.expression_macro_traces[0];
  assert(defer_trace != NULL && defer_trace->call_location.source_id == main_id);
  clean_expressions(&interpreter);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);

  // Generated includes share local definitions through explicit parse-time
  // operations but must not inherit the invoking macro’s named arguments.
  write_file(
    include_path,
    "local-define \"b\" {descend {a + 2}}; macro-assert {kind-of \"hidden\" == "
    "empty-kind}; macro-defer {macro-assert {b == 42}}; define \"BREF\" {descend "
    "{define-ref \"b\"}}"
  );
  const char *included_local =
    "macro \"read\" args hidden {local-define \"a\" 40; include \"included.confetti\"; "
    "macro-assert {get BREF == 42}; descend b}; expand-macro \"read\" 1; macro-assert "
    "{kind-of BREF == empty-kind}";
  registry = (SourceRegistry) { .dynamic = true };
  assert(register_source_file(
    &registry,
    source_path,
    included_local,
    strlen(included_local),
    &main_id
  ));
  assert(parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    &interpreter,
    included_local,
    strlen(included_local),
    source_path,
    &registry,
    NULL,
    &metadata,
    &error,
    &diagnostic
  ));
  assert(interpreter.expression_count == 1);
  assert(expressions[0].kind == EXPR_U32 && expressions[0].data == 42);
  clean_expressions(&interpreter);
  free_program_metadata(&metadata);
  clean_source_registry(&registry);

  assert(unlink(source_path) == 0);
  assert(unlink(macro_path) == 0);
  assert(unlink(include_path) == 0);
  assert(rmdir(dir) == 0);

  puts("AST macro parser tests passed");
  return 0;
}
