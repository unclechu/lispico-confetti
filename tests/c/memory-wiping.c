#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../lispico/src/c-string.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/stdlib-gc.h"
#include "../../lispico/src/storage.h"
#include "../../lispico/src/wipe-memory.h"
#include "../../confetti/confetti.h"

// The companion .env enables GNU-compatible linker wrappers for this test
// executable only. No production allocator hooks or post-free reads are used.
// Track requested sizes independently of the interpreter’s allocation tables.
#define MAX_TRACKED_ALLOCATIONS 2048u
#define POISON_BYTE 0xa5

typedef struct {
  uintptr_t address;
  size_t size;
  bool freed;
  bool requires_wipe;
} TrackedAllocation;

static TrackedAllocation tracked[MAX_TRACKED_ALLOCATIONS];
static size_t allocated_count;
static size_t freed_count;
static size_t allocation_attempts;
static size_t successful_reallocations;
static size_t fail_at;
static bool tracking;
static bool inside_confetti;

// The dependency’s default allocator does not promise secure wiping. Track
// its allocations for exact releases, but distinguish them from Lispico’s
// text, runtime, metadata and macro allocations. Only the test executable
// uses these wrappers; neither dependency is modified.
conf_unit* __real_conf_parse(const char *source, const conf_options *options, conf_error *error);
void __real_conf_free(conf_unit *unit);

conf_unit* __wrap_conf_parse(const char *source, const conf_options *options, conf_error *error) {
  assert(!inside_confetti);
  inside_confetti = true;
  conf_unit *unit = __real_conf_parse(source, options, error);
  inside_confetti = false;
  return unit;
}

void __wrap_conf_free(conf_unit *unit) {
  assert(!inside_confetti);
  inside_confetti = true;
  __real_conf_free(unit);
  inside_confetti = false;
}

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void *data, size_t size);
void __real_free(void *data);

static void record_allocation(void *data, size_t size, bool requires_wipe) {
  if (!tracking || data == NULL) return;
  assert(allocated_count < MAX_TRACKED_ALLOCATIONS);
  tracked[allocated_count++] = (TrackedAllocation) {
    .address = (uintptr_t)data,
    .size = size,
    .requires_wipe = requires_wipe,
  };
}

static bool reject_allocation(void) {
  if (!tracking) return false;
  ++allocation_attempts;
  return fail_at != 0 && allocation_attempts == fail_at;
}

void* __wrap_malloc(size_t size) {
  if (reject_allocation()) return NULL;
  void *data = __real_malloc(size);
  if (tracking && data != NULL) {
    // Force even unused capacity and padding to start with nonzero bytes.
    memset(data, POISON_BYTE, size);
    record_allocation(data, size, !inside_confetti);
  }
  return data;
}

void* __wrap_calloc(size_t count, size_t size) {
  if (reject_allocation()) return NULL;
  void *data = __real_calloc(count, size);
  if (data != NULL && tracking) {
    assert(size == 0 || count <= SIZE_MAX / size);
    record_allocation(data, count * size, !inside_confetti);
  }
  return data;
}

// The translator’s growable descriptor arrays use realloc(), and are not
// documented as wiped on release. Track old and new allocations independently,
// including failures that leave the original buffer owned by the caller.
static TrackedAllocation *find_live_address(const void *data) {
  size_t i = allocated_count;
  while (i != 0 && tracked[i - 1].address != (uintptr_t)data) --i;
  assert(i != 0);
  TrackedAllocation *allocation = &tracked[i - 1];
  assert(!allocation->freed);
  return allocation;
}

