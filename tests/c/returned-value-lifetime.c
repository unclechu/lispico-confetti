#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/stdlib-gc.h"

static void clear_program(Interpreter *interpreter) {
  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
  assert(interpreter->runtime_allocation_count == 0);
  assert(interpreter->expression_allocation_count == 0);
  assert(interpreter->symbol_count == 0);
  assert(interpreter->eval_outcome.result.kind == SYM_EMPTY);
}

static Datum run(Interpreter *interpreter, const char *source) {
  clear_program(interpreter);
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
  EvalOutcome outcome = evaluate(interpreter, NULL, NULL);
  if (outcome.kind != EVAL_OK) fprintf(stderr, "%s: %s\n", source, outcome.as.fail_msg);
  assert(outcome.kind == EVAL_OK);
  assert(interpreter->gc_roots == NULL);
  assert(interpreter->active_local_scope == NULL);
  assert(interpreter->function_call == NULL);
  return outcome.result;
}

static String check_string(Datum datum, const char *expected, size_t length) {
  assert(datum.kind == SYM_VARIABLE && datum.as.value.type == TYPE_STRING);
  String string = datum.as.value.as.string;
  assert(string.length == length);
  assert(string.data != NULL && string.base != NULL);
  assert(memcmp(string.data, expected, length) == 0);
  if (string.nul_terminated) assert(string.data[length] == '\0');
  return string;
}

static bool runtime_owned(const Interpreter *interpreter, const void *base) {
  for (uint32_t i = 0; i < interpreter->runtime_allocation_count; ++i)
    if (interpreter->storage.runtime_allocations[i].data == base) return true;
  return false;
}

static uint32_t collect(Interpreter *interpreter) {
  uint32_t before = interpreter->runtime_allocation_count;
  Datum result = std_gc(interpreter, NULL, 0);
  assert(result.kind == SYM_VARIABLE && result.as.value.type == TYPE_U32);
  assert(before - interpreter->runtime_allocation_count == result.as.value.as.u32);
  for (uint32_t i = 0; i < interpreter->runtime_allocation_count; ++i)
    assert(!interpreter->storage.runtime_allocations[i].marked);
  return result.as.value.as.u32;
}

// Remove symbol roots after evaluation, then keep only the returned value.
// A direct host call of std_gc does not overwrite eval_outcome.result.
static void keep_result(Interpreter *interpreter, uint32_t expected_allocations) {
  clean_symbols(interpreter);
  assert(allocate_runtime_data(interpreter, 7) != NULL); // Unreachable allocation.
  assert(collect(interpreter) >= 1);
  assert(interpreter->runtime_allocation_count == expected_allocations);
  assert(collect(interpreter) == 0);
}

static void release_result(Interpreter *interpreter, uint32_t expected_allocations) {
  interpreter->eval_outcome.result = (Datum) { .kind = SYM_EMPTY };
  assert(collect(interpreter) == expected_allocations);
  assert(interpreter->runtime_allocation_count == 0);
  // Do not inspect any former runtime-backed descriptor after this point.
}

static void check_numbers(Datum datum, bool immutable) {
  assert(datum.kind == SYM_ARRAY);
  Array array = datum.as.array;
  assert(array.element_type == TYPE_U32 && array.length == 3);
  assert(array.immutable_ref == immutable);
  assert(array.data == array.base && array.data != NULL);
  const uint32_t *numbers = array.data;
  assert(numbers[0] == 10 && numbers[1] == 20 && numbers[2] == 30);
}

static char host_text[] = "host-owned";
static uint32_t host_numbers[] = {7, 8, 9};

static void host_settings(EvalSettingsInterface *interface) {
  Symbol *symbol = interface->define_symbol(interface, "host-text", SYM_VARIABLE);
  assert(symbol != NULL);
  symbol->as.variable = (Value) { .type = TYPE_STRING, .as.string = {
    .data = host_text, .base = host_text, .length = sizeof(host_text) - 1,
    .immutable_ref = true, .nul_terminated = true,
  } };
  symbol = interface->define_symbol(interface, "host-numbers", SYM_ARRAY);
  assert(symbol != NULL);
  symbol->as.array = (Array) {
    .element_type = TYPE_U32, .length = 3, .data = host_numbers,
    .base = host_numbers, .immutable_ref = true,
  };
}

