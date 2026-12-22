#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lispico/src/evaluate.h"
#include "lispico/src/expression.h"
#include "lispico/src/expression-render.h"
#include "lispico/src/read-file.h"
#include "lispico/src/storage.h"
#include "lispico/src/storage-usage.h"
#include "lispico/src/stdlib-print.h"
#ifndef LISPICO_NO_PRINT_BYTES
#include "lispico/src/stdlib-print-bytes.h"
#endif
#include "lispico/src/stdlib-bitwise-extras.h"
#include "lispico/src/stdlib-sleep.h"
#include "lispico/src/stdlib-env-var.h"
#include "lispico/src/stdlib-file-io.h"
#ifndef LISPICO_NO_FILE_IO_BYTES
#include "lispico/src/stdlib-file-io-bytes.h"
#endif
#include "lispico/src/stdlib-time.h"
#include "lispico/src/stdlib-tty.h"
#include "lispico/src/symbol-error.h"
#include "lispico/src/symbol-print.h"
#include "lispico/src/parse-cli-args.h"
#include "lispico/src/source-highlight.h"
#include "lispico/src/source-registry.h"
#include "src/confetti-translate.h"

#define DEFAULT_EXECUTABLE_NAME "lispico-confetti"

typedef struct {
  int argc;
  Array argv;
  Array args;
  const CliOptions *cli;
} SettingsState;

// Preserve Lispico’s normal host-provided native functions and arguments.
static void eval_settings_cb(EvalSettingsInterface *interface) {
  SettingsState *state = (SettingsState *)interface->state;
  Interpreter *interpreter = interface->interpreter;
  char fail_msg[ERR_MSG_SIZE] = {'\0'};

  Symbol *argc_symbol = interface->define_symbol(interface, "argc", SYM_VARIABLE);
  if (argc_symbol == NULL) return;
  argc_symbol->as.variable = (Value) { .type = TYPE_U32, .as.u32 = state->argc };

  Symbol *argv_symbol = interface->define_symbol(interface, "argv", SYM_ARRAY);
  if (argv_symbol == NULL) return;
  argv_symbol->as.array = state->argv;

  Symbol *args_sym = interface->define_symbol(interface, "args", SYM_ARRAY);
  if (args_sym == NULL) return;
  args_sym->as.array = state->args;

  const char *symbol_name;
#ifndef LISPICO_NO_BITWISE_EXTRAS
  POPULATE_STDLIB_BITWISE_EXTRAS();
#endif
  POPULATE_STDLIB_PRINT();
#ifndef LISPICO_NO_PRINT_BYTES
  POPULATE_STDLIB_PRINT_BYTES();
#endif
  POPULATE_STDLIB_SLEEP();
  POPULATE_STDLIB_TIME();
  POPULATE_STDLIB_ENV_VAR();
  POPULATE_STDLIB_FILE_IO();
#ifndef LISPICO_NO_FILE_IO_BYTES
  POPULATE_STDLIB_FILE_IO_BYTES();
#endif
  POPULATE_STDLIB_TTY();

  // CLI definitions come last, intentionally allowing overrides of built-in
  // symbols, including `argc`, `argv`, `args` and native standard-library
  // functions.
  for (size_t i = 0; i < state->cli->definition_count; ++i) {
    const CliDefinition *definition = &state->cli->definitions[i];
    symbol_name = definition->name;
    Symbol *sym = interface->symbol_lookup(interface, symbol_name);
    if (sym == NULL) {
      sym = interface->define_symbol(interface, symbol_name, definition->kind);
      if (sym == NULL) goto symbol_define_fail;
    }

    if (definition->kind == SYM_VARIABLE) {
      Value value = definition->as.value;
      if (value.type == TYPE_STRING) value.as.string.immutable_ref = true;
      sym->kind = SYM_VARIABLE;
      sym->as.variable = value;
    } else if (definition->kind == SYM_ARRAY) {
      // CLI arrays and their strings remain owned by `CliOptions` throughout
      // evaluation. Borrow the array and its string elements as read-only views.
      Array view = definition->as.array;
      view.immutable_ref = true;
      if (view.element_type == TYPE_STRING && view.data != NULL) {
        String *strings = view.data;
        for (uint32_t j = 0; j < view.length; ++j)
          strings[j].immutable_ref = true;
      }
      sym->kind = SYM_ARRAY;
      sym->as.array = view;
    } else {
      interface->report_failure(interface, "Unsupported CLI definition kind");
      return;
    }

    sym->frozen = definition->frozen;
  }

  return;

  symbol_define_fail:
    extract_error_message_from_symbol_define_error(interpreter, &fail_msg, symbol_name);
    interface->report_failure(interface, fail_msg);
}

