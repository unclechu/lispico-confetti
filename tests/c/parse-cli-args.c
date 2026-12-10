#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "utils/term-colors.h"
#include "utils/report.h"
#include "../../lispico/src/parse-cli-args.h"

// Each test owns only its `argv` pointer array. The strings themselves are
// borrowed by the parser, just as they are when supplied by the process.
typedef struct {
  const char *name;
  char *argv[32];
  CliParseStatus expected_status;
  const char *expected_error;
  const char *expected_source;
  bool expected_print_result;
  bool expected_print_result_explicit;
  bool expected_without_source_map;
  int expected_raw_args_start; // 0 means argc (no standalone `--`).
  size_t expected_definitions;
} ParseTest;

static void run_parse_test(
  const ParseTest *test,
  size_t *passed,
  size_t *failed
) {
  int argc = 0;
  while (argc < 32 && test->argv[argc] != NULL) ++argc;

  CliOptions options = {0};
  char error[ERR_MSG_SIZE] = {'\0'};
  CliParseStatus status = parse_cli_args(
    argc,
    test->argv,
    &options,
    error,
    sizeof(error)
  );

  bool ok = (status == test->expected_status);
  if (ok && status == CLI_PARSE_ERROR) {
    ok = (test->expected_error != NULL && strstr(error, test->expected_error) != NULL);
  } else if (ok && status == CLI_PARSE_OK) {
    const char *expected_source = test->expected_source;
    if (expected_source == NULL) expected_source = "/dev/stdin";

    int expected_raw_args_start = test->expected_raw_args_start;
    if (expected_raw_args_start == 0) expected_raw_args_start = argc;

    ok = (
      strcmp(options.source_file, expected_source) == 0 &&
      options.print_result == test->expected_print_result &&
      options.print_result_explicit == test->expected_print_result_explicit &&
      options.with_source_map == !test->expected_without_source_map &&
      options.raw_args_start == expected_raw_args_start &&
      options.definition_count == test->expected_definitions &&
      error[0] == '\0'
    );
  } else if (ok && status == CLI_PARSE_HELP) {
    ok = (error[0] == '\0');
  }

  char actual[ERR_MSG_SIZE + 100] = {'\0'};
  snprintf(
    actual,
    sizeof(actual),
    "status=%d, source=%s, print=%d, explicit=%d, map=%d, raw=%d, definitions=%zu, error=%s",
    status,
    options.source_file != NULL ? options.source_file : "(null)",
    options.print_result,
    options.print_result_explicit,
    options.with_source_map,
    options.raw_args_start,
    options.definition_count,
    error
  );

  report_test(
    test->name,
    ok,
    "expected parser status and option fields",
    actual,
    passed,
    failed
  );
  clean_cli_args(&options);
}

static void check(
  const char *name,
  bool ok,
  size_t *passed,
  size_t *failed
) {
  report_test(name, ok, "true", ok ? "true" : "false", passed, failed);
}