void* __wrap_realloc(void *data, size_t size) {
  if (!tracking) return __real_realloc(data, size);
  assert(size != 0);
  if (reject_allocation()) return NULL;
  TrackedAllocation *old = data == NULL ? NULL : find_live_address(data);
  // Only the translator’s scratch arrays are expected to use realloc.
  if (old != NULL) assert(!old->requires_wipe);
  void *replacement = __real_realloc(data, size);
  if (replacement == NULL) return NULL;
  if (old != NULL) {
    old->freed = true;
    ++freed_count;
    ++successful_reallocations;
  }
  record_allocation(replacement, size, false);
  return replacement;
}

void __wrap_free(void *data) {
  if (tracking && data != NULL) {
    TrackedAllocation *allocation = find_live_address(data);
    size_t i = (size_t)(allocation - tracked) + 1u;
    // The dependency must not free a Lispico-owned allocation. Its own
    // allocations and translation scratch arrays have no wiping promise.
    if (inside_confetti) assert(!allocation->requires_wipe);
    const unsigned char *bytes = data;
    for (size_t j = 0; allocation->requires_wipe && j < allocation->size; ++j) {
      if (bytes[j] != 0)
        fprintf(
          stderr,
          "Allocation %zu (%zu bytes) was not wiped at byte %zu\n",
          i - 1,
          allocation->size,
          j
        );
      assert(bytes[j] == 0);
    }
    allocation->freed = true;
    ++freed_count;
  }
  __real_free(data);
}

static void begin_tracking(size_t failing_attempt) {
  assert(!tracking);
  allocated_count = 0;
  freed_count = 0;
  allocation_attempts = 0;
  successful_reallocations = 0;
  fail_at = failing_attempt;
  tracking = true;
}

static size_t live_count(void) {
  assert(freed_count <= allocated_count);
  return allocated_count - freed_count;
}

static size_t find_live(const void *data, size_t size) {
  for (size_t i = allocated_count; i != 0; --i) {
    if (!tracked[i - 1].freed && tracked[i - 1].address == (uintptr_t)data) {
      assert(tracked[i - 1].size == size);
      assert(tracked[i - 1].requires_wipe);
      return i - 1;
    }
  }
  assert(false);
  return 0;
}

static void end_tracking(void) {
  assert(tracking);
  assert(allocated_count != 0);
  assert(live_count() == 0);
  for (size_t i = 0; i < allocated_count; ++i) assert(tracked[i].freed);
  tracking = false;
}

static void check_wipe_memory(void) {
  unsigned char buffer[4098];
  const size_t sizes[] = {0, 1, 2, 3, 7, 16, 31, 64, 255, 4096};
  for (size_t i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i) {
    memset(buffer, POISON_BYTE, sizeof(buffer));
    // Use an interior, potentially unaligned address and check both guards.
    wipe_memory(buffer + 1, sizes[i]);
    for (size_t j = 0; j < sizeof(buffer); ++j)
      assert(buffer[j] == (j != 0 && j <= sizes[i] ? 0 : POISON_BYTE));
  }
  wipe_memory(NULL, 0);
}

static uint32_t collect(Interpreter *interpreter) {
  Datum result = std_gc(interpreter, NULL, 0);
  assert(result.kind == SYM_VARIABLE && result.as.value.type == TYPE_U32);
  return result.as.value.as.u32;
}

static void clear_program(Interpreter *interpreter) {
  clean_evaluation(interpreter);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
  assert(interpreter->runtime_allocation_count == 0);
  assert(interpreter->expression_allocation_count == 0);
}

