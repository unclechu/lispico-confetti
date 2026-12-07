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
  if (!success) fprintf(stderr, "Parse failed: %s\n", error);
  assert(success);
  assert(metadata.instructions_count == instruction_count);
  EvalOutcome result = evaluate(interpreter, NULL, NULL);
  if (result.kind != EVAL_OK)
    fprintf(stderr, "Evaluation failed: %s\n", result.as.fail_msg);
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
  assert(!parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    interpreter,
    source,
    strlen(source),
    NULL,
    mapped ? &registry : NULL,
    NULL,
    &metadata,
    &error,
    &diagnostic
  ));
  bool matches = exact ? strcmp(error, expected) == 0 : strstr(error, expected) != NULL;
  if (!matches)
    fprintf(stderr, "Expected: %s\nActual: %s\n", expected, error);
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
    "macro \"one\" args \"x\" {+ x 1}; expand-macro \"one\" {expand-macro \"one\" 40}",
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
  check_parse_failure(
    &interpreter,
    "macro \"x\" args {id 1}; macro \"x\" args {id 2}",
    "already defined",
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
    "macro \"x\" args {expand-macro \"y\"}; macro \"y\" args {expand-macro \"x\"}; expand-macro \"x\"",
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
      "error {str \"never\"}",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error {type s 42}",
      "(error) arguments must be parse-time strings",
      mapped,
      true
    );
    check_parse_failure_impl(
      &interpreter,
      "error {instruction \"never\"}",
      "(error) arguments must be parse-time strings",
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
      "macro \"bad\" args x {error x}; expand-macro \"bad\" {str \"not literal\"}",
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
    "macro \"with-include\" args {include \"included.confetti\"}; + 1 {expand-macro \"with-include\"}";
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
  write_file(macro_path, "macro \"inner\" args {error \"expanded\"}; macro \"outer\" args {expand-macro \"inner\"}");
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

  assert(unlink(source_path) == 0);
  assert(unlink(macro_path) == 0);
  assert(unlink(include_path) == 0);
  assert(rmdir(dir) == 0);

  puts("AST macro parser tests passed");
  return 0;
}