// Check the compile-time list independently of runtime variable definitions.
static void test_compile_time_definitions(size_t *passed, size_t *failed) {
  char text[] = "S=s:a=b:c";
  char *argv[] = {
    "lispico-confetti",
    "-Dlimit=u32:1",
    "--define=limit=i32:42",
    "-D", text,
    "-Dtarget=name:foo",
    "-Dflag=f32:1.5",
    "-Dflag",
    "--", "-Dlimit=u32:100",
  };
  CliOptions options = {0};
  char error[ERR_MSG_SIZE] = {0};
  CliParseStatus status = parse_cli_args(
    sizeof(argv) / sizeof(argv[0]),
    argv,
    &options,
    error,
    sizeof(error)
  );
  check("typed compile-time arguments parse", status == CLI_PARSE_OK, passed, failed);

  const ParseTimeDefinition *limit = options.compile_time_definitions;
  const ParseTimeDefinition *string = limit != NULL ? limit->next : NULL;
  const ParseTimeDefinition *target = string != NULL ? string->next : NULL;
  const ParseTimeDefinition *flag = target != NULL ? target->next : NULL;
  int32_t number = 0;
  if (limit != NULL) memcpy(&number, &limit->value.data, sizeof(number));
  check(
    "last typed definition wins",
    limit != NULL &&
      strcmp(limit->name, "limit") == 0 &&
      limit->value.kind == EXPR_I32 &&
      number == 42,
    passed,
    failed
  );
  // The text starts after the four bytes of “S=s:”. The name is owned by
  // the CLI list; the string’s contents still borrow the original argv.
  check(
    "definition string borrows argv",
    string != NULL &&
      strcmp(string->name, "S") == 0 &&
      string->value.kind == EXPR_STRING &&
      string->value.text == (text + 4u) &&
      string->value.text_length == 5u &&
      strcmp(string->value.text, "a=b:c") == 0,
    passed,
    failed
  );
  check(
    "definition name value",
    target != NULL &&
      target->value.kind == EXPR_NAME &&
      strcmp(target->value.text, "foo") == 0,
    passed,
    failed
  );
  check(
    "flag replaces typed value without adding another list node",
    flag != NULL &&
      flag->value.kind == EXPR_U32 &&
      flag->value.data == 1u &&
      flag->next == NULL &&
      options.compile_time_definitions_tail == flag &&
      options.definition_count == 0,
    passed,
    failed
  );
  clean_cli_args(&options);
  check("cleanup preserves borrowed argv", strcmp(text, "S=s:a=b:c") == 0, passed, failed);
}

// Check actual stored values, array gaps, borrowed string pointers and
// order-dependent freezing, not merely the number of parsed definitions.
static void test_definitions(size_t *passed, size_t *failed) {
  char *argv[] = {
    "lispico-confetti",
    "--var", "count", "i32:-123",
    "--var", "message", "s:Hello, world!",
    "--arr", "flags", "u32", "3", "true", "0", "false",
    "--arr", "names", "s", "3", "Alice", "", "--help",
    "--arr-new", "sparse", "s", "3",
    "--arr-set", "sparse", "1", "[middle, value]",
    "--freeze", "sparse",
    "-ps", "program.confetti",
    "--", "--debug", "two words",
  };
  int argc = (int)(sizeof(argv) / sizeof(argv[0]));

  CliOptions options = {0};
  char error[ERR_MSG_SIZE] = {'\0'};
  CliParseStatus status = parse_cli_args(
    argc,
    argv,
    &options,
    error,
    sizeof(error)
  );

  bool parsed = (status == CLI_PARSE_OK && options.definition_count == 5);
  check("mixed definition parsing", parsed, passed, failed);
  if (parsed) {
    const CliDefinition *count = &options.definitions[0];
    const CliDefinition *message = &options.definitions[1];
    const CliDefinition *flags = &options.definitions[2];
    const CliDefinition *names = &options.definitions[3];
    const CliDefinition *sparse = &options.definitions[4];

    check(
      "typed i32 scalar",
      count->kind == SYM_VARIABLE &&
      strcmp(count->name, "count") == 0 &&
      count->as.value.type == TYPE_I32 &&
      count->as.value.as.i32 == -123,
      passed,
      failed
    );
    check(
      "borrowed scalar string",
      message->kind == SYM_VARIABLE &&
      message->as.value.type == TYPE_STRING &&
      message->as.value.as.string.data == argv[6] + 2 && // +2 to skip `s:` prefix
      message->as.value.as.string.length == strlen("Hello, world!"),
      passed,
      failed
    );
    check(
      "numeric array with pseudo-booleans",
      flags->kind == SYM_ARRAY &&
      flags->as.array.element_type == TYPE_U32 &&
      flags->as.array.length == 3 &&
      ((const uint32_t *)flags->as.array.data)[0] == 1 &&
      ((const uint32_t *)flags->as.array.data)[1] == 0 &&
      ((const uint32_t *)flags->as.array.data)[2] == 0,
      passed,
      failed
    );
    const String *name_values = names->as.array.data;
    check(
      "literal string elements including empty and option-looking arguments",
      names->kind == SYM_ARRAY &&
      names->as.array.element_type == TYPE_STRING &&
      names->as.array.length == 3 &&
      name_values[0].data == argv[18] &&
      name_values[1].data == argv[19] &&
      name_values[1].length == 0 &&
      name_values[2].data == argv[20] &&
      strcmp(name_values[2].data, "--help") == 0,
      passed,
      failed
    );
    const String *sparse_values = sparse->as.array.data;
    check(
      "sparse string gaps remain NULL and supplied strings remain borrowed",
      sparse->kind == SYM_ARRAY &&
      sparse->frozen &&
      sparse->as.array.element_type == TYPE_STRING &&
      sparse->as.array.length == 3 &&
      sparse_values[0].data == NULL && sparse_values[0].length == 0 &&
      sparse_values[1].data == argv[28] &&
      sparse_values[1].length == strlen(argv[28]) &&
      sparse_values[2].data == NULL && sparse_values[2].length == 0,
      passed,
      failed
    );
    check(
      "grouped source, print flag and raw argument boundary",
      options.print_result &&
      strcmp(options.source_file, "program.confetti") == 0 &&
      options.raw_args_start == argc - 2 &&
      strcmp(argv[options.raw_args_start], "--debug") == 0,
      passed,
      failed
    );
  }

  clean_cli_args(&options);
  CliOptions empty = {0};
  check("cleanup wipes the options structure", memcmp(&options, &empty, sizeof(options)) == 0,
    passed, failed);
}