static void check_runtime_buffers(Interpreter *interpreter) {
  begin_tracking(0);
  // The zero-length request still owns a one-byte allocation.
  void *empty = allocate_runtime_data(interpreter, 0);
  assert(empty != NULL);
  size_t empty_id = find_live(empty, 1);
  char *data = allocate_runtime_data(interpreter, 67);
  assert(data != NULL);
  size_t data_id = find_live(data, 67);
  memcpy(data + 5, "view", 4);
  // GC must use the backing allocation’s size, not the visible slice length.
  interpreter->eval_outcome.result = (Datum) {
    .kind = SYM_VARIABLE,
    .as.value = { .type = TYPE_STRING, .as.string = {
      .data = data + 5, .base = data, .length = 4, .immutable_ref = true,
    } },
  };
  char *adopted = malloc(129);
  assert(adopted != NULL);
  memcpy(adopted, "adopted", 8);
  assert(adopt_runtime_data(interpreter, adopted, 129));
  size_t adopted_id = find_live(adopted, 129);
  assert(live_count() == 3);
  assert(collect(interpreter) == 2);
  assert(tracked[empty_id].freed && tracked[adopted_id].freed);
  assert(!tracked[data_id].freed && live_count() == 1);
  assert(memcmp(data + 5, "view", 4) == 0);
  assert((unsigned char)data[0] == POISON_BYTE);
  assert((unsigned char)data[66] == POISON_BYTE);
  assert(collect(interpreter) == 0);

  // Cleanup must also wipe retained allocations and adopted buffers.
  adopted = malloc(33);
  assert(adopted != NULL);
  assert(adopt_runtime_data(interpreter, adopted, 33));
  size_t final_id = find_live(adopted, 33);
  clean_evaluation(interpreter);
  assert(tracked[data_id].freed && tracked[final_id].freed);
  assert(interpreter->runtime_allocation_count == 0);
  clean_evaluation(interpreter);
  end_tracking();
}

static void check_evaluated_buffers(Interpreter *interpreter, bool fail) {
  begin_tracking(0);
  const char *source = fail
    ? "var \"text\" {str \"secret\"}; arr \"one\" \"two\"; id missing"
    : "var \"text\" {str \"secret\"}; var \"numbers\" {arr 1 2 3}; arr \"one\" \"t\\\\0wo\"";
  char error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
  size_t expression_count = interpreter->expression_allocation_count;
  assert(expression_count != 0 && live_count() == expression_count);
  for (uint32_t i = 0; i < expression_count; ++i) {
    const ExpressionAllocation *allocation = &interpreter->storage.expression_allocations[i];
    find_live(allocation->data, allocation->size);
  }
  EvalOutcome outcome = evaluate(interpreter, NULL, NULL);
  assert(outcome.kind == (fail ? EVAL_FAIL : EVAL_OK));
  assert(interpreter->runtime_allocation_count >= 4);
  assert(live_count() == expression_count + interpreter->runtime_allocation_count);
  for (uint32_t i = 0; i < interpreter->runtime_allocation_count; ++i) {
    const EvalRuntimeAllocation *allocation = &interpreter->storage.runtime_allocations[i];
    find_live(allocation->data, allocation->size);
  }
  if (!fail) {
    assert(outcome.result.kind == SYM_ARRAY && outcome.result.as.array.element_type == TYPE_STRING);
    assert(outcome.result.as.array.length == 2);
    const String *strings = outcome.result.as.array.data;
    assert(memcmp(strings[1].data, "t\0wo", 4) == 0);
    clean_symbols(interpreter);
    assert(collect(interpreter) >= 2); // Scalar string and numeric array.
    assert(interpreter->runtime_allocation_count == 3);
    assert(live_count() == expression_count + 3);
    assert(memcmp(strings[0].data, "one", 3) == 0);
    assert(memcmp(strings[1].data, "t\0wo", 4) == 0);
    interpreter->eval_outcome.result = (Datum) { .kind = SYM_EMPTY };
    assert(collect(interpreter) == 3); // Descriptor buffer and both strings.
    assert(live_count() == expression_count);

    // Re-evaluate the same parsed program twice; evaluate() itself releases
    // the previous run’s runtime buffers before starting a new evaluation.
    assert(evaluate(interpreter, NULL, NULL).kind == EVAL_OK);
    size_t before = freed_count;
    size_t previous_runtime_count = interpreter->runtime_allocation_count;
    assert(evaluate(interpreter, NULL, NULL).kind == EVAL_OK);
    assert(freed_count >= before + previous_runtime_count);
  }
  clean_evaluation(interpreter);
  assert(live_count() == expression_count);
  clean_symbols(interpreter);
  clean_expressions(interpreter);
  clean_expressions(interpreter);
  end_tracking();
}

