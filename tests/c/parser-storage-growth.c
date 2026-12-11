#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/source-registry.h"

#define EXPRESSION_LIMIT 10000u
#define ALLOCATION_LIMIT 1200u

// Compare every field rather than depending on the representation of padding.
static void compare_location(
  const ExpressionSourceLocation *a,
  const ExpressionSourceLocation *b
) {
  assert(a->source_id == b->source_id);
  assert(a->byte_offset == b->byte_offset);
  assert(a->line == b->line);
  assert(a->column == b->column);
}

static const MacroExpansionTrace* trace_at(const SourceRegistry *registry, uint32_t index) {
  if (index >= registry->expression_macro_trace_capacity) return NULL;
  return registry->expression_macro_traces[index];
}

static void compare_traces(const MacroExpansionTrace *a, const MacroExpansionTrace *b) {
  while (a != NULL && b != NULL) {
    compare_location(&a->call_location, &b->call_location);
    compare_location(&a->definition_location, &b->definition_location);
    a = a->parent;
    b = b->parent;
  }
  assert(a == NULL && b == NULL);
}

// One expansion crosses both original desktop capacities. Compare with a
// fixed, sufficiently large reference parse to catch stale parent/child links,
// deduplication mistakes, incorrect locations and provenance at growth edges.
static void check_large_program(bool mapped) {
  const char *source =
    "macro \"inner\" args {20 + 22}\n"
    "macro \"outer\" args {define \"i\" 0;\n"
    "  macro-repeat 800 seq {do {descend {str \"entry-\" {show i}}; 20 + 22};\n"
    "    define \"i\" {descend {i + 1}}};\n"
    "  expand-macro \"inner\"}\n"
    "do {0; 1 + 2}\n"
    "expand-macro \"outer\"\n"
    "42\n";
  Interpreter interpreters[2] = {0};
  SourceRegistry registries[2] = {0};
  EvalRuntimeAllocation runtime[2][4];
  uint32_t deferred[2][4];
  Symbol symbols[2][256];
  Expression *expressions = calloc(EXPRESSION_LIMIT, sizeof(*expressions));
  ExpressionSourceLocation *locations = calloc(EXPRESSION_LIMIT, sizeof(*locations));
  ExpressionAllocation *allocations = calloc(ALLOCATION_LIMIT, sizeof(*allocations));
  assert(expressions != NULL && locations != NULL && allocations != NULL);
  for (unsigned int i = 0; i < 2; ++i) {
    bool owned = i != 0;
    uint32_t initial = owned ? 2 : EXPRESSION_LIMIT;
    InterpreterStorage storage = {
      .expressions = owned ? NULL : expressions,
      .expression_capacity = initial,
      .expression_source_locations = mapped && !owned ? locations : NULL,
      .expression_source_location_capacity = mapped ? initial : 0,
      .expression_allocations = owned ? NULL : allocations,
      .expression_allocation_capacity = owned ? 1 : ALLOCATION_LIMIT,
      .runtime_allocations = runtime[i],
      .runtime_allocation_capacity = 4,
      .deferred_expression_indices = deferred[i],
      .deferred_expression_capacity = 4,
      .symbols = symbols[i],
      .symbol_capacity = 256,
    };
    InterpreterStorageGrowth growth = {
      .expressions_owned = owned,
      .expression_max_capacity = owned ? EXPRESSION_LIMIT : 0,
      .expression_allocations_owned = owned,
      .expression_allocation_max_capacity = owned ? ALLOCATION_LIMIT : 0,
    };
    Interpreter *interpreter = &interpreters[i];
    assert(configure_interpreter_storage_with_growth(interpreter, &storage, &growth));
    registries[i].dynamic = true;
    uint32_t id;
    assert(register_source_file(&registries[i], "growth.confetti", source, strlen(source), &id));
    assert(id == 0);
    char error[ERR_MSG_SIZE] = {0};
    bool success = parse_confetti_source_with_includes(
      interpreter,
      source,
      strlen(source),
      "growth.confetti",
      mapped ? &registries[i] : NULL,
      &error
    );
    if (!success) fprintf(stderr, "Parse failed: %s\n", error);
    assert(success);
    assert(interpreter->expression_count > 4096);
    assert(interpreter->expression_allocation_count > 512);
    if (mapped) {
      assert(
        interpreter->storage.expression_source_location_capacity ==
        interpreter->storage.expression_capacity
      );
      assert(trace_at(&registries[i], 0) == NULL);
      assert(trace_at(&registries[i], interpreter->expression_count - 1u) == NULL);
    }
    else {
      assert(interpreter->storage.expression_source_locations == NULL);
      assert(registries[i].expression_macro_traces == NULL);
    }
    EvalOutcome result = evaluate(interpreter, NULL, NULL);
    assert(result.kind == EVAL_OK && result.result.kind == SYM_VARIABLE);
    assert(result.result.as.value.type == TYPE_U32 && result.result.as.value.as.u32 == 42);
  }
  const Interpreter *fixed = &interpreters[0];
  Interpreter *growing = &interpreters[1];
  assert(fixed->expression_count == growing->expression_count);
  assert(fixed->expression_allocation_count == growing->expression_allocation_count);
  assert(growing->storage.expression_capacity == 8192);
  assert(growing->storage.expression_allocation_capacity == 1024);
  bool nested = false;
  for (uint32_t i = 0; i < fixed->expression_count; ++i) {
    const Expression *a = &fixed->storage.expressions[i];
    const Expression *b = &growing->storage.expressions[i];
    assert(a->kind == b->kind && a->first_child == b->first_child);
    assert(a->next == b->next && a->data == b->data);
    if (mapped) {
      const ExpressionSourceLocation *a_location = get_expression_source_location(fixed, i);
      const ExpressionSourceLocation *b_location = get_expression_source_location(growing, i);
      assert(a_location != NULL && b_location != NULL);
      compare_location(a_location, b_location);
      const MacroExpansionTrace *trace = trace_at(&registries[1], i);
      compare_traces(trace_at(&registries[0], i), trace);
      if (trace != NULL && trace->parent != NULL) nested = true;
    }
  }
  assert(nested == mapped);
  for (uint32_t i = 0; i < fixed->expression_allocation_count; ++i) {
    const ExpressionAllocation *a = get_expression_allocation(fixed, i);
    const ExpressionAllocation *b = get_expression_allocation(growing, i);
    assert(a->element_type == b->element_type && a->length == b->length);
    assert(a->size == b->size && memcmp(a->data, b->data, a->size) == 0);
  }

  // Reuse the expanded tables and registry. Old trace pointers must not be
  // attached to the new program even though expression indices start at zero.
  InterpreterStorage before = growing->storage;
  clean_evaluation(growing);
  clean_symbols(growing);
  clean_expressions(growing);
  const char *small = "42";
  // The host updates the root entry to describe the new borrowed source.
  registries[1].files[0].source = small;
  registries[1].files[0].length = strlen(small);
  char error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source_with_includes(
    growing,
    small,
    strlen(small),
    "growth.confetti",
    mapped ? &registries[1] : NULL,
    &error
  ));
  assert(growing->expression_count == 1);
  assert(growing->storage.expressions == before.expressions);
  assert(growing->storage.expression_allocations == before.expression_allocations);
  assert(growing->storage.expression_source_locations == before.expression_source_locations);
  assert(growing->storage.expression_capacity == before.expression_capacity);
  assert(trace_at(&registries[1], 0) == NULL);
  for (unsigned int i = 0; i < 2; ++i) {
    destroy_interpreter_storage(&interpreters[i]);
    clean_source_registry(&registries[i]);
  }
  free(expressions);
  free(locations);
  free(allocations);
}