static void test_invalid_api(size_t *passed, size_t *failed) {
  CliOptions options = {0};
  char error[ERR_MSG_SIZE] = {'\0'};
  char *argv[] = { "lispico-confetti" };

  check(
    "reject negative argc",
    parse_cli_args(-1, argv, &options, error, sizeof(error)) == CLI_PARSE_ERROR,
    passed,
    failed
  );
  check(
    "reject NULL argv with positive argc",
    parse_cli_args(1, NULL, &options, error, sizeof(error)) == CLI_PARSE_ERROR,
    passed,
    failed
  );
  check(
    "reject NULL options",
    parse_cli_args(1, argv, NULL, error, sizeof(error)) == CLI_PARSE_ERROR,
    passed,
    failed
  );
  check(
    "allow zero argc and NULL argv",
    parse_cli_args(0, NULL, &options, error, sizeof(error)) == CLI_PARSE_OK &&
    options.raw_args_start == 0 && strcmp(options.source_file, "/dev/stdin") == 0,
    passed,
    failed
  );
  clean_cli_args(&options);
  clean_cli_args(NULL);
}

static void test_usage(size_t *passed, size_t *failed) {
  FILE *stream = tmpfile();
  if (stream == NULL) {
    check("usage can be written to a stream", false, passed, failed);
    return;
  }

  print_cli_usage(stream, "custom-lispico");
  rewind(stream);
  char buffer[8192] = {'\0'};
  size_t length = fread(buffer, 1, sizeof(buffer) - 1u, stream);
  fclose(stream);

  check(
    "usage documents array options",
    length > 0 &&
    strstr(buffer, "Usage: custom-lispico") != NULL &&
    strstr(buffer, "--arr NAME TYPE") != NULL &&
    strstr(buffer, "--arr-new NAME TYPE") != NULL &&
    strstr(buffer, "--arr-set NAME IDX VAL") != NULL &&
    strstr(buffer, "--freeze NAME") != NULL &&
    strstr(buffer, "--expression-initial-capacity N") != NULL &&
    strstr(buffer, "--expression-max-capacity N") != NULL &&
    strstr(buffer, "--expression-allocation-initial-capacity N") != NULL &&
    strstr(buffer, "--expression-allocation-max-capacity N") != NULL &&
    strstr(buffer, "--fixed-expression-storage") != NULL &&
    strstr(buffer, "--no-source-map") != NULL &&
    strstr(buffer, "--source-context-before=N") != NULL &&
    strstr(buffer, "--source-highlight=MODE") != NULL &&
    strstr(buffer, "--source-highlight-sh=CMD") != NULL,
    passed,
    failed
  );
}