// Recursive activation snapshots are heap allocations outside the runtime
// allocation table. Use scalar locals so any evaluation-time allocations
// must be temporary snapshots, not strings or arrays.
static void check_saved_locals(Interpreter *interpreter, bool fail) {
  begin_tracking(0);
  const char *source = fail
    ? "fn \"recurse\" args \"n\" do {local \"x\" n; "
      "if {> n 0} then {recurse {- n 1}} else {id missing}; "
      "id x}; "
      "recurse 3"
    : "fn \"recurse\" args \"n\" do {local \"x\" n; "
      "if {> n 0} then {recurse {- n 1}}; "
      "assert {== x n}; "
      "id x}; "
      "recurse 3";
  char error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(interpreter, source, strlen(source), &error));
  size_t expression_count = interpreter->expression_allocation_count;
  assert(live_count() == expression_count);
  size_t before = allocated_count;
  EvalOutcome outcome = evaluate(interpreter, NULL, NULL);
  assert(outcome.kind == (fail ? EVAL_FAIL : EVAL_OK));
  assert(allocated_count > before);
  assert(interpreter->runtime_allocation_count == 0);
  assert(interpreter->active_local_scope == NULL);
  assert(live_count() == expression_count);
  // Snapshots must already have been freed during unwinding, not by cleanup.
  for (size_t i = before; i < allocated_count; ++i) assert(tracked[i].freed);
  clear_program(interpreter);
  end_tracking();
}

// More than 32 arguments force the translator’s scratch arrays to grow.
// This is parsed but not evaluated, so the evaluator’s argument limit is
// deliberately irrelevant. Repeated text keeps the final literal count small.
static const char metadata_source[] =
  "macro \"variadic-clean\" var-args prefix {macro-defer {macro-assert "
  "{macro-get-arg 1 == \"owned\"}}; macro-assert {argc == 2}; "
  "macro-assert {type-is {macro-get-arg 1; id expr}}; "
  "macro-assert {type-is {descend {macro-get-arg 1}; id s}}; macro-assert "
  "{str {id prefix; macro-get-arg 1} == \"xowned\"}}; expand-macro "
  "\"variadic-clean\" {\"x\"; str \"own\" \"ed\"}; "
  "define \"LOOP-I\" 0; macro-repeat 2 seq {define \"LOOP-TEXT\" {str \"own\" \"ed\"}; "
  "define \"LOOP-I\" {LOOP-I + 1}}; macro-while LOOP-I > 0 seq {"
  "macro-assert {str-size LOOP-TEXT == 5}; define \"LOOP-I\" {LOOP-I - 1}}; "
  "undefine \"LOOP-I\"; undefine \"LOOP-TEXT\"; "
  "macro-if {str-len {str \"ow\" \"ned\"} == 5} seq {"
  "define \"CONDITIONAL\" \"owned\"; macro-if true {undefine \"CONDITIONAL\"}} "
  "else {error \"excluded\"}; "
  "macro \"cleanup\" args key {macro-defer {undefine key}; "
  "macro-defer {macro-assert {get key == \"owned\"}}; "
  "define {id key; str \"own\" \"ed\"}}; "
  "expand-macro \"cleanup\" \"TEMPORARY\"; "
  "macro-assert {str-char {str \"a\" \"b\"; 0 + 1} == 98}; "
  "macro-assert {xor {not 0; 0}}; "
  "undefine \"HOST\"; define \"HOST\"; undefine \"HOST\"; "
  "define \"TEMP\" \"a\\\\0b\"; define \"TEMP\" {str TEMP \"c\"}; "
  "define \"HOST\" TEMP; define \"COPY\" HOST; undefine \"HOST\"; "
  "undefine \"TEMP\"; undefine \"COPY\"; "
  "define \"FLAG\"; "
  "macro {str \"e\" \"mit\"; args \"x\"; "
  "when-defined {str \"FL\" \"AG\"; instruction \"macro-meta\" x}}; "
  "expand-macro {str \"e\" \"mit\"; \"m\\\\0eta\"}; "
  "instruction {str \"ho\" \"st\"; "
  "str \"arg\\\\x00\" \"tail\"; 20 + 22; -2; 1.5}; "
  "instruction \"empty\" \"\"; "
  "str \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" "
  "\"literal\" "
  "\"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" "
  "\"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" "
  "\"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" \"literal\" "
  "\"x\\\\0y\"";