// The parser collects host instructions without interpreting their names.
// This desktop host recognizes exactly one symbol-table capacity declaration.
static bool resolve_symbol_capacity(
  const ProgramMetadata *metadata,
  uint32_t *capacity,
  const ProgramInstruction **invalid_instruction,
  const char **reason
) {
  bool found = false;
  *capacity = SYMBOL_CAPACITY;
  *invalid_instruction = NULL;
  *reason = NULL;

  const ProgramInstruction *instruction = metadata->instructions;
  while (instruction != NULL) {
    if (strcmp(instruction->name, "symbols-capacity") == 0) {
      *invalid_instruction = instruction;

      if (found) {
        *reason = "instruction is declared more than once";
        return false;
      }
      found = true;

      if (instruction->argc != 1) {
        *reason = "expected exactly one u32 argument";
        return false;
      }
      if (instruction->args == NULL || instruction->args->value.type != TYPE_U32) {
        *reason = "capacity must be a u32 literal";
        return false;
      }

      uint32_t requested = instruction->args->value.as.u32;
      if (requested == 0 || (requested & (requested - 1u)) != 0) {
        *reason = "capacity must be a positive power of two";
        return false;
      }
      #if SIZE_MAX <= UINT32_MAX
        if (requested > (SIZE_MAX / sizeof(Symbol))) {
          *reason = "capacity exceeds the host allocation size limit";
          return false;
        }
      #endif

      *capacity = requested;
    }
    instruction = instruction->next;
  }
  return true;
}

// The desktop host treats these instructions as zero-argument toggles.
// As with symbol capacity, duplicate declarations are rejected rather than
// silently picking one from an include or a selected compile-time branch.
static bool resolve_toggle_instruction(
  const ProgramMetadata *metadata,
  const char *name,
  bool *enabled,
  const ProgramInstruction **invalid_instruction,
  const char **reason
) {
  *enabled = false;
  *invalid_instruction = NULL;
  *reason = NULL;

  const ProgramInstruction *instruction = metadata->instructions;
  while (instruction != NULL) {
    if (strcmp(instruction->name, name) == 0) {
      *invalid_instruction = instruction;

      if (*enabled) {
        *reason = "instruction is declared more than once";
        return false;
      }
      if (instruction->argc != 0) {
        *reason = "expected no arguments";
        return false;
      }

      *enabled = true;
    }
    instruction = instruction->next;
  }
  return true;
}

static void print_program_instruction_failure(
  const char *instruction_name,
  const char *reason,
  const ProgramInstruction *instruction,
  const SourceRegistry *registry,
  const CliOptions *cli,
  SourceHighlightMode source_highlight,
  const char *source_highlight_sh
) {
  const ExpressionSourceLocation *location =
    (instruction != NULL && instruction->has_source_location)
      ? &instruction->source_location
      : NULL;
  const SourceFile *file =
    location != NULL ? get_source_file(registry, location->source_id) : NULL;

  if (file == NULL) {
    fprintf(
      stderr,
      "[FAIL] Invalid instruction \"%s\": %s\n",
      instruction_name,
      reason
    );
    return;
  }

  fprintf(
    stderr,
    "[FAIL] Invalid instruction \"%s\": %s:%" PRIu32 ":%" PRIu32 ": %s\n",
    instruction_name,
    file->path,
    location->line,
    location->column,
    reason
  );
  print_source_highlight(
    stderr,
    file->source,
    file->length,
    location,
    cli->source_context_before,
    "confetti",
    source_highlight,
    source_highlight_sh
  );
  print_source_include_trace(
    stderr,
    registry,
    location->source_id
  );
}

