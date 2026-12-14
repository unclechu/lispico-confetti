#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../lispico/src/c-string.h"
#include "../../src/confetti-translate.h"
#include "../../lispico/src/stdlib-gc.h"
#include "../../lispico/src/storage.h"
#include "../../lispico/src/source-registry.h"
#include "../../lispico/src/wipe-memory.h"

// The companion .env enables GNU-compatible linker wrappers for this test
// executable only. No production allocator hooks or post-free reads are used.
// Track requested sizes independently of the interpreter’s allocation tables.
#define MAX_TRACKED_ALLOCATIONS 4096u
#define POISON_BYTE 0xa5

typedef struct {
  uintptr_t address;
  size_t size;
  bool freed;
} TrackedAllocation;

static TrackedAllocation tracked[MAX_TRACKED_ALLOCATIONS];
static size_t allocated_count;
static size_t freed_count;
static size_t allocation_attempts;
static size_t fail_at;
static bool tracking;

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void *data, size_t size);
void __real_free(void *data);

static void record_allocation(void *data, size_t size) {
  if (!tracking || data == NULL) return;
  assert(allocated_count < MAX_TRACKED_ALLOCATIONS);
  tracked[allocated_count++] = (TrackedAllocation) {
    .address = (uintptr_t)data,
    .size = size,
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
    record_allocation(data, size);
  }
  return data;
}

void* __wrap_calloc(size_t count, size_t size) {
  if (reject_allocation()) return NULL;
  void *data = __real_calloc(count, size);
  if (data != NULL && tracking) {
    assert(size == 0 || count <= SIZE_MAX / size);
    record_allocation(data, count * size);
  }
  return data;
}

void* __wrap_realloc(void *data, size_t size) {
  // Secure relocation must use explicit allocation, wiping and release.
  // Refuse to silently lose a tracked allocation if the implementation changes.
  assert(!tracking);
  return __real_realloc(data, size);
}