static size_t check_metadata(Interpreter *interpreter, size_t failing_attempt) {
  begin_tracking(failing_attempt);
  ProgramMetadata metadata = {0};
  char error[ERR_MSG_SIZE] = {0};
  ParseTimeDefinition host = { .name = "HOST" };
  bool success = parse_confetti_source_with_definitions(
    interpreter,
    metadata_source,
    sizeof(metadata_source) - 1u, // -1 excludes the terminating `\0`.
    &host,
    &metadata,
    &error
  );
  assert(strcmp(host.name, "HOST") == 0 && host.next == NULL);
  if (failing_attempt == 0) {
    if (!success) fprintf(stderr, "%s\n", error);
    assert(success);
    assert(metadata.instructions_count == 3);
    size_t metadata_allocations = 0;
    for (const ProgramInstruction *instruction = metadata.instructions;
      instruction != NULL; instruction = instruction->next
    ) {
      find_live(instruction, sizeof(*instruction));
      find_live(instruction->name, strlen(instruction->name) + 1);
      metadata_allocations += 2;
      for (const ProgramMetadataArg *arg = instruction->args; arg != NULL; arg = arg->next) {
        find_live(arg, sizeof(*arg));
        ++metadata_allocations;
        if (arg->value.type == TYPE_STRING) {
          find_live(arg->value.as.string.data, arg->value.as.string.length + 1);
          ++metadata_allocations;
        }
      }
    }
    assert(metadata_allocations == 15);
    assert(freed_count != 0); // Macro trees, bindings and compile-time flags.
    assert(successful_reallocations >= 3); // Syntax expressions, sites and texts.
    assert(live_count() == metadata_allocations + interpreter->expression_allocation_count);
    size_t expression_count = interpreter->expression_allocation_count;
    assert(expression_count == 3);
    free_program_metadata(&metadata);
    assert(live_count() == expression_count);
    clean_expressions(interpreter);
  } else {
    if (success || error[0] == '\0') fprintf(stderr, "Allocation failure at %zu: %s\n", failing_attempt, error);
    assert(!success && error[0] != '\0');
    assert(allocation_attempts >= failing_attempt);
    assert(interpreter->expression_allocation_count == 0);
    assert(interpreter->expression_count == 0);
    if (live_count() != 0) fprintf(stderr, "Allocation failure %zu left %zu live buffers\n", failing_attempt, live_count());
    assert(live_count() == 0);
  }
  assert(metadata.instructions == NULL && metadata.instructions_tail == NULL);
  assert(metadata.instructions_count == 0);
  free_program_metadata(&metadata);
  clean_expressions(interpreter);
  // The first allocation can fail before any memory was acquired.
  if (failing_attempt == 1) {
    assert(allocated_count == 0 && freed_count == 0);
    tracking = false;
  } else end_tracking();
  return allocation_attempts;
}