int main(int argc, char **argv) {
  CliOptions cli = {0};
  char parse_error[ERR_MSG_SIZE] = {'\0'};
  CliParseStatus cli_status = parse_cli_args(argc, argv, &cli, parse_error, sizeof(parse_error));

  switch (cli_status) {
    case CLI_PARSE_OK:
      break;

    case CLI_PARSE_HELP:
      print_cli_usage(stdout, argc > 0 ? argv[0] : DEFAULT_EXECUTABLE_NAME);
      clean_cli_args(&cli);
      return 0;

    case CLI_PARSE_ERROR:
      fprintf(stderr, "%s: %s\n\n", argc > 0 ? argv[0] : DEFAULT_EXECUTABLE_NAME, parse_error);
      print_cli_usage(stderr, argc > 0 ? argv[0] : DEFAULT_EXECUTABLE_NAME);
      clean_cli_args(&cli);
      return 1;

    default:
      fprintf(stderr, "[FAIL] Unexpected CLI parse result status: %d\n", cli_status);
      return 1;
  }

  // The command-line setting overrides the environment. With source mapping
  // disabled, highlighting settings have no effect and need not be resolved.
  SourceHighlightMode source_highlight = SOURCE_HIGHLIGHT_NONE;
  const char *source_highlight_sh = NULL;
  if (cli.with_source_map) {
    const char *mode = cli.source_highlight;
    if (mode == NULL) mode = getenv("LISPICO_SOURCE_HIGHLIGHT");
    if (mode == NULL || mode[0] == '\0') mode = "bat";

    if (!parse_source_highlight_mode(mode, &source_highlight)) {
      fprintf(stderr, "[FAIL] Invalid source highlighter mode “%s”\n", mode);
      clean_cli_args(&cli);
      return 1;
    }

    source_highlight_sh = cli.source_highlight_sh;

    if (source_highlight_sh == NULL)
      source_highlight_sh = getenv("LISPICO_SOURCE_HIGHLIGHT_SH");

    if (
      source_highlight == SOURCE_HIGHLIGHT_SH &&
      (source_highlight_sh == NULL || source_highlight_sh[0] == '\0')
    ) {
      fprintf(stderr, "[FAIL] Source highlighter sh mode requires a shell command\n");
      clean_cli_args(&cli);
      return 1;
    }
  }

  // The interpreter owns parser tables in both desktop modes. Fixed mode
  // sets each maximum to its initial capacity, so no relocation can occur.
  // Evaluator tables remain host-provided; symbols are attached after parsing.
  static EvalRuntimeAllocation runtime_allocation_storage[EVAL_RUNTIME_ALLOCATION_CAPACITY] = {0};
  static uint32_t deferred_expression_storage[EVAL_DEFER_CAPACITY] = {0};

  InterpreterStorage storage = {
    .expressions = NULL,
    .expression_capacity = cli.expression_initial_capacity,

    .expression_source_locations = NULL,
    .expression_source_location_capacity =
      cli.with_source_map ? cli.expression_initial_capacity : 0,

    .expression_allocations = NULL,
    .expression_allocation_capacity = cli.expression_allocation_initial_capacity,

    .symbols = NULL,
    .symbol_capacity = 0,

    .runtime_allocations = runtime_allocation_storage,
    .runtime_allocation_capacity = EVAL_RUNTIME_ALLOCATION_CAPACITY,

    .deferred_expression_indices = deferred_expression_storage,
    .deferred_expression_capacity = EVAL_DEFER_CAPACITY,
  };

  InterpreterStorageGrowth growth = {
    .expressions_owned = true,
    .expression_max_capacity =
      cli.fixed_expression_storage
        ? cli.expression_initial_capacity
        : cli.expression_max_capacity,
    .expression_allocations_owned = true,
    .expression_allocation_max_capacity =
      cli.fixed_expression_storage
        ? cli.expression_allocation_initial_capacity
        : cli.expression_allocation_max_capacity,
  };

  Interpreter interpreter = {0};

  MemoryState memory = {
    .shredding_disabled = !cli.memory_shredding,
    .shredding_locked = cli.memory_shredding_explicit,
  };
  if (!configure_interpreter_storage_with_memory(&interpreter, &storage, &growth, &memory)) {
    fprintf(stderr, "[FAIL] Unable to configure interpreter storage\n");
    clean_cli_args(&cli);
    return 1;
  }

  int exit_code = 0;
  SourceRegistry source_registry = { .memory = memory, .dynamic = true };
  ProgramMetadata program_metadata = {0};
  Symbol *symbol_storage = NULL;
  // Report only after parsing and rendering or evaluation have been attempted.
  bool report_usage = false;
  bool print_storage_usage = false;
  static char source[SOURCE_CAPACITY];
  size_t source_size = 0;

  Array argv_as_Array = {
    .element_type = TYPE_STRING,
    .length = argc,
    .data = argc > 0 ? (malloc(sizeof(String) * (size_t)argc)) : NULL,
    .base = NULL,
  };
  argv_as_Array.base = argv_as_Array.data;
  Array args_as_Array = {
    .element_type = TYPE_STRING,
    .length = (uint32_t)(argc - cli.raw_args_start),
    .data = NULL,
    .base = NULL,
  };

  if (argc > 0 && argv_as_Array.data == NULL) goto malloc_fail;
  for (int i = 0; i < argc; ++i) {
    String arg = {
      .data = argv[i],
      .length = strlen(argv[i]),
      .base = argv[i],
      .immutable_ref = true,
      .nul_terminated = true,
    };
    ((String*) argv_as_Array.data)[i] = arg;
  }

  if (args_as_Array.length > 0) {
    args_as_Array.data = malloc(sizeof(String) * args_as_Array.length);
    args_as_Array.base = args_as_Array.data;
    if (args_as_Array.data == NULL) goto malloc_fail;
    for (uint32_t i = 0; i < args_as_Array.length; ++i) {
      const char *arg = argv[cli.raw_args_start + (int)i];
      ((String*) args_as_Array.data)[i] = (String) {
        .data = arg,
        .length = strlen(arg),
        .base = arg,
        .immutable_ref = true,
        .nul_terminated = true,
      };
    }
  }

  argv_as_Array.immutable_ref = true;
  args_as_Array.immutable_ref = true;

  SettingsState state = {
    .argc = argc,
    .argv = argv_as_Array,
    .args = args_as_Array,
    .cli = &cli,
  };

  if (!read_file_contents(cli.source_file, &source, &source_size)) {
    exit_code = 1;
    goto done;
  }

  // The main input is source 0. Includes will register further source buffers
  // here, but this registry is independent of the optional expression map.
  if (cli.with_source_map) {
    uint32_t source_id = 0;
    if (!register_source_file(
      &source_registry,
      cli.source_file,
      source,
      source_size,
      &source_id
    )) {
      fprintf(stderr, "[FAIL] Unable to register main source file\n");
      exit_code = 1;
      goto done;
    }
  }

  ParseDiagnostic parse_diagnostic = {0};
  if (!parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    &interpreter,
    source,
    source_size,
    cli.source_file,
    cli.with_source_map ? &source_registry : NULL,
    cli.compile_time_definitions,
    &program_metadata,
    &parse_error,
    &parse_diagnostic
  )) {
    if (parse_diagnostic.has_location) {
      fprintf(
        stderr,
        "[FAIL] Parsing failed: %s:%" PRIu32 ":%" PRIu32 ": %s\n",
        parse_diagnostic.path,
        parse_diagnostic.location.line,
        parse_diagnostic.location.column,
        parse_error
      );

      // Parsing diagnostics use the same renderer as evaluation failures.
      // Without a source map, parsing and tracing still work without retaining
      // any of the included file buffers.
      if (cli.with_source_map) {
        const SourceFile *source_file = get_source_file(
          &source_registry,
          parse_diagnostic.location.source_id
        );
        if (source_file != NULL) {
          print_source_highlight(
            stderr,
            source_file->source,
            source_file->length,
            &parse_diagnostic.location,
            cli.source_context_before,
            "confetti",
            source_highlight,
            source_highlight_sh
          );
        }
      }
      fputs(parse_diagnostic.include_trace, stderr);
      if (parse_diagnostic.include_trace_truncated)
        fputs("Additional include sites omitted (trace too long)\n", stderr);
      fputs(parse_diagnostic.macro_trace, stderr);
      if (parse_diagnostic.macro_trace_truncated)
        fputs("Additional macro expansion sites omitted (trace too long)\n", stderr);
    } else {
      fprintf(stderr, "[FAIL] Parsing failed: %s\n", parse_error);
    }
    exit_code = 1;
    goto done;
  }

  // Storage reporting applies to rendering too, unlike other host instructions.
  bool source_print_storage_usage = false;
  const ProgramInstruction *invalid_usage_instruction = NULL;
  const char *usage_error = NULL;
  if (!resolve_toggle_instruction(
    &program_metadata,
    "print-storage-usage",
    &source_print_storage_usage,
    &invalid_usage_instruction,
    &usage_error
  )) {
    print_program_instruction_failure(
      "print-storage-usage",
      usage_error,
      invalid_usage_instruction,
      &source_registry,
      &cli,
      source_highlight,
      source_highlight_sh
    );
    exit_code = 1;
    goto done;
  }
  print_storage_usage =
    cli.print_storage_usage_explicit
      ? cli.print_storage_usage
      : source_print_storage_usage;

  // Render before interpreting evaluation instructions or allocating runtime symbols.
  if (cli.debug_expressions) {
    ExpressionRenderer renderer = EXPRESSION_RENDER_CONFETTI;
    if (cli.debug_expressions_renderer != NULL) {
      renderer =
        strcmp(cli.debug_expressions_renderer, "lispico") == 0
          ? EXPRESSION_RENDER_LISPICO
          : EXPRESSION_RENDER_CONFETTI;
    }
    report_usage = print_storage_usage;
    if (!render_expressions(&interpreter, &program_metadata, renderer, stdout, &parse_error)) {
      fprintf(stderr, "[FAIL] Expression rendering failed: %s\n", parse_error);
      exit_code = 1;
    }
    goto done;
  }

  // Resolve host instructions only after all includes and compile-time
  // conditions have been parsed. The parser does not allocate symbol storage.
  uint32_t symbol_capacity = SYMBOL_CAPACITY;
  const ProgramInstruction *invalid_instruction = NULL;
  const char *capacity_error = NULL;
  if (!resolve_symbol_capacity(
    &program_metadata,
    &symbol_capacity,
    &invalid_instruction,
    &capacity_error
  )) {
    print_program_instruction_failure(
      "symbols-capacity",
      capacity_error,
      invalid_instruction,
      &source_registry,
      &cli,
      source_highlight,
      source_highlight_sh
    );
    exit_code = 1;
    goto done;
  }

  bool source_print_result = false;
  const ProgramInstruction *invalid_print_instruction = NULL;
  const char *print_error = NULL;
  if (!resolve_toggle_instruction(
    &program_metadata,
    "print-result",
    &source_print_result,
    &invalid_print_instruction,
    &print_error
  )) {
    print_program_instruction_failure(
      "print-result",
      print_error,
      invalid_print_instruction,
      &source_registry,
      &cli,
      source_highlight,
      source_highlight_sh
    );
    exit_code = 1;
    goto done;
  }

  // An explicit CLI setting wins over the instruction; otherwise the source
  // instruction supplies the default.
  bool print_result =
    cli.print_result_explicit
      ? cli.print_result
      : source_print_result;

  symbol_storage = malloc((size_t)symbol_capacity * sizeof(*symbol_storage));
  if (symbol_storage == NULL) {
    fprintf(
      stderr,
      "[FAIL] Unable to allocate %" PRIu32 " symbol-table entries (OOM?)\n",
      symbol_capacity
    );
    exit_code = 1;
    goto done;
  }
  if (!configure_interpreter_symbol_storage(
    &interpreter,
    symbol_storage,
    symbol_capacity
  )) {
    fprintf(stderr, "[FAIL] Unable to attach symbol-table storage\n");
    exit_code = 1;
    goto done;
  }

  // Prepare optional program metadata only when evaluation is requested.
  interpreter.symbol_index_cache_enabled = cli.symbol_index_cache;
  if (cli.symbol_hash_cache && !prepare_symbol_hash_cache(&interpreter)) {
    // Caching is an optimization: allocation failure does not prevent evaluation.
    clean_symbol_hash_cache(&interpreter);
  }

  EvalOutcome eval_outcome = evaluate(&interpreter, eval_settings_cb, (void*) &state);
  report_usage = print_storage_usage;

  switch (eval_outcome.kind) {
    case EVAL_OK:
    case EVAL_EXIT:
      if (eval_outcome.kind == EVAL_EXIT) exit_code = eval_outcome.as.exit_code;
      if (!print_result) goto done;
      const char *shown_symbol_kind = show_SymbolKind(eval_outcome.result.kind);

      switch (eval_outcome.result.kind) {
        case SYM_EMPTY:
          printf("%s\n", shown_symbol_kind);
          goto done;

        case SYM_VARIABLE:
          char *shown_value = show_Value_with_memory(
            &interpreter.memory,
            eval_outcome.result.as.value
          );
          if (shown_value == NULL) {
            fprintf(stderr, "[FAIL] show_Value failed (OOM?)\n");
            exit_code = 1;
            goto done;
          }
          printf("%s(%s)\n", shown_symbol_kind, shown_value);
          memory_shred(&interpreter.memory, shown_value, strlen(shown_value) + 1u);
          memory_deallocate(&interpreter.memory, shown_value);
          goto done;

        case SYM_ARRAY:
          char *shown_array = show_Array_with_memory(
            &interpreter.memory,
            eval_outcome.result.as.array
          );
          if (shown_array == NULL) {
            fprintf(stderr, "[FAIL] show_Array failed (OOM?)\n");
            exit_code = 1;
            goto done;
          }
          printf("%s(%s)\n", shown_symbol_kind, shown_array);
          memory_shred(&interpreter.memory, shown_array, strlen(shown_array) + 1u);
          memory_deallocate(&interpreter.memory, shown_array);
          goto done;

        default:
          fprintf(stderr, "[FAIL] Unexpected result kind: %d\n", eval_outcome.result.kind);
          exit_code = 1;
          goto done;
      }

    case EVAL_FAIL:
      if (eval_outcome.failure_expression_index != EXPR_NONE) {
        const ExpressionSourceLocation *location =
          get_expression_source_location(&interpreter, eval_outcome.failure_expression_index);
        const SourceFile *source_file =
          location != NULL
            ? get_source_file(&source_registry, location->source_id)
            : NULL;
        if (source_file != NULL) {
          fprintf(
            stderr,
            "[FAIL] Evaluation failed: %s:%" PRIu32 ":%" PRIu32 ": %s\n",
            source_file->path,
            location->line,
            location->column,
            eval_outcome.as.fail_msg
          );
          print_source_highlight(
            stderr,
            source_file->source,
            source_file->length,
            location,
            cli.source_context_before,
            "confetti",
            source_highlight,
            source_highlight_sh
          );
          print_source_include_trace(
            stderr,
            &source_registry,
            location->source_id
          );
          print_macro_expansion_trace(
            stderr,
            &source_registry,
            eval_outcome.failure_expression_index
          );
        } else {
          fprintf(
            stderr,
            "[FAIL] Evaluation failed: Expression Index %" PRIu32 ": %s\n",
            eval_outcome.failure_expression_index,
            eval_outcome.as.fail_msg
          );
        }
      } else {
        fprintf(stderr, "[FAIL] Evaluation failed: %s\n", eval_outcome.as.fail_msg);
      }
      exit_code = 1;
      goto done;

    default:
      fprintf(stderr, "[FAIL] Unexpected EvalOutcome kind: %d\n", eval_outcome.kind);
      exit_code = 1;
      goto done;
  }

  malloc_fail:
    fprintf(stderr, "[FAIL] malloc failed (OOM?)\n");
    exit_code = 1;
    goto done;

  done:
    // Capture the final retained storage before any cleanup resets the counters.
    if (report_usage) {
      print_interpreter_storage_usage(
        stderr,
        &interpreter,
        &source_registry,
        &program_metadata,
        source_size,
        sizeof(source),
        !cli.debug_expressions
      );
    }
    memory = interpreter.memory;
    free_program_metadata(&program_metadata);
    // Release parser tables before the external registry and borrowed data.
    destroy_interpreter_storage(&interpreter);
    free(symbol_storage);
    clean_source_registry(&source_registry);
    memory_shred(&memory, source, sizeof(source));
    if (argv_as_Array.data != NULL)
      memory_shred(&memory, argv_as_Array.data, sizeof(String) * argv_as_Array.length);
    free(argv_as_Array.data);
    if (args_as_Array.data != NULL)
      memory_shred(&memory, args_as_Array.data, sizeof(String) * args_as_Array.length);
    free(args_as_Array.data);
    clean_cli_args(&cli);
    return exit_code;
}