void __wrap_free(void *data) {
  if (tracking && data != NULL) {
    // Search newest first so reusing a previously freed address is legitimate.
    // Store addresses as integers so no dangling pointer is inspected later.
    size_t i = allocated_count;
    while (i != 0 && tracked[i - 1].address != (uintptr_t)data) --i;
    assert(i != 0);
    TrackedAllocation *allocation = &tracked[i - 1];
    assert(!allocation->freed);
    const unsigned char *bytes = data;
    for (size_t j = 0; j < allocation->size; ++j) {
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

// Exercise every initial table allocation failure before ownership commits.
// A failed configuration must leave even poisoned borrowed buffers untouched.
static void check_owned_storage(void) {
  for (unsigned int mapped = 0; mapped < 2; ++mapped) {
    size_t table_count = mapped != 0 ? 3 : 2;
    for (size_t failure = 0; failure <= table_count; ++failure) {
      Interpreter interpreter = {0};
      EvalRuntimeAllocation runtime[2];
      uint32_t deferred[2];
      memset(runtime, POISON_BYTE, sizeof(runtime));
      memset(deferred, POISON_BYTE, sizeof(deferred));
      InterpreterStorage storage = {
        .expression_capacity = 8,
        .expression_source_location_capacity = mapped != 0 ? 8 : 0,
        .expression_allocation_capacity = 4,
        .runtime_allocations = runtime,
        .runtime_allocation_capacity = 2,
        .deferred_expression_indices = deferred,
        .deferred_expression_capacity = 2,
      };
      InterpreterStorageGrowth growth = {
        .expressions_owned = true,
        .expression_max_capacity = 32,
        .expression_allocations_owned = true,
        .expression_allocation_max_capacity = 16,
      };

      begin_tracking(failure);
      bool configured = configure_interpreter_storage_with_growth(
        &interpreter,
        &storage,
        &growth
      );
      assert(configured == (failure == 0));
      assert(allocation_attempts == (failure == 0 ? table_count : failure));
      if (configured) {
        assert(live_count() == table_count);
        find_live(interpreter.storage.expressions, 8 * sizeof(Expression));
        find_live(interpreter.storage.expression_allocations, 4 * sizeof(ExpressionAllocation));
        if (mapped != 0)
          find_live(
            interpreter.storage.expression_source_locations,
            8 * sizeof(ExpressionSourceLocation)
          );
        else assert(interpreter.storage.expression_source_locations == NULL);

        // Ordinary cleanup retains all descriptor allocations. Poison unused
        // expression storage again to verify final destruction wipes capacity.
        clean_expressions(&interpreter);
        assert(live_count() == table_count);
        memset(interpreter.storage.expressions, POISON_BYTE, 8 * sizeof(Expression));
        memset(
          interpreter.storage.expression_allocations,
          POISON_BYTE,
          4 * sizeof(ExpressionAllocation)
        );
        if (mapped != 0)
          memset(
            interpreter.storage.expression_source_locations,
            POISON_BYTE,
            8 * sizeof(ExpressionSourceLocation)
          );
        void *payload = allocate_runtime_data(&interpreter, 7);
        assert(payload != NULL);
        assert(live_count() == table_count + 1u);
        destroy_interpreter_storage(&interpreter);
        assert(!interpreter.configured);
        destroy_interpreter_storage(&interpreter);
      }
      else {
        assert(!interpreter.configured);
        assert(interpreter.storage.expressions == NULL);
        assert(interpreter.storage.expression_allocations == NULL);
        assert(interpreter.storage.expression_source_locations == NULL);
        assert(interpreter.storage.runtime_allocations == NULL);
        for (size_t i = 0; i < sizeof(runtime); ++i)
          assert(((const unsigned char *)runtime)[i] == POISON_BYTE);
        for (size_t i = 0; i < sizeof(deferred); ++i)
          assert(((const unsigned char *)deferred)[i] == POISON_BYTE);
      }
      // A failure at the first allocation has nothing to release.
      if (allocated_count == 0) {
        assert(failure == 1 && live_count() == 0);
        tracking = false;
      }
      else end_tracking();
    }
  }
}

// Every replacement allocation can fail independently. Poison spare capacity
// to prove that relocation wipes the complete old tables, not only live data.
static void check_storage_relocation(void) {
  for (size_t failure = 0; failure <= 2; ++failure) {
    Interpreter interpreter = {0};
    EvalRuntimeAllocation runtime[2];
    uint32_t deferred[2];
    InterpreterStorage storage = {
      .expression_capacity = 2,
      .expression_source_location_capacity = 2,
      .expression_allocation_capacity = 2,
      .runtime_allocations = runtime,
      .runtime_allocation_capacity = 2,
      .deferred_expression_indices = deferred,
      .deferred_expression_capacity = 2,
    };
    InterpreterStorageGrowth growth = {
      .expressions_owned = true,
      .expression_max_capacity = 5,
      .expression_allocations_owned = true,
      .expression_allocation_max_capacity = 5,
    };
    begin_tracking(0);
    assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
    uint32_t index = EXPR_NONE;
    assert(allocate_expression(&interpreter, EXPR_U32, &index));
    interpreter.storage.expressions[index].data = 42;
    interpreter.storage.expression_source_locations[index].line = 7;
    assert(allocate_expression_data(&interpreter, "a", 2, TYPE_STRING, 1, &index));
    void *payload = interpreter.storage.expression_allocations[index].data;
    InterpreterStorage before = interpreter.storage;
    size_t expression_record = find_live(before.expressions, 2 * sizeof(Expression));
    size_t location_record = find_live(
      before.expression_source_locations,
      2 * sizeof(ExpressionSourceLocation)
    );
    size_t allocation_record = find_live(
      before.expression_allocations,
      2 * sizeof(ExpressionAllocation)
    );
    memset(&before.expressions[1], POISON_BYTE, sizeof(Expression));
    memset(&before.expression_source_locations[1], POISON_BYTE, sizeof(ExpressionSourceLocation));
    memset(&before.expression_allocations[1], POISON_BYTE, sizeof(ExpressionAllocation));

    // The pair is atomic, even when the second allocation fails after the
    // first replacement has been populated with sensitive contents.
    fail_at = failure == 0 ? 0 : (allocation_attempts + failure);
    assert(reserve_expression_storage(&interpreter, 3) == (failure == 0));
    assert(interpreter.expression_count == 1);
    assert(interpreter.storage.expressions[0].data == 42);
    assert(interpreter.storage.expression_source_locations[0].line == 7);
    if (failure != 0) {
      assert(interpreter.storage.expressions == before.expressions);
      assert(interpreter.storage.expression_source_locations == before.expression_source_locations);
      assert(interpreter.storage.expression_capacity == 2);
      assert(interpreter.storage.expression_source_location_capacity == 2);
      assert(!tracked[expression_record].freed && !tracked[location_record].freed);
    }
    else {
      assert(tracked[expression_record].freed && tracked[location_record].freed);
      assert(interpreter.storage.expression_capacity == 4);
      assert(interpreter.storage.expression_source_location_capacity == 4);
      assert(interpreter.storage.expressions[1].kind == 0);
      assert(interpreter.storage.expression_source_locations[1].line == 0);
    }

    // Fail a descriptor replacement; the original payload and its index must
    // survive. Then retry successfully and verify the full old table was wiped.
    fail_at = allocation_attempts + 1;
    assert(!reserve_expression_allocation_storage(&interpreter, 3));
    assert(interpreter.storage.expression_allocations == before.expression_allocations);
    assert(interpreter.storage.expression_allocation_capacity == 2);
    assert(!tracked[allocation_record].freed);
    fail_at = 0;
    assert(reserve_expression_allocation_storage(&interpreter, 5));
    assert(tracked[allocation_record].freed);
    assert(interpreter.storage.expression_allocation_capacity == 5);
    assert(interpreter.expression_allocation_count == 1);
    assert(interpreter.storage.expression_allocations[0].data == payload);
    assert(memcmp(payload, "a", 2) == 0);
    assert(interpreter.storage.expression_allocations[1].data == NULL);

    // Provenance uses independently owned trace objects. A failed pointer
    // table relocation must not change its entries or release the objects.
    SourceRegistry registry = {0};
    const MacroExpansionTrace *trace = register_macro_expansion_trace(
      &registry,
      2,
      (ExpressionSourceLocation) { .line = 7 },
      (ExpressionSourceLocation) { .line = 3 },
      NULL
    );
    assert(trace != NULL);
    assert(set_expression_macro_trace(&registry, 0, trace));
    const MacroExpansionTrace **old_traces = registry.expression_macro_traces;
    size_t trace_record = find_live(old_traces, 2 * sizeof(*old_traces));
    fail_at = allocation_attempts + 1;
    assert(!reserve_expression_macro_traces(&registry, 5));
    assert(registry.expression_macro_traces == old_traces);
    assert(registry.expression_macro_trace_capacity == 2);
    assert(registry.expression_macro_traces[0] == trace);
    fail_at = 0;
    assert(reserve_expression_macro_traces(&registry, 5));
    assert(tracked[trace_record].freed);
    assert(registry.expression_macro_traces[0] == trace);
    assert(registry.expression_macro_traces[4] == NULL);
    assert(trace->call_location.line == 7);
    clean_source_registry(&registry);
    destroy_interpreter_storage(&interpreter);
    end_tracking();
  }
}

// Inject a failure at every allocation in a real growing parse, including the
// expression/location transaction, payload registration and provenance growth.
// A failed parse may retain increased capacity but no live expression entries.
static size_t check_growing_parse(size_t failure, bool mapped) {
  const char *source =
    "macro \"expand\" args {do {\"one\"; do {\"two\"; \"three\"}}}; "
    "expand-macro \"expand\"";
  Interpreter interpreter = {0};
  SourceRegistry registry = { .dynamic = true };
  EvalRuntimeAllocation runtime[2];
  uint32_t deferred[2];
  InterpreterStorage storage = {
    .expression_capacity = 1,
    .expression_source_location_capacity = mapped ? 1 : 0,
    .expression_allocation_capacity = 1,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 2,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 2,
  };
  InterpreterStorageGrowth growth = {
    .expressions_owned = true,
    .expression_max_capacity = 32,
    .expression_allocations_owned = true,
    .expression_allocation_max_capacity = 16,
  };
  begin_tracking(0);
  assert(configure_interpreter_storage_with_growth(&interpreter, &storage, &growth));
  if (mapped) {
    uint32_t id;
    assert(register_source_file(&registry, "growth.confetti", source, strlen(source), &id));
    assert(id == 0);
  }
  size_t before = allocation_attempts;
  fail_at = failure == 0 ? 0 : (before + failure);
  char error[ERR_MSG_SIZE] = {0};
  bool success = parse_confetti_source_with_includes(
    &interpreter,
    source,
    strlen(source),
    "growth.confetti",
    mapped ? &registry : NULL,
    &error
  );
  size_t attempts = allocation_attempts - before;
  assert(success == (failure == 0));
  if (!success) {
    assert(error[0] != '\0');
    assert(interpreter.expression_count == 0 && interpreter.expression_allocation_count == 0);
  }
  if (mapped) {
    assert(
      interpreter.storage.expression_source_location_capacity ==
      interpreter.storage.expression_capacity
    );
  }
  else {
    assert(interpreter.storage.expression_source_locations == NULL);
    assert(registry.expression_macro_traces == NULL);
  }

  // Retry using the same interpreter and registry. The wrappers verify wiping
  // of failed replacements, transient parser state and any retained capacity.
  fail_at = 0;
  assert(parse_confetti_source_with_includes(
    &interpreter,
    source,
    strlen(source),
    "growth.confetti",
    mapped ? &registry : NULL,
    &error
  ));
  assert(interpreter.expression_count == 7);
  assert(interpreter.expression_allocation_count == 4);
  assert(interpreter.storage.expression_capacity == 8);
  assert(interpreter.storage.expression_allocation_capacity == 4);
  destroy_interpreter_storage(&interpreter);
  clean_source_registry(&registry);
  end_tracking();
  return attempts;
}

static void check_growing_parse_failures(void) {
  for (unsigned int mapped = 0; mapped < 2; ++mapped) {
    size_t attempts = check_growing_parse(0, mapped != 0);
    for (size_t failure = 1; failure <= attempts; ++failure)
      check_growing_parse(failure, mapped != 0);
  }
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

// Check relocation with poisoned unused capacity, including the failure path.
// The wrappers inspect the old allocation before the real free() is called.
static void check_resize_memory(void) {
  begin_tracking(0);
  unsigned char *data = resize_memory(NULL, 0, 17);
  assert(data != NULL);
  size_t initial_id = find_live(data, 17);
  for (size_t i = 0; i < 17; ++i) data[i] = (unsigned char)(i + 1u);

  unsigned char *grown = resize_memory(data, 17, 41);
  assert(grown != NULL && tracked[initial_id].freed);
  size_t grown_id = find_live(grown, 41);
  assert(tracked[grown_id].address != tracked[initial_id].address);
  for (size_t i = 0; i < 17; ++i) assert(grown[i] == i + 1u);

  // Fail the next allocation. Neither the old bytes nor ownership may change.
  fail_at = allocation_attempts + 1u;
  assert(resize_memory(grown, 41, 83) == NULL);
  assert(!tracked[grown_id].freed);
  for (size_t i = 0; i < 17; ++i) assert(grown[i] == i + 1u);
  assert(grown[40] == POISON_BYTE);
  fail_at = 0;

  // Reject ambiguous zero-size requests without allocating or freeing.
  size_t attempts = allocation_attempts;
  assert(resize_memory(grown, 41, 0) == NULL);
  assert(resize_memory(NULL, 1, 8) == NULL);
  assert(allocation_attempts == attempts && !tracked[grown_id].freed);

  unsigned char *shrunk = resize_memory(grown, 41, 7);
  assert(shrunk != NULL && tracked[grown_id].freed);
  find_live(shrunk, 7);
  for (size_t i = 0; i < 7; ++i) assert(shrunk[i] == i + 1u);
  wipe_memory(shrunk, 7);
  free(shrunk);
  end_tracking();
}

// Fill a dynamic source registry, fail the next growth, then retry it.
// Source IDs and borrowed source buffers must survive descriptor relocation.
static void check_source_registry_growth(void) {
  begin_tracking(0);
  SourceRegistry registry = { .dynamic = true };
  const char source[] = "source text";
  uint32_t source_id = UINT32_MAX;
  assert(register_source_file(&registry, "main", source, sizeof(source) - 1u, &source_id));
  assert(source_id == 0);
  uint32_t old_capacity = registry.capacity;
  while (registry.count < old_capacity) {
    assert(register_source_file(&registry, "include", source, sizeof(source) - 1u, &source_id));
  }
  SourceFile *old_files = registry.files;
  size_t old_id = find_live(old_files, (size_t)old_capacity * sizeof(*old_files));
  fail_at = allocation_attempts + 1u;
  assert(!register_source_file(&registry, "next", source, sizeof(source) - 1u, &source_id));
  assert(registry.files == old_files && registry.capacity == old_capacity);
  assert(registry.count == old_capacity && !tracked[old_id].freed);
  fail_at = 0;
  assert(register_source_file(&registry, "next", source, sizeof(source) - 1u, &source_id));
  assert(source_id == old_capacity && registry.capacity > old_capacity);
  assert(tracked[old_id].freed);
  for (uint32_t i = 0; i < registry.count; ++i) {
    const SourceFile *file = get_source_file(&registry, i);
    assert(file != NULL && file->source == source);
    assert(file->length == sizeof(source) - 1u);
  }
  assert(strcmp(get_source_file(&registry, 0)->path, "main") == 0);
  clean_source_registry(&registry);
  assert(registry.files == NULL && registry.capacity == 0);
  assert(strcmp(source, "source text") == 0);
  end_tracking();
}

// Includes reserve a full source buffer even for short input. The wrappers
// poison that unused capacity, so a wipe of only the visible text would fail.
static void check_include_buffers(Interpreter *interpreter) {
  char path[] = "/tmp/lispico-wiping-XXXXXX";
  int fd = mkstemp(path);
  assert(fd >= 0);
  const char included[] = "println \"included\"";
  assert(write(fd, included, sizeof(included) - 1u) == (ssize_t)(sizeof(included) - 1u));
  assert(close(fd) == 0);

  char source[128];
  int length = snprintf(source, sizeof(source), "include \"%s\"", path);
  assert(length > 0 && (size_t)length < sizeof(source));
  ExpressionSourceLocation locations[256] = {0};
  InterpreterStorage storage = interpreter->storage;
  storage.expression_source_locations = locations;
  storage.expression_source_location_capacity = 256;

  for (size_t mapped = 0; mapped < 2; ++mapped) {
    Interpreter mapped_interpreter = {0};
    if (mapped != 0) assert(configure_interpreter_storage(&mapped_interpreter, &storage));
    Interpreter *current = mapped != 0 ? &mapped_interpreter : interpreter;
    SourceRegistry registry = { .dynamic = true };
    char error[ERR_MSG_SIZE] = {0};
    begin_tracking(0);
    if (mapped != 0) {
      uint32_t source_id = UINT32_MAX;
      assert(register_source_file(&registry, "/tmp/main", source, (size_t)length, &source_id));
    }
    assert(parse_confetti_source_with_includes(
      current,
      source,
      (size_t)length,
      "/tmp/main",
      mapped != 0 ? &registry : NULL,
      &error
    ));
    if (mapped != 0) assert(registry.count == 2);
    clean_expressions(current);
    clean_source_registry(&registry);
    end_tracking();
  }
  assert(unlink(path) == 0);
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
  "macro \"capture-clean\" {args; local-define \"x\" \"owned\"; "
  "macro-defer {expand x}; 1 + 2}; "
  "define \"CAPTURE\" {expand-macro \"capture-clean\"}; "
  "macro-assert {expr-get CAPTURE 1 == \"owned\"}; "
  "macro-assert {expr-size {expand-macro \"capture-clean\"} == 2}; "
  "undefine \"CAPTURE\"; "
  "macro \"local-clean\" args arg {local-define \"x\" arg; "
  "local-define-reduced \"ref\" {define-ref \"x\"}; "
  "define-reduced \"REDUCED\" {str \"own\" \"ed\"}; "
  "define-reduced \"REDUCED\" REDUCED; undefine \"REDUCED\"; "
  "macro-defer {macro-assert {get ref == \"owned\"}}; "
  "undefine \"x\"; local-define \"x\" \"owned\"}; expand-macro \"local-clean\" \"first\"; "
  "define \"NESTED\" seq {seq {\"owned\"; + {id 1; seq {2; 3}}}; seq {}}; "
  "define \"FLAT\" {expr-flatten-seq NESTED}; undefine \"NESTED\"; "
  "macro-assert {expr-get {expr-flatten-seq FLAT; id 0} == \"owned\"}; "
  "undefine \"FLAT\"; "
  "define \"TREE\" seq {1 + 2; \"owned\"}; "
  "macro-assert {expr-is-seq TREE}; macro-assert {expr-size TREE == 2}; "
  "define \"PART\" {expr-get TREE {0 + 1}}; undefine \"TREE\"; "
  "macro-assert {PART == \"owned\"}; undefine \"PART\"; "
  "macro \"variadic-clean\" var-args prefix {macro-defer {macro-assert "
  "{macro-get-arg 1 == \"owned\"}}; macro-assert {argc == 2}; "
  "macro-assert {type-of {macro-get-arg 1} == expr}; "
  "macro-assert {type-of {descend {macro-get-arg 1}} == s}; macro-assert "
  "{str {id prefix; macro-get-arg 1} == \"xowned\"}}; expand-macro "
  "\"variadic-clean\" {\"x\"; str \"own\" \"ed\"}; "
  "define \"LOOP-I\" 0; macro-repeat 2 seq {define \"LOOP-TEXT\" {descend {str \"own\" \"ed\"}}; "
  "define \"LOOP-I\" {descend {LOOP-I + 1}}}; macro-while LOOP-I > 0 seq {"
  "macro-assert {str-size LOOP-TEXT == 5}; define \"LOOP-I\" {descend {LOOP-I - 1}}}; "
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
  "define \"TEMP\" \"a\\\\0b\"; define \"TEMP\" {descend {str TEMP \"c\"}}; "
  "define \"HOST\" {descend TEMP}; define \"COPY\" {descend HOST}; undefine \"HOST\"; "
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
    assert(freed_count != 0); // Macro trees, bindings and parse-time flags.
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
  if (failing_attempt == 0) {
    if (strstr(error, expected) == NULL)
      fprintf(stderr, "Expected: %s\nActual: %s\nSource: %s\n", expected, error, source);
    assert(strstr(error, expected) != NULL);
  }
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
  check_resize_memory();
  check_owned_storage();
  check_storage_relocation();
  check_growing_parse_failures();
  check_source_registry_growth();
  check_include_buffers(&interpreter);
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
      "GLOBAL := 10; GLOBAL :+= 20; GLOBAL :*=! 3; "
      "macro \"assignment-abort\" args {i @= 8; i @+= 2; i @*=! 3; "
      "macro-assert {i == 30}; error \"assignment failure\"}; "
      "expand-macro \"assignment-abort\"",
      "assignment failure"
    },
    {
      "instruction \"partial\" \"secret\"; id \"allocated\"; "
      "define \"TREE\" seq {str \"owned\" \"text\"; 42}; "
      "error-poly {\"message: \"; id TREE; \" / \"; descend {str \"own\" \"ed\"}}",
      " / owned"
    },
    {
      "macro \"local-abort\" {args; local-define \"x\" \"owned\"; "
      "local-define \"ref\" {descend {define-ref \"x\"}}; "
      "macro-defer {error {get ref}}}; expand-macro \"local-abort\"",
      "owned"
    },
    {
      "macro \"abort-varargs\" var-args x {macro-defer {error \"pending\"}; "
      "macro-get-arg 0; macro-get-arg 2}; expand-macro \"abort-varargs\" \"owned\"",
      "out of bounds"
    },
    {
      "macro \"loop-abort\" args {define \"i\" 0; "
      "macro-repeat 3 seq {macro-defer {error \"pending\"}; "
      "descend {str \"ow\" \"ned\"}; define \"i\" {descend {i + 1}}; "
      "macro-if i == 2 {error \"loop failure\"}}}; expand-macro \"loop-abort\"",
      "loop failure"
    },
    {
      "macro-if true seq {define \"TEMP\" {descend {str \"owned\" \" string\"}}; "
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
      "references an undefined parse-time name"
    },
    {
      "descend {str-size {type name \"foo\"}}",
      "expects a string"
    },
    {
      "instruction \"partial\" \"secret\"; id \"allocated\"; "
      "define \"key\" {descend {str \"some-\" \"name\"}}; define key 42; "
      "macro-assert {get key == 42; show {descend {get key}}}; "
      "macro \"require\" args key {macro-assert {get key == 0; "
      "\"Got \"; show {descend {get key}}}}; "
      "expand-macro \"require\" {descend {str \"some-\" \"name\"}}",
      "(macro-assert) assertion failed: Got TYPE_U32(42)"
    },
    {
      "define \"foo\" \"owned\"; macro-assert {1; get {str \"f\" \"oo\"}; 123}",
      "(macro-assert) message must be a parse-time string"
    },
    {
      "define \"key\" {descend {str \"some-\" \"name\"}}; define key \"owned\"; "
      "define \"ref\" {descend {type name key}}; "
      "macro \"abort\" args x {define {str \"x\"; descend {get ref}}; "
      "define \"self\" \"self\"; undefine self; "
      "undefine {str \"some-\" \"name\"}; error {show x}}; "
      "expand-macro \"abort\" 42",
      "TYPE_STRING(\"owned\")"
    },
    {
      "define \"value\" {descend {str \"owned\" \" text\"}}; "
      "macro \"save\" args value {define \"bar\" {descend value}}; "
      "expand-macro \"save\" {println \"unreducible\"}",
      "Unsupported parse-time expression"
    },
    { "instruction \"partial\" \"secret\"; id \"allocated\"; error \"failed \" \"message\"", "failed message" },
    { "instruction \"partial\" \"secret\"; id \"allocated\"; "
      "macro \"abort\" args x {error \"failed \" x}; expand-macro \"abort\" \"message\"", "failed message" },
    { "instruction \"partial\" \"secret\"; id \"allocated\"; error", "Parse-time error" },
    { "macro \"abort\" args {error}; expand-macro \"abort\"", "Parse-time error" },
    {
      "macro \"abort\" args x { error { show \"a\\\\0b\"; id \" \"; "
      "show {descend {type i32 x}}; id \" \"; "
      "stringify x } }; expand-macro \"abort\" 1_000",
      "TYPE_STRING(\"a\\0b\") TYPE_I32(1000) 1_000",
    },
    {
      "define \"TREE\" {println \"sensitive AST\"}; error {show TREE}",
      "TYPE_EXPR(println \"sensitive AST\")"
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
      "type s {and {id {type-of a == u32}; a > b}}; \" \"; show b}}}\n"
      "expand-macro \"describe\" 1_000 20",
      "1_000: 1 TYPE_U32(20)"
    },
    {
      "instruction \"partial\" \"secret\"; descend {type name \"smth\"}\n"
      "macro \"abort\" args x {error {show {descend {type name x}}}}\n"
      "expand-macro \"abort\" {descend {str \"sm\" \"th\"}}",
      "TYPE_NAME(smth)"
    },
    {
      "instruction \"partial\" \"secret\"; descend {type name {str \"a\\\\0\" \"b\"}}",
      "nonempty name"
    },
    {
      "define \"KEY\" {descend {str \"tr\" \"ue\"}}; "
      "macro-assert {kind-of KEY != empty-kind}; "
      "macro-assert {kind-of {stringify {descend {type name KEY}}} != empty-kind}; "
      "descend {type {get {str \"K\" \"EY\"}; 42}}",
      "expects target type"
    },
    {
      "instruction \"partial\" \"secret\"; "
      "descend {has-env-var {str \"LISPICO_MACRO_TEST_\" \"PRESENT\"}}; "
      "descend {read-env-var \"LISPICO_MACRO_TEST_PRESENT\"}; "
      "descend {read-env-var {\"LISPICO_MACRO_TEST_EMPTY\"; str \"fall\" \"back\"}}; "
      "error \"environment cleanup\"",
      "environment cleanup"
    },
    {
      "descend {read-env-var {str \"LISPICO_MACRO_TEST_\" \"PRESENT\"; "
      "type i32 1}}",
      "default must be a parse-time string"
    },
    {
      "descend {read-env-var {str \"LISPICO_MACRO_TEST_\" \"MISSING\"}}",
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
      "references an undefined parse-time name"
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
      "references an undefined parse-time name"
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