// A non-power-of-two descriptor maximum is a hard limit on unique payloads,
// not on references to deduplicated strings. A failed parse remains reusable.
static void check_allocation_limit(bool own_expressions, bool own_allocations) {
  Interpreter interpreter = {0};
  Expression expressions[10];
  ExpressionAllocation allocations[3];
  EvalRuntimeAllocation runtime[1];
  uint32_t deferred[1];
  InterpreterStorage storage = {
    .expressions = own_expressions ? NULL : expressions,
    .expression_capacity = own_expressions ? 1 : 10,
    .expression_allocations = own_allocations ? NULL : allocations,
    .expression_allocation_capacity = own_allocations ? 1 : 3,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 1,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 1,
  };
  InterpreterStorageGrowth growth = {
    .expressions_owned = own_expressions,
    .expression_max_capacity = own_expressions ? 10 : 0,
    .expression_allocations_owned = own_allocations,
    .expression_allocation_max_capacity = own_allocations ? 3 : 0,
  };
  assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  char error[ERR_MSG_SIZE] = {0};
  const char *source = "\"a\"\n\"b\"\n\"c\"\n\"a\"";
  assert(parse_confetti_source(&interpreter, source, strlen(source), &error));
  assert(interpreter.expression_count == 4 && interpreter.expression_allocation_count == 3);
  assert(interpreter.storage.expression_allocation_capacity == 3);
  assert(interpreter.storage.expression_capacity == (own_expressions ? 4 : 10));
  if (!own_expressions) assert(interpreter.storage.expressions == expressions);
  if (!own_allocations) assert(interpreter.storage.expression_allocations == allocations);
  const char *overflow = "\"a\"\n\"b\"\n\"c\"\n\"d\"";
  assert(!parse_confetti_source(&interpreter, overflow, strlen(overflow), &error));
  assert(strstr(error, "Unable to allocate expression text") != NULL);
  assert(interpreter.expression_count == 0 && interpreter.expression_allocation_count == 0);
  assert(interpreter.storage.expression_allocation_capacity == 3);
  assert(interpreter.storage.expression_capacity == (own_expressions ? 4 : 10));
  if (!own_expressions) assert(interpreter.storage.expressions == expressions);
  if (!own_allocations) assert(interpreter.storage.expression_allocations == allocations);
  assert(parse_confetti_source(&interpreter, source, strlen(source), &error));
  destroy_interpreter_storage(&interpreter);
}