// Capacity options share the same parser in both desktop executables.
static void test_expression_storage_options(size_t *passed, size_t *failed) {
  struct {
    const char *name;
    char *argv[16];
    CliParseStatus expected_status;
    bool fixed;
    uint32_t initial;
    uint32_t maximum;
    uint32_t allocation_initial;
    uint32_t allocation_maximum;
  } cases[] = {
    {
      .name = "default dynamic expression storage",
      .argv = {"lispico-confetti"},
      .expected_status = CLI_PARSE_OK,
      .initial = EXPR_CAPACITY,
      .maximum = EXPR_MAX_CAPACITY,
      .allocation_initial = EXPR_ALLOCATION_CAPACITY,
      .allocation_maximum = EXPR_ALLOCATION_MAX_CAPACITY,
    },
    {
      .name = "mixed capacity forms and repeated options",
      .argv = {
        "lispico-confetti",
        "--expression-max-capacity=17",
        "--expression-initial-capacity",
        "8",
        "--expression-initial-capacity=3",
        "--expression-allocation-max-capacity",
        "13",
        "--expression-allocation-initial-capacity=2",
      },
      .expected_status = CLI_PARSE_OK,
      .initial = 3,
      .maximum = 17,
      .allocation_initial = 2,
      .allocation_maximum = 13,
    },
    {
      .name = "fixed mode ignores maximum relationships",
      .argv = {
        "lispico-confetti",
        "--expression-max-capacity=1",
        "--expression-allocation-max-capacity=1",
        "--fixed-expression-storage",
      },
      .expected_status = CLI_PARSE_OK,
      .fixed = true,
      .initial = EXPR_CAPACITY,
      .maximum = 1,
      .allocation_initial = EXPR_ALLOCATION_CAPACITY,
      .allocation_maximum = 1,
    },
    {
      .name = "raw arguments do not affect capacity options",
      .argv = {
        "lispico-confetti",
        "--",
        "--fixed-expression-storage",
        "--expression-max-capacity=0",
      },
      .expected_status = CLI_PARSE_OK,
      .initial = EXPR_CAPACITY,
      .maximum = EXPR_MAX_CAPACITY,
      .allocation_initial = EXPR_ALLOCATION_CAPACITY,
      .allocation_maximum = EXPR_ALLOCATION_MAX_CAPACITY,
    },
    {
      .name = "expression maximum below initial",
      .argv = {"lispico-confetti", "--expression-max-capacity=1"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "allocation maximum below initial",
      .argv = {"lispico-confetti", "--expression-allocation-max-capacity=1"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "zero initial capacity",
      .argv = {"lispico-confetti", "--expression-initial-capacity=0"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "overflowing maximum",
      .argv = {"lispico-confetti", "--expression-max-capacity=4294967296"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "empty allocation capacity",
      .argv = {"lispico-confetti", "--expression-allocation-initial-capacity="},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "negative allocation maximum",
      .argv = {"lispico-confetti", "--expression-allocation-max-capacity=-1"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "missing initial capacity",
      .argv = {"lispico-confetti", "--expression-initial-capacity"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "capacity missing before raw arguments separator",
      .argv = {"lispico-confetti", "--expression-allocation-max-capacity", "--"},
      .expected_status = CLI_PARSE_ERROR,
    },
    {
      .name = "capacity must be decimal",
      .argv = {"lispico-confetti", "--expression-initial-capacity=0x100"},
      .expected_status = CLI_PARSE_ERROR,
    },
  };

  for (size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); ++i) {
    int argc = 0;
    while (argc < 16 && cases[i].argv[argc] != NULL) argc++;
    CliOptions options = {0};
    char error[ERR_MSG_SIZE] = {'\0'};
    CliParseStatus status = parse_cli_args(
      argc,
      cases[i].argv,
      &options,
      error,
      sizeof(error)
    );
    bool ok = status == cases[i].expected_status;
    if (ok && status == CLI_PARSE_OK) {
      ok = (
        options.fixed_expression_storage == cases[i].fixed &&
        options.expression_initial_capacity == cases[i].initial &&
        options.expression_max_capacity == cases[i].maximum &&
        options.expression_allocation_initial_capacity == cases[i].allocation_initial &&
        options.expression_allocation_max_capacity == cases[i].allocation_maximum &&
        error[0] == '\0'
      );
    } else if (ok) {
      ok = error[0] != '\0';
    }
    check(cases[i].name, ok, passed, failed);
    clean_cli_args(&options);
  }
}

// Exercise the configurable source excerpt size without involving evaluation.
static void test_source_context_before(size_t *passed, size_t *failed) {
  struct {
    const char *name;
    char *argv[5];
    CliParseStatus expected_status;
    uint32_t expected_lines;
  } cases[] = {
    { "default three preceding lines", {"lispico-confetti", NULL}, CLI_PARSE_OK, 3u },
    { "equals form", {"lispico-confetti", "--source-context-before=5", NULL}, CLI_PARSE_OK, 5u },
    { "separate value form", {"lispico-confetti", "--source-context-before", "2", NULL}, CLI_PARSE_OK, 2u },
    { "zero preceding lines", {"lispico-confetti", "--source-context-before=0", NULL}, CLI_PARSE_OK, 0u },
    { "source option after a source path", {"lispico-confetti", "file.confetti", "--source-context-before=1", NULL}, CLI_PARSE_OK, 1u },
    { "missing context value", {"lispico-confetti", "--source-context-before", NULL}, CLI_PARSE_ERROR, 0u },
    { "negative context value", {"lispico-confetti", "--source-context-before=-1", NULL}, CLI_PARSE_ERROR, 0u },
    { "non-numeric context value", {"lispico-confetti", "--source-context-before=many", NULL}, CLI_PARSE_ERROR, 0u },
    { "empty context value", {"lispico-confetti", "--source-context-before=", NULL}, CLI_PARSE_ERROR, 0u },
    { "overflowing context value", {"lispico-confetti", "--source-context-before=4294967296", NULL}, CLI_PARSE_ERROR, 0u },
  };

  for (size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); ++i) {
    int argc = 0;
    while (cases[i].argv[argc] != NULL) ++argc;

    CliOptions options = {0};
    char error[ERR_MSG_SIZE] = {'\0'};
    CliParseStatus status = parse_cli_args(
      argc,
      cases[i].argv,
      &options,
      error,
      sizeof(error)
    );
    bool ok = (status == cases[i].expected_status);
    if (ok && status == CLI_PARSE_OK)
      ok = (options.source_context_before == cases[i].expected_lines);
    if (ok && status == CLI_PARSE_ERROR)
      ok = (error[0] != '\0');

    check(cases[i].name, ok, passed, failed);
    clean_cli_args(&options);
  }
}

// Highlighting configuration belongs to the CLI, but environment fallback is
// intentionally resolved later by the desktop executable.
static void test_source_highlighting_options(size_t *passed, size_t *failed) {
  struct {
    const char *name;
    char *argv[5];
    CliParseStatus expected_status;
    const char *expected_mode;
    const char *expected_command;
  } cases[] = {
    { "default highlight is deferred to the host", {"lispico-confetti", NULL}, CLI_PARSE_OK, NULL, NULL },
    { "bat highlight mode", {"lispico-confetti", "--source-highlight=bat", NULL}, CLI_PARSE_OK, "bat", NULL },
    { "none highlight mode", {"lispico-confetti", "--source-highlight=none", NULL}, CLI_PARSE_OK, "none", NULL },
    { "shell highlight mode", {"lispico-confetti", "--source-highlight=sh", NULL}, CLI_PARSE_OK, "sh", NULL },
    { "separate highlight mode", {"lispico-confetti", "--source-highlight", "bat", NULL}, CLI_PARSE_OK, "bat", NULL },
    { "equals shell command", {"lispico-confetti", "--source-highlight-sh=printf hi", NULL}, CLI_PARSE_OK, NULL, "printf hi" },
    { "separate shell command", {"lispico-confetti", "--source-highlight-sh", "cat", NULL}, CLI_PARSE_OK, NULL, "cat" },
    { "CLI command follows mode", {"lispico-confetti", "--source-highlight=sh", "--source-highlight-sh=cat", NULL}, CLI_PARSE_OK, "sh", "cat" },
    { "unknown highlight mode", {"lispico-confetti", "--source-highlight=other", NULL}, CLI_PARSE_ERROR, NULL, NULL },
    { "empty highlight mode", {"lispico-confetti", "--source-highlight=", NULL}, CLI_PARSE_ERROR, NULL, NULL },
    { "missing highlight mode", {"lispico-confetti", "--source-highlight", NULL}, CLI_PARSE_ERROR, NULL, NULL },
    { "missing shell command", {"lispico-confetti", "--source-highlight-sh", NULL}, CLI_PARSE_ERROR, NULL, NULL },
  };

  for (size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); ++i) {
    int argc = 0;
    while (cases[i].argv[argc] != NULL) ++argc;

    CliOptions options = {0};
    char error[ERR_MSG_SIZE] = {'\0'};
    CliParseStatus status = parse_cli_args(
      argc,
      cases[i].argv,
      &options,
      error,
      sizeof(error)
    );

    bool ok = (status == cases[i].expected_status);
    if (ok && status == CLI_PARSE_OK) {
      ok = (
        options.source_highlight == cases[i].expected_mode ||
        (
          options.source_highlight != NULL && cases[i].expected_mode != NULL &&
          strcmp(options.source_highlight, cases[i].expected_mode) == 0
        )
      ) && (
        options.source_highlight_sh == cases[i].expected_command ||
        (
          options.source_highlight_sh != NULL && cases[i].expected_command != NULL &&
          strcmp(options.source_highlight_sh, cases[i].expected_command) == 0
        )
      );
    }
    if (ok && status == CLI_PARSE_ERROR) ok = (error[0] != '\0');
    check(cases[i].name, ok, passed, failed);
    clean_cli_args(&options);
  }
}

int main(void) {
  set_term_colors();

  const ParseTest cases[] = {
    { .name = "no arguments", .argv = {"lispico-confetti"}, .expected_status = CLI_PARSE_OK },
    { .name = "source map disabled before positional source",
      .argv = {"lispico-confetti", "--no-source-map", "script.confetti"},
      .expected_status = CLI_PARSE_OK, .expected_source = "script.confetti",
      .expected_without_source_map = true },
    { .name = "source map disabled after positional source",
      .argv = {"lispico-confetti", "script.confetti", "--no-source-map"},
      .expected_status = CLI_PARSE_OK, .expected_source = "script.confetti",
      .expected_without_source_map = true },
    { .name = "positional source", .argv = {"lispico-confetti", "script.confetti"},
      .expected_status = CLI_PARSE_OK, .expected_source = "script.confetti" },
    { .name = "stdin positional dash", .argv = {"lispico-confetti", "-"},
      .expected_status = CLI_PARSE_OK },
    { .name = "short source option", .argv = {"lispico-confetti", "-s", "script.confetti"},
      .expected_status = CLI_PARSE_OK, .expected_source = "script.confetti" },
    { .name = "long source option", .argv = {"lispico-confetti", "--source-file", "script.confetti"},
      .expected_status = CLI_PARSE_OK, .expected_source = "script.confetti" },
    { .name = "long equals source option", .argv = {"lispico-confetti", "--source-file=-file"},
      .expected_status = CLI_PARSE_OK, .expected_source = "-file" },
    { .name = "grouped print and source", .argv = {"lispico-confetti", "-ps", "script.confetti"},
      .expected_status = CLI_PARSE_OK,
      .expected_print_result = true,
      .expected_print_result_explicit = true,
      .expected_source = "script.confetti" },
    { .name = "explicit long print-result",
      .argv = {"lispico-confetti", "--print-result"},
      .expected_status = CLI_PARSE_OK,
      .expected_print_result = true,
      .expected_print_result_explicit = true },
    { .name = "explicit no-print-result",
      .argv = {"lispico-confetti", "--no-print-result"},
      .expected_status = CLI_PARSE_OK,
      .expected_print_result_explicit = true },
    { .name = "no-print-result wins when last",
      .argv = {"lispico-confetti", "-p", "--no-print-result"},
      .expected_status = CLI_PARSE_OK,
      .expected_print_result_explicit = true },
    { .name = "print-result wins when last",
      .argv = {"lispico-confetti", "--no-print-result", "-p"},
      .expected_status = CLI_PARSE_OK,
      .expected_print_result = true,
      .expected_print_result_explicit = true },
    { .name = "grouped print and help", .argv = {"lispico-confetti", "-ph"},
      .expected_status = CLI_PARSE_HELP },
    { .name = "long help", .argv = {"lispico-confetti", "--help", "--bad"},
      .expected_status = CLI_PARSE_HELP },
    { .name = "short help", .argv = {"lispico-confetti", "-h"},
      .expected_status = CLI_PARSE_HELP },
    { .name = "options after positional source", .argv = {"lispico-confetti", "script.confetti", "-p"},
      .expected_status = CLI_PARSE_OK,
      .expected_source = "script.confetti",
      .expected_print_result = true,
      .expected_print_result_explicit = true },
    { .name = "raw arguments", .argv = {"lispico-confetti", "-p", "--", "--help", "--var"},
      .expected_status = CLI_PARSE_OK,
      .expected_print_result = true,
      .expected_print_result_explicit = true,
      .expected_raw_args_start = 3 },
    { .name = "raw arguments immediately after executable",
      .argv = {"lispico-confetti", "--", "script.confetti"}, .expected_status = CLI_PARSE_OK,
      .expected_raw_args_start = 2 },
    { .name = "empty raw arguments", .argv = {"lispico-confetti", "--"},
      .expected_status = CLI_PARSE_OK },
    { .name = "typed scalar", .argv = {"lispico-confetti", "--var", "count", "i32:123"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "empty scalar string", .argv = {"lispico-confetti", "--var", "text", "s:"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "dense numeric array", .argv = {"lispico-confetti", "--arr", "x", "u32", "3", "1", "2", "3"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "dense array consumes option-like values",
      .argv = {"lispico-confetti", "--arr", "x", "s", "3", "--", "--help", "-p"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "zero-length dense array", .argv = {"lispico-confetti", "--arr", "x", "u32", "0"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "zero-length sparse array", .argv = {"lispico-confetti", "--arr-new", "x", "s", "0"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "sparse array and assignment",
      .argv = {"lispico-confetti", "--arr-new", "x", "i32", "3", "--arr-set", "x", "2", "-7"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "assign into dense array",
      .argv = {"lispico-confetti", "--arr", "x", "u32", "1", "2", "--arr-set", "x", "0", "3"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "freeze scalar", .argv = {"lispico-confetti", "--var", "x", "u32:1", "--freeze", "x"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "freeze array", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "2", "--freeze", "x"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },
    { .name = "repeat freeze marker", .argv = {"lispico-confetti", "--var", "x", "u32:1", "--freeze", "x", "--freeze", "x"},
      .expected_status = CLI_PARSE_OK, .expected_definitions = 1 },

    { .name = "unknown long option", .argv = {"lispico-confetti", "--unknown"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "unknown option" },
    { .name = "unknown short option", .argv = {"lispico-confetti", "-q"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "unknown short option" },
    { .name = "short source must be last", .argv = {"lispico-confetti", "-sp", "file"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "must be last" },
    { .name = "grouped source before help is invalid", .argv = {"lispico-confetti", "-psh", "file"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "must be last" },
    { .name = "missing source for -s", .argv = {"lispico-confetti", "-s"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires a file path" },
    { .name = "missing source for -ps", .argv = {"lispico-confetti", "-ps"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires a file path" },
    { .name = "empty source path", .argv = {"lispico-confetti", "--source-file="},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "cannot be empty" },
    { .name = "duplicate source", .argv = {"lispico-confetti", "-s", "file", "another"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "more than once" },
    { .name = "missing variable operands", .argv = {"lispico-confetti", "--var", "x"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires NAME" },
    { .name = "missing variable type separator", .argv = {"lispico-confetti", "--var", "x", "123"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires TYPE:VALUE" },
    { .name = "unsupported variable type", .argv = {"lispico-confetti", "--var", "x", "bool:true"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "unsupported type" },
    { .name = "invalid numeric scalar", .argv = {"lispico-confetti", "--var", "x", "u32:-1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid or out-of-range" },
    { .name = "scalar numeric overflow", .argv = {"lispico-confetti", "--var", "x", "i32:2147483648"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid or out-of-range" },
    { .name = "reserved empty definition", .argv = {"lispico-confetti", "--var", "empty", "s:value"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid command-line definition name" },
    { .name = "empty definition name", .argv = {"lispico-confetti", "--var", "", "s:value"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid command-line definition name" },
    { .name = "duplicate scalar", .argv = {"lispico-confetti", "--var", "x", "u32:1", "--var", "x", "u32:2"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "more than once" },
    { .name = "duplicate scalar and array", .argv = {"lispico-confetti", "--var", "x", "u32:1", "--arr-new", "x", "u32", "2"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "more than once" },
    { .name = "missing array length", .argv = {"lispico-confetti", "--arr", "x", "u32"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires NAME" },
    { .name = "missing dense elements", .argv = {"lispico-confetti", "--arr", "x", "u32", "3", "1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "fewer elements" },
    { .name = "array invalid length", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "-1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid length" },
    { .name = "array length overflow", .argv = {"lispico-confetti", "--arr", "x", "u32", "4294967296"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid length" },
    { .name = "array unsupported type", .argv = {"lispico-confetti", "--arr-new", "x", "bool", "2"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "unsupported element type" },
    { .name = "array invalid element", .argv = {"lispico-confetti", "--arr", "x", "i32", "2", "1", "2.5"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "at index 1" },
    { .name = "array element overflow", .argv = {"lispico-confetti", "--arr", "x", "u32", "1", "4294967296"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "at index 0" },
    { .name = "array set before definition", .argv = {"lispico-confetti", "--arr-set", "x", "0", "1", "--arr-new", "x", "u32", "1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "not previously defined" },
    { .name = "array set on scalar", .argv = {"lispico-confetti", "--var", "x", "u32:1", "--arr-set", "x", "0", "2"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "not previously defined" },
    { .name = "array set out of bounds", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "2", "--arr-set", "x", "2", "1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "out of bounds" },
    { .name = "array set negative index", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "2", "--arr-set", "x", "-1", "1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "out of bounds" },
    { .name = "array set malformed index", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "2", "--arr-set", "x", "1x", "1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "out of bounds" },
    { .name = "array set invalid value", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "1", "--arr-set", "x", "0", "-1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "invalid element value" },
    { .name = "array set after freeze", .argv = {"lispico-confetti", "--arr-new", "x", "u32", "1", "--freeze", "x", "--arr-set", "x", "0", "1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "is frozen" },
    { .name = "freeze before definition", .argv = {"lispico-confetti", "--freeze", "x", "--var", "x", "u32:1"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "cannot freeze undefined" },
    { .name = "freeze nonexistent built-in", .argv = {"lispico-confetti", "--freeze", "argc"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "cannot freeze undefined" },
    { .name = "missing freeze name", .argv = {"lispico-confetti", "--freeze"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires NAME" },
    { .name = "missing array set values", .argv = {"lispico-confetti", "--arr-set", "x", "0"},
      .expected_status = CLI_PARSE_ERROR, .expected_error = "requires NAME" },
  };

  size_t passed = 0;
  size_t failed = 0;

  print_test_header("parse_cli_args() argument and error cases");
  for (size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); ++i)
    run_parse_test(&cases[i], &passed, &failed);

  print_test_header("parse_cli_args() stored definitions and ownership");
  test_definitions(&passed, &failed);
  test_compile_time_definitions(&passed, &failed);

  print_test_header("parse_cli_args() API validation and usage");
  test_invalid_api(&passed, &failed);
  test_usage(&passed, &failed);
  test_expression_storage_options(&passed, &failed);
  test_source_context_before(&passed, &failed);
  test_source_highlighting_options(&passed, &failed);

  return summary_report("CLI argument parser", passed, failed);
}