int main(void) {
  static Expression expressions[256] = {0};
  static ExpressionAllocation expression_allocations[128] = {0};
  static Symbol symbols[512] = {0};
  static EvalRuntimeAllocation allocations[128] = {0};
  static uint32_t deferred_indices[32] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 256,
    .expression_allocations = expression_allocations,
    .expression_allocation_capacity = 128,
    .symbols = symbols,
    .symbol_capacity = 512,
    .runtime_allocations = allocations,
    .runtime_allocation_capacity = 128,
    .deferred_expression_indices = deferred_indices,
    .deferred_expression_capacity = 32,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));

  Datum result = run(&interpreter, "42");
  keep_result(&interpreter, 0);
  assert(result.kind == SYM_VARIABLE && result.as.value.type == TYPE_U32);
  assert(result.as.value.as.u32 == 42);
  clear_program(&interpreter);
  // A scalar descriptor is self-contained, even after all cleanup.
  assert(result.as.value.as.u32 == 42);

  result = run(&interpreter, "\"a\\\\0b\"");
  String text = check_string(result, "a\0b", 3);
  assert(text.base == text.data && text.nul_terminated);
  assert(interpreter.expression_allocation_count == 1);
  assert(text.base == expression_allocations[0].data);
  assert(!runtime_owned(&interpreter, text.base));
  keep_result(&interpreter, 0);
  clean_evaluation(&interpreter);
  // Evaluation cleanup does not release parser-owned literal bytes.
  assert(check_string(result, "a\0b", 3).base == expression_allocations[0].data);
  char literal_copy[4];
  memcpy(literal_copy, text.data, sizeof(literal_copy));
  clean_expressions(&interpreter);
  assert(memcmp(literal_copy, "a\0b", sizeof(literal_copy)) == 0);

  result = run(&interpreter, "str \"a\" \"b\"");
  text = check_string(result, "ab", 2);
  assert(text.base == text.data && runtime_owned(&interpreter, text.base));
  keep_result(&interpreter, 1);
  check_string(result, "ab", 2);
  // A shallow host-held Datum does not keep an allocation alive by itself.
  release_result(&interpreter, 1);

  // A host can explicitly register a result as a temporary GC root when
  // it needs the value after the interpreter’s result slot changes.
  result = run(&interpreter, "str \"rooted\"");
  check_string(result, "rooted", 6);
  EvalGCRootFrame root = { .values = &result, .count = 1 };
  interpreter.gc_roots = &root;
  interpreter.eval_outcome.result = (Datum) { .kind = SYM_EMPTY };
  assert(collect(&interpreter) == 0);
  assert(interpreter.runtime_allocation_count == 1);
  check_string(result, "rooted", 6);
  interpreter.gc_roots = NULL;
  assert(collect(&interpreter) == 1);
  assert(interpreter.runtime_allocation_count == 0);

  result = run(&interpreter,
    "fn \"make\" do {local \"text\" {str \"local\"}; defer {gc}; return text}; make");
  text = check_string(result, "local", 5);
  assert(runtime_owned(&interpreter, text.base));
  keep_result(&interpreter, 1);
  check_string(result, "local", 5);
  release_result(&interpreter, 1);

  result = run(&interpreter, "arr 10 20 30");
  check_numbers(result, false);
  assert(runtime_owned(&interpreter, result.as.array.base));
  keep_result(&interpreter, 1);
  check_numbers(result, false);
  release_result(&interpreter, 1);

  result = run(&interpreter, "arr \"one\" \"t\\\\0wo\"");
  assert(result.kind == SYM_ARRAY && result.as.array.element_type == TYPE_STRING);
  assert(result.as.array.length == 2 && !result.as.array.immutable_ref);
  keep_result(&interpreter, 3);
  const String *items = result.as.array.data;
  assert(runtime_owned(&interpreter, result.as.array.base));
  assert(items[0].base != items[1].base);
  assert(runtime_owned(&interpreter, items[0].base));
  assert(runtime_owned(&interpreter, items[1].base));
  assert(items[0].length == 3 && memcmp(items[0].data, "one", 3) == 0);
  assert(items[1].length == 4 && memcmp(items[1].data, "t\0wo", 4) == 0);
  assert(items[0].nul_terminated && items[0].data[3] == '\0');
  assert(items[1].nul_terminated && items[1].data[4] == '\0');
  release_result(&interpreter, 3);

  result = run(&interpreter, "str-slice {str \"abcdef\"; id 2; id 3}");
  text = check_string(result, "cde", 3);
  assert(text.immutable_ref && !text.nul_terminated);
  assert(text.data == text.base + 2 && runtime_owned(&interpreter, text.base));
  keep_result(&interpreter, 1);
  check_string(result, "cde", 3);
  release_result(&interpreter, 1);

  // String-array descriptors must retain the backing of an interior view
  // as well as an expression-backed view that GC does not own.
  result = run(&interpreter,
    "arr {str-slice {str \"abcdef\"; id 1; id 3}; str-slice \"xyz\" 1 2}");
  assert(result.kind == SYM_ARRAY && result.as.array.element_type == TYPE_STRING);
  assert(result.as.array.length == 2);
  keep_result(&interpreter, 2);
  items = result.as.array.data;
  assert(items[0].immutable_ref && items[0].data == items[0].base + 1);
  assert(items[0].length == 3 && memcmp(items[0].data, "bcd", 3) == 0);
  assert(runtime_owned(&interpreter, items[0].base));
  assert(items[1].immutable_ref && items[1].length == 2);
  assert(memcmp(items[1].data, "yz", 2) == 0);
  assert(!runtime_owned(&interpreter, items[1].base));
  release_result(&interpreter, 2);

  result = run(&interpreter, "immutable-ref {arr 10 20 30}");
  check_numbers(result, true);
  keep_result(&interpreter, 1);
  check_numbers(result, true);
  release_result(&interpreter, 1);

  // Array range operations copy their storage; they are not array views.
  result = run(&interpreter, "arr-slice {arr 0 10 20 30 40; id 1; id 3}");
  keep_result(&interpreter, 1);
  check_numbers(result, false);
  release_result(&interpreter, 1);

  // Both source and explicit copy are live here; establish independence
  // before collecting the source, then verify only the copy survives.
  result = run(&interpreter, "var \"original\" {str \"abc\"}; copy {str-slice original 1 2}");
  text = check_string(result, "bc", 2);
  const Symbol *original = symbol_lookup(&interpreter, "original");
  assert(original != NULL && original->kind == SYM_VARIABLE);
  assert(original->as.variable.type == TYPE_STRING);
  assert(text.base != original->as.variable.as.string.base);
  assert(!text.immutable_ref && text.nul_terminated);
  keep_result(&interpreter, 1);
  check_string(result, "bc", 2);
  char host_copy[3];
  memcpy(host_copy, text.data, sizeof(host_copy));
  clear_program(&interpreter);
  assert(memcmp(host_copy, "bc", sizeof(host_copy)) == 0);

  // A copied array owns its descriptor buffer and mutable element bytes.
  result = run(&interpreter, "var \"original\" {arr \"one\" \"two\"}; copy original");
  assert(result.kind == SYM_ARRAY && result.as.array.element_type == TYPE_STRING);
  assert(result.as.array.length == 2);
  original = symbol_lookup(&interpreter, "original");
  assert(original != NULL && original->kind == SYM_ARRAY);
  assert(result.as.array.base != original->as.array.base);
  items = result.as.array.data;
  const String *original_items = original->as.array.data;
  for (uint32_t i = 0; i < 2; ++i) assert(items[i].base != original_items[i].base);
  keep_result(&interpreter, 3);
  assert(items[0].length == 3 && memcmp(items[0].data, "one", 3) == 0);
  assert(items[1].length == 3 && memcmp(items[1].data, "two", 3) == 0);
  release_result(&interpreter, 3);

  // A borrowed C buffer is never adopted merely because it is returned.
  clear_program(&interpreter);
  const char *source = "str-slice host-text 5 5";
  char error[ERR_MSG_SIZE] = {'\0'};
  assert(parse_confetti_source(&interpreter, source, strlen(source), &error));
  EvalOutcome outcome = evaluate(&interpreter, host_settings, NULL);
  assert(outcome.kind == EVAL_OK);
  text = check_string(outcome.result, "owned", 5);
  assert(text.base == host_text && text.data == host_text + 5);
  keep_result(&interpreter, 0);
  clear_program(&interpreter);
  assert(memcmp(host_text, "host-owned", sizeof(host_text)) == 0);
  source = "id host-numbers";
  assert(parse_confetti_source(&interpreter, source, strlen(source), &error));
  outcome = evaluate(&interpreter, host_settings, NULL);
  assert(outcome.kind == EVAL_OK && outcome.result.kind == SYM_ARRAY);
  assert(outcome.result.as.array.base == host_numbers);
  assert(outcome.result.as.array.immutable_ref);
  keep_result(&interpreter, 0);
  clear_program(&interpreter);
  assert(host_numbers[0] == 7 && host_numbers[1] == 8 && host_numbers[2] == 9);
  puts("Returned-value lifetime and ownership tests passed");
  return 0;
}