static void check_parse_failure(Interpreter *interpreter) {
  begin_tracking(0);
  ProgramMetadata metadata = {0};
  char error[ERR_MSG_SIZE] = {0};
  const char *source = "instruction \"old\" \"secret\"; id \"old\"";
  assert(parse_confetti_source_with_metadata(interpreter, source, strlen(source), &metadata, &error));
  assert(live_count() == 5);
  source = "instruction \"partial\" \"s\\\\0ecret\" 42; id \"new\"; instruction \"bad\" \"\\\\q\"";
  assert(!parse_confetti_source_with_metadata(interpreter, source, strlen(source), &metadata, &error));
  assert(error[0] != '\0');
  assert(metadata.instructions_count == 0 && interpreter->expression_allocation_count == 0);
  assert(live_count() == 0);
  free_program_metadata(&metadata);
  clean_expressions(interpreter);
  end_tracking();
}

// The intentional diagnostic and every allocation failure on the way to it
// must release the complete temporary syntax tree and all partial program state.
static size_t check_error_cleanup(
  Interpreter *interpreter,
  const char *source,
  const char *expected,
  size_t failing_attempt
) {
  begin_tracking(failing_attempt);
  ProgramMetadata metadata = {0};
  char error[ERR_MSG_SIZE] = {0};
  assert(!parse_confetti_source_with_metadata(interpreter, source, strlen(source), &metadata, &error));
  if (failing_attempt == 0) assert(strstr(error, expected) != NULL);
  else assert(error[0] != '\0');
  assert(interpreter->expression_count == 0 && interpreter->expression_allocation_count == 0);
  assert(metadata.instructions_count == 0);
  assert(live_count() == 0);
  free_program_metadata(&metadata);
  clean_expressions(interpreter);
  if (failing_attempt == 1) {
    assert(allocated_count == 0 && freed_count == 0);
    tracking = false;
  } else end_tracking();
  return allocation_attempts;
}

static void check_c_string(void) {
  begin_tracking(0);
  char host[] = "abcdef";
  CString copy = {0};
  assert(string_to_c_string((String) {
    .data = host + 1, .base = host, .length = 3, .immutable_ref = true,
  }, &copy));
  assert(copy.owned && memcmp(copy.data, "bcd", 4) == 0);
  find_live(copy.data, 4);
  clean_c_string(&copy);
  clean_c_string(&copy);
  assert(live_count() == 0);
  assert(string_to_c_string((String) {
    .data = host, .base = host, .length = 6, .nul_terminated = true,
  }, &copy));
  assert(!copy.owned && copy.data == host);
  clean_c_string(&copy);
  assert(memcmp(host, "abcdef", sizeof(host)) == 0);
  end_tracking();
}

