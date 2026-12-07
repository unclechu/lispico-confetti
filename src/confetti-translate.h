#pragma once

#include <stdbool.h>
#include <stddef.h>

// ParseDiagnostic (without linking Lispico’s S-expression parser).
#include "../lispico/src/parse.h"

#include "../lispico/src/source-registry.h"
#include "../lispico/src/storage.h"

// Parse one in-memory Confetti source. Preserves the existing no-filesystem API.
// Source must be NUL-terminated at source[length]. Expressions are reset first.
bool parse_confetti_source(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  char (*error)[ERR_MSG_SIZE]
);

// Expand literal `include "PATH"` directives recursively during translation.
// Resolve paths relative to their containing file, or cwd for stdin. Source
// maps are optional; when enabled the main source must be registry entry 0.
bool parse_confetti_source_with_includes(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  char (*error)[ERR_MSG_SIZE]
);

// Capture the failing source position and include chain for host rendering.
// The caller owns both the root source and the source registry.
bool parse_confetti_source_with_includes_diagnostic(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  char (*error)[ERR_MSG_SIZE],
  ParseDiagnostic *diagnostic
);

// Like `parse_confetti_source()`, but also return parse-time (instruction) declarations.
// The caller owns `metadata` and releases it with `free_program_metadata()`.
// It must be zero-initialized before first use. Re-parsing clears its old
// contents; parsing failure leaves both metadata and expressions empty.
// Passing NULL discards collected instructions, while still removing them
// from the parsed expression tree.
bool parse_confetti_source_with_metadata(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE]
);

// Like `parse_confetti_source_with_includes_diagnostic()`, with optional instruction
// metadata output. Instructions from included files are collected in encounter
// order. Source locations are retained only if the expression map is enabled;
// `source_id` refers to the same `SourceRegistry` used for expression locations.
bool parse_confetti_source_with_includes_diagnostic_metadata(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE],
  ParseDiagnostic *diagnostic
);

// Like `parse_confetti_source_with_metadata()`, but resolve compile-time conditions
// against the host-supplied definitions and preceding source `define` and `undefine` operations.
// NULL means no initial host definitions. The host list remains borrowed and unchanged;
// source definition overrides are parse-local and shared across all includes.
bool parse_confetti_source_with_definitions(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const ParseTimeDefinition *definitions,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE]
);

// The full include-aware entry point with compile-time definitions.
// Existing parser APIs begin with an empty host definition set.
bool parse_confetti_source_with_includes_diagnostic_metadata_definitions(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  const ParseTimeDefinition *definitions,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE],
  ParseDiagnostic *diagnostic
);