// A direct source expression emitted by an include inside nested macros
// must keep its source ID, include chain and both expansion sites after growth.
static void check_include_diagnostic(void) {
  char path[] = "/tmp/lispico-confetti-growth-XXXXXX";
  int fd = mkstemp(path);
  assert(fd >= 0);
  FILE *included = fdopen(fd, "w");
  assert(included != NULL);
  assert(fputs("do {do {1; 2}; do {\"a\"; \"b\"; 3}; assert false}\n", included) >= 0);
  assert(fclose(included) == 0);
  char source[512];
  int length = snprintf(
    source,
    sizeof(source),
    "macro \"inner\" args {include \"%s\"}\n"
    "macro \"outer\" args {expand-macro \"inner\"}\n"
    "expand-macro \"outer\"\n",
    path
  );
  assert(length > 0 && (size_t)length < sizeof(source));

  Interpreter interpreter = {0};
  SourceRegistry registry = { .dynamic = true };
  EvalRuntimeAllocation runtime[4];
  uint32_t deferred[4];
  Symbol symbols[256];
  InterpreterStorage storage = {
    .expression_capacity = 1,
    .expression_source_location_capacity = 1,
    .expression_allocation_capacity = 1,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 4,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 4,
    .symbols = symbols,
    .symbol_capacity = 256,
  };
  InterpreterStorageGrowth growth = {
    .expressions_owned = true,
    .expression_max_capacity = 128,
    .expression_allocations_owned = true,
    .expression_allocation_max_capacity = 64,
  };
  assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  uint32_t id;
  assert(register_source_file(&registry, "growth.confetti", source, (size_t)length, &id));
  assert(id == 0);
  char error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source_with_includes(
    &interpreter,
    source,
    (size_t)length,
    "growth.confetti",
    &registry,
    &error
  ));
  assert(interpreter.storage.expression_capacity > 1);
  EvalOutcome result = evaluate(&interpreter, NULL, NULL);
  assert(result.kind == EVAL_FAIL);
  uint32_t index = result.failure_expression_index;
  assert(index > 1 && index < interpreter.expression_count);
  const ExpressionSourceLocation *location = get_expression_source_location(&interpreter, index);
  assert(location != NULL && location->source_id == 1 && location->line == 1);
  const SourceFile *file = get_source_file(&registry, location->source_id);
  assert(file != NULL && strcmp(file->path, path) == 0);
  const MacroExpansionTrace *trace = trace_at(&registry, index);
  assert(trace != NULL && trace->parent != NULL && trace->parent->parent == NULL);
  assert(trace->call_location.line == 2 && trace->parent->call_location.line == 3);

  FILE *output = tmpfile();
  assert(output != NULL);
  print_source_include_trace(output, &registry, location->source_id);
  print_macro_expansion_trace(output, &registry, index);
  rewind(output);
  char line[256];
  assert(fgets(line, sizeof(line), output) != NULL);
  assert(strstr(line, "Included from growth.confetti:3:") != NULL);
  assert(fgets(line, sizeof(line), output) != NULL);
  assert(strstr(line, "Expanded from growth.confetti:2:") != NULL);
  assert(fgets(line, sizeof(line), output) != NULL);
  assert(strstr(line, "Expanded from growth.confetti:3:") != NULL);
  assert(fgets(line, sizeof(line), output) == NULL && feof(output));
  assert(fclose(output) == 0);
  destroy_interpreter_storage(&interpreter);
  clean_source_registry(&registry);
  assert(unlink(path) == 0);
}