int main(void) {
  static Expression expressions[256] = {0};
  static ExpressionAllocation expression_allocations[128] = {0};
  static Symbol symbols[512] = {0};
  static EvalRuntimeAllocation runtime_allocations[128] = {0};
  static uint32_t deferred_indices[32] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 256,
    .expression_allocations = expression_allocations,
    .expression_allocation_capacity = 128,
    .symbols = symbols,
    .symbol_capacity = 512,
    .runtime_allocations = runtime_allocations,
    .runtime_allocation_capacity = 128,
    .deferred_expression_indices = deferred_indices,
    .deferred_expression_capacity = 32,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));
  check_wipe_memory();
  check_runtime_buffers(&interpreter);
  check_evaluated_buffers(&interpreter, false);
  check_evaluated_buffers(&interpreter, true);
  check_saved_locals(&interpreter, false);
  check_saved_locals(&interpreter, true);
  size_t attempts = check_metadata(&interpreter, 0);
  for (size_t i = 1; i <= attempts; ++i) check_metadata(&interpreter, i);
  check_parse_failure(&interpreter);
  assert(setenv("LISPICO_MACRO_TEST_PRESENT", "owned", 1) == 0);
  assert(setenv("LISPICO_MACRO_TEST_EMPTY", "", 1) == 0);
  assert(unsetenv("LISPICO_MACRO_TEST_MISSING") == 0);
  const struct {
    const char *source;
    const char *expected;
  } error_sources[] = {
    {
      "macro \"abort-varargs\" var-args x {macro-defer {error \"pending\"}; "
      "macro-get-arg 0; macro-get-arg 2}; expand-macro \"abort-varargs\" \"owned\"",
      "out of bounds"
    },
    {
      "macro \"loop-abort\" args {define \"i\" 0; "
      "macro-repeat 3 seq {macro-defer {error \"pending\"}; "
      "descend {str \"ow\" \"ned\"}; define \"i\" {i + 1}; "
      "macro-if i == 2 {error \"loop failure\"}}}; expand-macro \"loop-abort\"",
      "loop failure"
    },
    {
      "macro-if true seq {define \"TEMP\" {str \"owned\" \" string\"}; "
      "macro-if {str-len TEMP > 0} then {error \"selected failure\"}} "
      "else {error \"excluded\"}",
      "selected failure"
    },
    {
      "macro \"abort\" args {macro-defer {descend {str \"owned\" \" string\"}}; "
      "macro-defer {undefine \"TEMP\"}; define \"TEMP\" \"owned\"; error \"body failure\"}; "
      "expand-macro \"abort\"",
      "body failure"
    },
    {
      "macro \"abort\" args x {macro-defer {error \"older\"}; "
      "macro-defer {id x; error \"deferred failure\"; error \"later\"}; 42}; "
      "expand-macro \"abort\" {descend {str \"owned\" \" string\"}}",
      "deferred failure"
    },
    {
      "descend {str-char {str \"owned\" \" string\"; 99}}",
      "string index is out of bounds"
    },
    {
      "descend {str-char {str \"owned\" \" string\"; get \"missing\"}}",
      "references an undefined compile-time name"
    },
    {
      "descend {str-size {type name \"foo\"}}",
      "expects a string"
    },
    {
      "instruction \"partial\" \"secret\"; id \"allocated\"; "
      "define \"key\" {str \"some-\" \"name\"}; define key 42; "
      "macro-assert {get key == 42; show {get key}}; "
      "macro \"require\" args key {macro-assert {get key == 0; "
      "\"Got \"; show {get key}}}; "
      "expand-macro \"require\" {descend {str \"some-\" \"name\"}}",
      "(macro-assert) assertion failed: Got TYPE_U32(42)"
    },
    {
      "define \"foo\" \"owned\"; macro-assert {1; get {str \"f\" \"oo\"}; 123}",
      "(macro-assert) message must be a parse-time string"
    },
    {
      "define \"key\" {str \"some-\" \"name\"}; define key \"owned\"; "
      "define \"ref\" {type name key}; "
      "macro \"abort\" args x {define {str \"x\"; get ref}; "
      "define \"self\" \"self\"; undefine self; "
      "undefine {str \"some-\" \"name\"}; error {show x}}; "
      "expand-macro \"abort\" 42",
      "TYPE_STRING(\"owned\")"
    },
    {
      "define \"value\" {str \"owned\" \" text\"}; "
      "macro \"save\" args value {define \"bar\" value}; "
      "expand-macro \"save\" unknown-name",
      "(define) references an undefined compile-time name"
    },
    { "instruction \"partial\" \"secret\"; id \"allocated\"; error \"failed \" \"message\"", "failed message" },
    { "instruction \"partial\" \"secret\"; id \"allocated\"; "
      "macro \"abort\" args x {error \"failed \" x}; expand-macro \"abort\" \"message\"", "failed message" },
    { "instruction \"partial\" \"secret\"; id \"allocated\"; error", "Parse-time error" },
    { "macro \"abort\" args {error}; expand-macro \"abort\"", "Parse-time error" },
    {
      "macro \"abort\" args x { error { show \"a\\\\0b\"; id \" \"; show {type i32 x}; id \" \"; "
      "stringify x } }; expand-macro \"abort\" 1_000",
      "TYPE_STRING(\"a\\0b\") TYPE_I32(1000) 1_000",
    },
    {
      "seq {instruction \"partial\" \"secret\"; \"allocated\"; "
      "macro \"abort\" args x seq {seq {id x; error \"splice failure\"}}; "
      "expand-macro \"abort\" \"argument\"}",
      "splice failure"
    },
    {
      "instruction \"partial\" \"secret\"; descend {str \"left\" \"right\"}\n"
      "macro \"describe\" args a b {error {str {stringify a; \": \";\n"
      "type s {and {type-is a u32; a > b}}; \" \"; show b}}}\n"
      "expand-macro \"describe\" 1_000 20",
      "1_000: 1 TYPE_U32(20)"
    },
    {
      "instruction \"partial\" \"secret\"; descend {type name \"smth\"}\n"
      "macro \"abort\" args x {error {show {type name x}}}\n"
      "expand-macro \"abort\" {descend {str \"sm\" \"th\"}}",
      "TYPE_NAME(smth)"
    },
    {
      "instruction \"partial\" \"secret\"; descend {type name {str \"a\\\\0\" \"b\"}}",
      "nonempty name"
    },
    {
      "define \"KEY\" {str \"tr\" \"ue\"}; "
      "macro-assert {is-defined KEY}; "
      "macro-assert {is-defined {type name KEY}}; "
      "descend {type {get {str \"K\" \"EY\"}; 42}}",
      "expects target type"
    },
    {
      "instruction \"partial\" \"secret\"; "
      "descend {env-var-has {str \"LISPICO_MACRO_TEST_\" \"PRESENT\"}}; "
      "descend {env-var-read \"LISPICO_MACRO_TEST_PRESENT\"}; "
      "descend {env-var-read {\"LISPICO_MACRO_TEST_EMPTY\"; str \"fall\" \"back\"}}; "
      "error \"environment cleanup\"",
      "environment cleanup"
    },
    {
      "descend {env-var-read {str \"LISPICO_MACRO_TEST_\" \"PRESENT\"; "
      "type i32 1}}",
      "default must be a parse-time string"
    },
    {
      "descend {env-var-read {str \"LISPICO_MACRO_TEST_\" \"MISSING\"}}",
      "is not set"
    },
    {
      "instruction \"partial\" \"secret\"; descend {+ {* 2 3; 4}}; "
      "descend {/ {10; - 1 1}}",
      "(/) division by zero"
    },
    {
      "descend {+ {1; str \"owned\" \" string\"}}",
      "expects all arguments to be of the same type"
    },
    {
      "descend {+ {pow 2 5; get \"missing\"}}",
      "references an undefined compile-time name"
    },
    {
      "descend {xor {1; not 0; str \"owned\" \" string\"}}",
      "(xor) condition must be a numeric value"
    },
    {
      "descend {not {str \"owned\" \" string\"}}",
      "(not) condition must be a numeric value"
    },
    {
      "descend {xor {\"invalid\"; get \"missing\"}}",
      "references an undefined compile-time name"
    },
  };
  size_t error_attempts = 0;
  for (size_t i = 0; i < sizeof(error_sources) / sizeof(error_sources[0]); ++i) {
    size_t count = check_error_cleanup(&interpreter, error_sources[i].source, error_sources[i].expected, 0);
    for (size_t j = 1; j <= count; ++j)
      check_error_cleanup(&interpreter, error_sources[i].source, error_sources[i].expected, j);
    error_attempts += count;
  }
  assert(unsetenv("LISPICO_MACRO_TEST_PRESENT") == 0);
  assert(unsetenv("LISPICO_MACRO_TEST_EMPTY") == 0);
  check_c_string();
  clear_program(&interpreter);
  printf("Memory wiping and freeing tests passed (%zu parser allocation failure points)\n", attempts + error_attempts);
  return 0;
}
