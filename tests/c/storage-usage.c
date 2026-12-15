#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../lispico/src/storage-usage.h"

// Check the exact byte count even when the report also displays rounded units.
static void check_bytes(const char *report, const char *label, uintmax_t bytes) {
  const char *line = strstr(report, label);
  assert(line != NULL);
  const char *end = strchr(line, '\n');
  assert(end != NULL);
  char suffix[64];
  snprintf(
    suffix,
    sizeof(suffix),
    bytes >= 1024u ? "(%" PRIuMAX " bytes)" : "%" PRIuMAX " bytes",
    bytes
  );
  size_t length = strlen(suffix);
  assert((size_t)(end - line) > length);
  assert(*(end - length - 1u) == ' '); // The full number must match, not just its suffix.
  assert(memcmp(end - length, suffix, length) == 0);
}

static void read_report(FILE *stream, char *report, size_t capacity) {
  assert(fflush(stream) == 0);
  rewind(stream);
  size_t length = fread(report, 1, capacity - 1u, stream); // Leave room for NUL.
  assert(feof(stream) && !ferror(stream));
  report[length] = '\0';
  assert(fclose(stream) == 0);
}

int main(void) {
  Interpreter interpreter = {0};
  Expression expressions[8];
  ExpressionSourceLocation locations[8];
  ExpressionAllocation allocations[4];
  EvalRuntimeAllocation runtime[4];
  uint32_t deferred[4];
  Symbol symbols[8];
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 8,
    .expression_source_locations = locations,
    .expression_source_location_capacity = 8,
    .expression_allocations = allocations,
    .expression_allocation_capacity = 4,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 4,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 4,
    .symbols = symbols,
    .symbol_capacity = 8,
  };
  assert(configure_interpreter_storage(&interpreter, &storage));

  // Two expressions share one literal backing allocation with an embedded NUL.
  // An array descriptor contains references to those same bytes, not copies.
  const char text[] = {'a', '\0', 'b', '\0'};
  uint32_t text_index;
  assert(allocate_expression_data(
    &interpreter,
    text,
    sizeof(text),
    TYPE_STRING,
    3,
    &text_index
  ));
  const char *literal = allocations[text_index].data;
  String strings[2] = {
    {.data = literal, .base = literal, .length = 3, .nul_terminated = true},
    {.data = literal, .base = literal, .length = 3, .nul_terminated = true},
  };
  uint32_t array_index;
  assert(allocate_expression_data(
    &interpreter,
    strings,
    sizeof(strings),
    TYPE_STRING,
    2,
    &array_index
  ));
  for (uint32_t i = 0; i < 3; ++i) {
    uint32_t index;
    assert(allocate_expression(&interpreter, i == 2 ? EXPR_ARRAY : EXPR_STRING, &index));
    expressions[index].data = i == 2 ? array_index : text_index;
  }
  locations[0] = (ExpressionSourceLocation) {.line = 1, .column = 1};

  // Only the included source is owned by the registry. Its logical length is
  // much smaller than its buffer capacity, which must be counted in full.
  char source[1024] = "main";
  SourceRegistry registry = {.dynamic = true};
  uint32_t source_id;
  assert(register_source_file(&registry, "main", source, 4, &source_id));
  char *path = malloc(sizeof("included"));
  char *included = malloc(2048);
  assert(path != NULL && included != NULL);
  memcpy(path, "included", sizeof("included"));
  memset(included, 0, 2048);
  memcpy(included, "abc", 3);
  assert(register_owned_source_file_sized(&registry, path, included, 3, 2048, &source_id));
  assert(registry.files[source_id].allocation_size == 2048);

  const MacroExpansionTrace *trace = register_macro_expansion_trace(
    &registry,
    8,
    locations[0],
    locations[0],
    NULL
  );
  assert(trace != NULL);
  assert(set_expression_macro_trace(&registry, 0, trace));
  assert(set_expression_macro_trace(&registry, 1, trace));

  // Metadata has its own storage, independent of the expression allocations.
  ProgramMetadata metadata = {0};
  ProgramInstruction *instruction = calloc(1, sizeof(*instruction));
  ProgramMetadataArg *arg = calloc(1, sizeof(*arg));
  assert(instruction != NULL && arg != NULL);
  instruction->name = malloc(sizeof("custom"));
  char *arg_text = malloc(sizeof(text));
  assert(instruction->name != NULL && arg_text != NULL);
  memcpy(instruction->name, "custom", sizeof("custom"));
  memcpy(arg_text, text, sizeof(text));
  arg->value = (Value) {
    .type = TYPE_STRING,
    .as.string = {.data = arg_text, .length = 3},
  };
  instruction->args = arg;
  instruction->args_tail = arg;
  instruction->argc = 1;
  metadata.instructions = instruction;
  metadata.instructions_tail = instruction;
  metadata.instructions_count = 1;

  // Track a large numeric backing allocation and an array of String
  // descriptors. References in the symbol table must not double-count either.
  const size_t large_size = 1048576u; // 2^20 bytes, to exercise MiB formatting.
  void *large = allocate_runtime_data(&interpreter, large_size);
  String *array = allocate_runtime_data(&interpreter, sizeof(strings));
  char *runtime_string = allocate_runtime_data(&interpreter, sizeof(text));
  assert(large != NULL && array != NULL && runtime_string != NULL);
  memcpy(array, strings, sizeof(strings));
  memcpy(runtime_string, text, sizeof(text));
  // One element owns distinct runtime bytes; the other borrows the literal.
  array[0].data = runtime_string;
  array[0].base = runtime_string;
  Symbol *symbol = symbol_define(&interpreter, "strings", SYM_ARRAY);
  assert(symbol != NULL);
  symbol->as.array = (Array) {
    .element_type = TYPE_STRING,
    .data = array,
    .base = array,
    .length = 2,
  };
  Symbol *alias = symbol_define(&interpreter, "alias", SYM_ARRAY);
  assert(alias != NULL);
  alias->as.array = symbol->as.array;

  // Calculate the expected total from actual allocations, independent of the
  // report’s formatting and traversal. Use sizeof for portability across ABIs.
  uintmax_t expression_bytes = sizeof(text) + sizeof(strings);
  uintmax_t source_bytes = 2048u + sizeof("included");
  uintmax_t metadata_bytes = sizeof(*instruction) + sizeof(*arg) + sizeof("custom") + sizeof(text);
  uintmax_t parser_bytes =
    sizeof(expressions) + sizeof(locations) + sizeof(allocations) + expression_bytes +
    sizeof(source) + (registry.capacity * sizeof(SourceFile)) + source_bytes +
    (8u * sizeof(*registry.expression_macro_traces)) + sizeof(*trace) + metadata_bytes;
  uintmax_t runtime_bytes =
    sizeof(symbols) + sizeof(runtime) + sizeof(deferred) + large_size + sizeof(strings) +
    sizeof(text);