// A source map without macros needs no provenance allocation at all. Once
// allocated, the provenance table need not cover later untraced expressions.
static void check_lazy_provenance(void) {
  const char *sources[] = {
    "macro-repeat 12 {1}",
    "macro \"one\" args {1}; expand-macro \"one\"; macro-repeat 12 {2}",
  };
  Interpreter interpreter = {0};
  SourceRegistry registry = { .dynamic = true };
  ExpressionAllocation allocations[1];
  EvalRuntimeAllocation runtime[1];
  uint32_t deferred[1];
  InterpreterStorage storage = {
    .expression_capacity = 1,
    .expression_source_location_capacity = 1,
    .expression_allocations = allocations,
    .expression_allocation_capacity = 1,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 1,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 1,
  };
  InterpreterStorageGrowth growth = {
    .expressions_owned = true,
    .expression_max_capacity = 32,
  };
  char error[ERR_MSG_SIZE] = {0};
  for (unsigned int i = 0; i < 2; ++i) {
    // Configure from the same tiny initial capacity for each independent parse.
    assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
    registry.dynamic = true;
    uint32_t id;
    const char *source = sources[i];
    assert(register_source_file(&registry, "growth.confetti", source, strlen(source), &id));
    assert(id == 0);
    assert(parse_confetti_source_with_includes(
      &interpreter,
      source,
      strlen(source),
      "growth.confetti",
      &registry,
      &error
    ));
    assert(interpreter.expression_count == (i == 0 ? 12 : 13));
    assert(interpreter.storage.expression_capacity == 16);
    assert(interpreter.storage.expression_source_location_capacity == 16);
    if (i == 0) {
      assert(registry.expression_macro_traces == NULL);
      assert(registry.expression_macro_trace_capacity == 0);
    }
    else {
      assert(registry.expression_macro_trace_capacity == 1);
      assert(trace_at(&registry, 0) != NULL);
      assert(trace_at(&registry, 1) == NULL);
    }
    destroy_interpreter_storage(&interpreter);
    clean_source_registry(&registry);
  }
}

int main(void) {
  check_large_program(false);
  check_large_program(true);
  check_include_diagnostic();
  check_lazy_provenance();
  for (unsigned int expressions = 0; expressions < 2; ++expressions)
    for (unsigned int allocations = 0; allocations < 2; ++allocations)
      check_allocation_limit(expressions != 0, allocations != 0);
  puts("Parser storage growth tests passed");
  return 0;
}