#if EVAL_JUMP_CACHE_ENTRY_COUNT > 0
  runtime_bytes += sizeof(interpreter.jump_cache) + sizeof(interpreter.jump_cache_replace_way);
#endif

#if EVAL_SCOPED_HASH_CACHE_ENTRY_COUNT > 0
  runtime_bytes += sizeof(interpreter.scoped_hash_cache);
  runtime_bytes += sizeof(interpreter.scoped_hash_cache_replace_way);
#endif
#if EVAL_SYMBOL_INDEX_CACHE_ENTRY_COUNT > 0
  runtime_bytes += sizeof(interpreter.symbol_index_cache);
  runtime_bytes += sizeof(interpreter.symbol_index_cache_replace_way);
#endif

  char report[4096];
  FILE *stream = tmpfile();
  assert(stream != NULL);
  print_interpreter_storage_usage(
    stream,
    &interpreter,
    &registry,
    &metadata,
    4,
    sizeof(source),
    true
  );
  read_report(stream, report, sizeof(report));
  assert(strstr(report, "Expressions: 3 / 8 entries") != NULL);
  assert(strstr(report, "Expression allocation table: 2 / 4 entries") != NULL);
  assert(strstr(report, "Expression source locations: 1 / 8 entries") != NULL);
  assert(strstr(report, "Macro provenance table: 2 / 8 entries") != NULL);
  assert(strstr(report, "Symbols: 2 / 8 entries") != NULL);
  assert(strstr(report, "Runtime allocation table: 3 / 4 entries") != NULL);
  assert(strstr(report, "1.00 MiB (") != NULL);
  assert(strstr(report, "1.00 KiB (1024 bytes)") != NULL);
  check_bytes(report, "Expression data:", expression_bytes);
  check_bytes(report, "Included source buffers and paths:", source_bytes);
  check_bytes(report, "Macro expansion traces:", sizeof(*trace));
  check_bytes(report, "Program instructions:", metadata_bytes);
  check_bytes(report, "Runtime data:", large_size + sizeof(strings) + sizeof(text));
  check_bytes(report, "Parser total:", parser_bytes);
  check_bytes(report, "Runtime total:", runtime_bytes);
  check_bytes(report, "Total storage:", parser_bytes + runtime_bytes);

  // A rendering-only report must omit all evaluator storage, without changing
  // the interpreter or its allocation counts.
  stream = tmpfile();
  assert(stream != NULL);
  print_interpreter_storage_usage(
    stream,
    &interpreter,
    &registry,
    &metadata,
    4,
    sizeof(source),
    false
  );
  read_report(stream, report, sizeof(report));
  assert(strstr(report, "Runtime storage:") == NULL);
  assert(strstr(report, "Symbols:") == NULL);
  check_bytes(report, "Total storage:", parser_bytes);
  assert(interpreter.expression_count == 3);
  assert(interpreter.runtime_allocation_count == 3);
  assert(interpreter.symbol_count == 2);

  free_program_metadata(&metadata);
  clean_source_registry(&registry);
  destroy_interpreter_storage(&interpreter);
  puts("Storage usage accounting tests passed");
  return 0;
}
