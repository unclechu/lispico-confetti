#define _POSIX_C_SOURCE 200809L
#define PARSE_IMPLEMENTATION

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../confetti/confetti.h"
#include "../lispico/src/expression.h"
#include "../lispico/src/number.h"
#include "../lispico/src/hex-byte.h"
#include "../lispico/src/wipe-memory.h"
#include "confetti-translate.h"
#include "../lispico/src/parse-fragment-definitions.h"

#define SYNTAX_CAPACITY_GROW(capacity) (capacity == 0 ? 32u : capacity * 2u)

// Normalize one logical source expression (including any continuations) before
// applying parse-time semantics. Ordinary calls and macro calls share exactly
// the same syntax rules. Only surviving nodes occupy runtime expression slots.
typedef struct {
  ExpressionSourceLocation location;
  uint32_t numeric_text; // Scratch text index for numeric literal spelling.
} ConfettiSyntaxSite;

typedef struct {
  Expression *expressions;
  ConfettiSyntaxSite *sites;
  size_t count;
  size_t capacity;
  ExpressionAllocation *texts;
  size_t text_count;
  size_t text_capacity;
  bool allocation_failed; // Allocation failures cannot be deferred with branch diagnostics.
} ConfettiSyntax;

// A sequence of sibling expressions. An include can contribute any number of
// expressions without creating a wrapper node or introducing another scope.
typedef ParsedExpressions ConfettiExpressions;

typedef struct {
  Interpreter *interpreter;
  const char *source;
  size_t source_length;
  const char *path;
  uint32_t source_id;
  Parser *parser; // Shared parse-time state for this source occurrence.
  ConfettiSyntax *syntax; // Scratch buffers owned by the current source unit.
  uint32_t syntax_depth; // Bound recursion while lowering nested blocks.
  ParseDiagnostic *diagnostic;
  char (*error)[ERR_MSG_SIZE];

  // Cache the last source position while assigning optional source locations.
  size_t location_scan_offset;
  uint32_t location_scan_line;
  uint32_t location_scan_column;
} ConfettiTranslator;

static Expression *translation_expressions(ConfettiTranslator *translator) {
  return translator->syntax->expressions;
}

// Retain the scratch arrays across logical source items. Macro definitions
// have their own copied ASTs, so none of their nodes refer to these buffers.
static void reset_confetti_syntax(const MemoryState *memory, ConfettiSyntax *syntax) {
  for (size_t i = 0; i < syntax->text_count; ++i) {
    memory_shred(memory, syntax->texts[i].data, syntax->texts[i].size);
    memory_deallocate(memory, syntax->texts[i].data);
  }
  // These arrays remain allocated for the next source item. Erase the used
  // entries now, including stale pointers to the text just released.
  memory_reset(memory, syntax->texts, syntax->text_count * sizeof(*syntax->texts));
  memory_reset(memory, syntax->expressions, syntax->count * sizeof(*syntax->expressions));
  memory_reset(memory, syntax->sites, syntax->count * sizeof(*syntax->sites));
  syntax->text_count = 0;
  syntax->count = 0;
  syntax->allocation_failed = false;
}

static void clean_confetti_syntax(const MemoryState *memory, ConfettiSyntax *syntax) {
  reset_confetti_syntax(memory, syntax);
  // Wipe the complete allocations, including unused capacity.
  memory_shred(memory, syntax->texts, syntax->text_capacity * sizeof(*syntax->texts));
  memory_deallocate(memory, syntax->texts);
  memory_shred(memory, syntax->expressions, syntax->capacity * sizeof(*syntax->expressions));
  memory_deallocate(memory, syntax->expressions);
  memory_shred(memory, syntax->sites, syntax->capacity * sizeof(*syntax->sites));
  memory_deallocate(memory, syntax->sites);
  *syntax = (ConfettiSyntax) {0};
}

// Grow temporary storage independently of the configured expression tables.
static bool reserve_confetti_syntax(ConfettiTranslator *translator) {
  ConfettiSyntax *syntax = translator->syntax;
  if (syntax->count < syntax->capacity) return true;
  size_t capacity = SYNTAX_CAPACITY_GROW(syntax->capacity);

  if (
    capacity <= syntax->capacity ||
    capacity > EXPR_NONE ||
    capacity > (SIZE_MAX / sizeof(*syntax->expressions)) ||
    capacity > (SIZE_MAX / sizeof(*syntax->sites))
  ) return false;

  // Both arrays share expression indices and capacity. Allocate both before
  // replacing either one, so a failed second allocation cannot leave their
  // pointers and recorded capacity inconsistent.
  size_t expressions_size = capacity * sizeof(*syntax->expressions);
  size_t sites_size = capacity * sizeof(*syntax->sites);
  Expression *expressions = memory_allocate(&translator->interpreter->memory, expressions_size);
  if (expressions == NULL) return false;
  ConfettiSyntaxSite *sites = memory_allocate(&translator->interpreter->memory, sites_size);
  if (sites == NULL) {
    memory_shred(&translator->interpreter->memory, expressions, expressions_size);
    memory_deallocate(&translator->interpreter->memory, expressions);
    return false;
  }

  // Only live entries need to be copied. Wipe all of the old capacity,
  // including unused entries, before releasing the two previous allocations.
  if (syntax->count != 0) {
    memcpy(expressions, syntax->expressions, syntax->count * sizeof(*expressions));
    memcpy(sites, syntax->sites, syntax->count * sizeof(*sites));
  }
  memory_shred(
    &translator->interpreter->memory,
    syntax->expressions,
    syntax->capacity * sizeof(*expressions)
  );
  memory_deallocate(&translator->interpreter->memory, syntax->expressions);
  memory_shred(&translator->interpreter->memory, syntax->sites, syntax->capacity * sizeof(*sites));
  memory_deallocate(&translator->interpreter->memory, syntax->sites);

  syntax->expressions = expressions;
  syntax->sites = sites;
  syntax->capacity = capacity;
  return true;
}

// Convert an original source byte offset to a line and byte column. This is
// also used for parse failures with source mapping disabled.
static ExpressionSourceLocation confetti_source_location(
  const ConfettiTranslator *translator,
  size_t offset
) {
  if (offset > translator->source_length) offset = translator->source_length;
  uint32_t line = 1;
  uint32_t column = 1;
  for (size_t i = 0; i < offset; ++i) {
    if (translator->source[i] == '\n') {
      ++line;
      column = 1;
    } else {
      ++column;
    }
  }
  return (ExpressionSourceLocation) {
    .source_id = translator->source_id,
    .byte_offset = (uint32_t)offset,
    .line = line,
    .column = column,
  };
}

static void confetti_record_failure(ConfettiTranslator *translator, size_t offset) {
  if (translator->diagnostic == NULL || translator->diagnostic->has_location) return;
  translator->diagnostic->has_location = true;
  translator->diagnostic->location = confetti_source_location(translator, offset);
  snprintf(
    translator->diagnostic->path,
    sizeof(translator->diagnostic->path),
    "%s",
    translator->path != NULL ? translator->path : "/dev/stdin"
  );
}

// Expansion errors use the same source diagnostic contract as translation.
static bool parser_fail(Parser *parser, const char *message) {
  if (parser->diagnostic != NULL && !parser->diagnostic->has_location) {
    parser->diagnostic->has_location = true;
    parser->diagnostic->location = (ExpressionSourceLocation) {
      .source_id = parser->source_id,
      .byte_offset = (uint32_t)parser->position,
      .line = (uint32_t)parser->line,
      .column = (uint32_t)parser->column,
    };
    snprintf(
      parser->diagnostic->path,
      sizeof(parser->diagnostic->path),
      "%s",
      parser->path != NULL ? parser->path : "/dev/stdin"
    );
  }
  snprintf(*parser->error, ERR_MSG_SIZE, "%s", message);
  return false;
}

static void append_expressions(
  Interpreter *interpreter,
  ParsedExpressions *sequence,
  ParsedExpressions added
) {
  if (added.first == EXPR_NONE) return;

  if (sequence->first == EXPR_NONE)
    sequence->first = added.first;
  else
    interpreter->storage.expressions[sequence->last].next = added.first;

  sequence->last = added.last;
}

static bool new_expression(Parser *parser, uint32_t kind, uint32_t *index) {
  Interpreter *interpreter = parser->interpreter;
  if (allocate_expression(interpreter, kind, index)) return true;
  // Distinguish allocation failure below the configured maximum from reaching
  // a fixed or dynamically growing table’s hard limit.
  if (
    interpreter->storage_growth.expressions_owned &&
    interpreter->expression_count < interpreter->storage_growth.expression_max_capacity
  ) return parser_fail(parser, "Unable to grow expression storage");
  return parser_fail(parser, "Expression capacity exceeded");
}

// Allocate a `String` literal and register in `expression_allocations`
static bool allocate_text(Parser *parser, const char *text, size_t length, uint32_t *index) {
  size_t length_bytes = sizeof(char) * (length + 1); // +1 for `\0`

  // Reuse identical immutable strings, including function and variable names.
  for (uint32_t i = 0; i < parser->interpreter->expression_allocation_count; ++i) {
    const ExpressionAllocation *allocation =
      &parser->interpreter->storage.expression_allocations[i];

    if (
      allocation->data != NULL &&
      allocation->element_type == TYPE_STRING &&
      allocation->length == length &&
      // Account for `\0` terminator
      allocation->size == length_bytes &&
      memcmp(allocation->data, text, length_bytes) == 0
    ) {
      *index = i;
      return true; // Found a string match, re-using
    }
  }

  // No such string found in already allocated table, allocating new
  if (!allocate_expression_data(
    parser->interpreter,
    text,
    length_bytes,
    TYPE_STRING,
    (uint32_t)length,
    index
  ))
    return parser_fail(parser, "Unable to allocate expression text");

  return true;
}

// Register the currently parsed file as include-once by device and inode.
// The directive takes effect immediately, including for recursive includes.
static bool register_include_once(Parser *parser) {
  if (parser->includes == NULL || parser->includes->active == NULL) return true;

  const IncludeFrame *file = parser->includes->active;
  IncludeOnceEntry *entry = *parser->include_once_entries;
  while (entry != NULL) {
    if (entry->device == file->device && entry->inode == file->inode)
      return true;
    entry = entry->next;
  }

  entry = memory_allocate(&parser->interpreter->memory, sizeof(*entry));
  if (entry == NULL)
    return parser_fail(parser, "Unable to allocate include-once file identity");

  // Constructing a FILO stack linked-list chain.
  *entry = (IncludeOnceEntry) {
    .device = file->device,
    .inode = file->inode,
    .next = *parser->include_once_entries,
  };
  *parser->include_once_entries = entry;

  return true;
}

// The shared engine invokes the Confetti include parser, not the Lisp reader.
#include "../lispico/src/parse-fragment-macro-expansion.h"

// Append a range to the children of a list, preserving original sibling links.
static void append_confetti_children(
  ConfettiTranslator *translator,
  uint32_t parent,
  uint32_t *previous,
  ConfettiExpressions added
) {
  if (added.first == EXPR_NONE) return;
  Expression *expressions = translation_expressions(translator);
  if (*previous == EXPR_NONE)
    expressions[parent].first_child = added.first;
  else
    expressions[*previous].next = added.first;
  *previous = added.last;
}

static bool translate_confetti_unit(
  ConfettiTranslator *translator,
  ConfettiExpressions *result
);

// Confetti’s argument lexeme offsets refer to the original source buffer.
// Keep locations in scratch storage even when runtime source maps are disabled:
// parse-time errors still need the exact location of a nested invocation.
static void record_source_location(
  ConfettiTranslator *translator,
  uint32_t index,
  size_t byte_offset
) {
  if (byte_offset >= translator->source_length) return;

  if (byte_offset < translator->location_scan_offset) {
    translator->location_scan_offset = 0;
    translator->location_scan_line = 1;
    translator->location_scan_column = 1;
  }

  while (translator->location_scan_offset < byte_offset) {
    char c = translator->source[translator->location_scan_offset];
    if (c == '\n') {
      ++translator->location_scan_line;
      translator->location_scan_column = 1;
    } else {
      ++translator->location_scan_column;
    }
    ++translator->location_scan_offset;
  }

  translator->syntax->sites[index].location = (ExpressionSourceLocation) {
    .source_id = translator->source_id,
    .byte_offset = (uint32_t)byte_offset,
    .line = translator->location_scan_line,
    .column = translator->location_scan_column,
  };
}

static size_t argument_offset(const conf_argument *argument) {
  return argument != NULL ? argument->lexeme_offset : 0;
}

static size_t directive_offset(const conf_directive *directive) {
  return argument_offset(conf_get_argument(directive, 0));
}

static bool new_translation_expression(
  ConfettiTranslator *translator,
  uint32_t kind, // Runtime `ExpressionKind` or private `MACRO_NODE_*` syntax kind.
  size_t byte_offset,
  uint32_t *index
) {
  if (!reserve_confetti_syntax(translator)) {
    translator->syntax->allocation_failed = true;
    snprintf(*translator->error, ERR_MSG_SIZE, "Unable to allocate temporary Confetti syntax");
    return false;
  }
  *index = (uint32_t)translator->syntax->count++;
  translation_expressions(translator)[*index] = (Expression) {
    .kind = kind,
    .first_child = EXPR_NONE,
    .next = EXPR_NONE,
  };
  translator->syntax->sites[*index] = (ConfettiSyntaxSite) {0};
  record_source_location(translator, *index, byte_offset);
  return true;
}

// Store scratch text, including deferred diagnostics that are not language literals.
static bool store_syntax_text(
  ConfettiTranslator *translator,
  const char *text,
  size_t length,
  uint32_t *allocation_index
) {
  if (length >= SIZE_MAX || length > UINT32_MAX) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Expression text is too long");
    return false;
  }

  ConfettiSyntax *syntax = translator->syntax;
  if (syntax->text_count == syntax->text_capacity) {
    size_t capacity = SYNTAX_CAPACITY_GROW(syntax->text_capacity);
    if (
      capacity <= syntax->text_capacity ||
      capacity > UINT32_MAX ||
      capacity > (SIZE_MAX / sizeof(*syntax->texts))
    ) goto syntax_fail;
    ExpressionAllocation *texts = memory_resize(
      &translator->interpreter->memory,
      syntax->texts,
      syntax->text_capacity * sizeof(*texts),
      capacity * sizeof(*texts)
    );
    if (texts == NULL) goto syntax_fail;
    syntax->texts = texts;
    syntax->text_capacity = capacity;
  }
  char *copy = memory_allocate(&translator->interpreter->memory, length + 1u); // +1 for `\0`
  if (copy == NULL) goto syntax_fail;
  memcpy(copy, text, length);
  copy[length] = '\0';
  *allocation_index = (uint32_t)syntax->text_count;
  syntax->texts[syntax->text_count++] = (ExpressionAllocation) {
    .data = copy,
    .size = length + 1u, // +1 for `\0`
    .element_type = TYPE_STRING,
    .length = (uint32_t)length,
  };
  return true;

  syntax_fail:
    syntax->allocation_failed = true;
    snprintf(*translator->error, ERR_MSG_SIZE, "Unable to allocate temporary Confetti text");
    return false;
}

// Store temporary expression text, preserving explicit lengths and embedded NUL bytes.
static bool store_text(
  ConfettiTranslator *translator,
  const char *text,
  size_t length,
  uint32_t *allocation_index
) {
  if (length >= EXPR_TEXT_SIZE) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Expression text is too long");
    return false;
  }
  return store_syntax_text(translator, text, length, allocation_index);
}

// Allocate new EXPR_NAME expression entry.
static bool new_name(
  ConfettiTranslator *translator,
  const char *name,
  size_t byte_offset,
  uint32_t *index
) {
  if (!new_translation_expression(translator, EXPR_NAME, byte_offset, index)) return false;
  return store_text(
    translator,
    name,
    strlen(name),
    &translation_expressions(translator)[*index].data
  );
}

// Confetti removes its own escape layer first. Decode surviving backslashes
// according to Lispico’s string rules, preserving the explicit byte length.
static bool decode_confetti_string(
  ConfettiTranslator *translator,
  const char *value,
  size_t value_length,
  size_t byte_offset,
  char (*text)[EXPR_TEXT_SIZE],
  size_t *length
) {
  *length = 0;

  for (size_t i = 0; i < value_length; ++i) {
    char c = value[i];
    // Detected escaping sequence.
    if (c == '\\') {
      ++i; // Advance one char forward to ignore escaping backslash
      if (i == value_length) {
        snprintf(
          *translator->error,
          ERR_MSG_SIZE,
          "Unterminated Lispico string escape in argument starting at byte %zu",
          byte_offset
        );
        return false;
      }
      // Recognized Lispico escapes.
      switch (value[i]) {
        case '"': c = '"'; break;
        case '\\': c = '\\'; break; // Escaping backslash as regular text
        case 'n': c = '\n'; break;
        case 'r': c = '\r'; break;
        case 't': c = '\t'; break;
        case '0': c = '\0'; break;
        case 'x': {
          // Decode the Lispico layer after Confetti has removed its own escapes.
          if ((value_length - i) < 3u || !decode_hex_byte(value + i + 1u, &c)) {
            snprintf(*translator->error, ERR_MSG_SIZE, "Invalid hexadecimal byte escape");
            return false;
          }
          i += 2u; // Skip the two hexadecimal digits.
          break;
        }
        // Unsupported escaped char
        default:
          snprintf(
            *translator->error,
            ERR_MSG_SIZE,
            "Unknown Lispico string escape “\\%c” in argument starting at byte %zu",
            value[i],
            byte_offset
          );
          return false;
      }
    }
    // Limit decoded bytes, reserving one byte for the terminating NUL.
    if (*length >= (EXPR_TEXT_SIZE - 1u)) {
      snprintf(*translator->error, ERR_MSG_SIZE, "String literal is too long");
      return false;
    }
    (*text)[*length] = c;
    (*length)++;
  }
  (*text)[*length] = '\0';
  return true;
}

static bool translate_string_value(
  ConfettiTranslator *translator,
  const char *value,
  size_t value_length,
  size_t byte_offset,
  uint32_t *index
) {
  char text[EXPR_TEXT_SIZE] = {'\0'};
  size_t length = 0;
  if (!decode_confetti_string(
    translator,
    value,
    value_length,
    byte_offset,
    &text,
    &length
  )) return false;
  if (!new_translation_expression(translator, EXPR_STRING, byte_offset, index)) return false;
  return store_text(
    translator,
    text,
    length,
    &translation_expressions(translator)[*index].data
  );
}

// Only Confetti’s own argument boundaries are used here: no expression tokenizer.
static bool translate_bare_atom(
  ConfettiTranslator *translator,
  const char *text,
  size_t length,
  size_t byte_offset,
  const char *spelling,
  size_t spelling_length,
  uint32_t *index
) {
  String atom = { .data = text, .base = text, .length = length, .nul_terminated = true };

  // Parse a numeric literal.
  if (is_number_start(atom)) {
    Value number = {0};
    NumberParseResult parsed = parse_number_text_with_memory(
      &translator->interpreter->memory,
      atom,
      TYPE_VOID,
      &number
    );
    if (parsed != NUMBER_PARSE_OK) {
      const char *problem = "unknown numeric parsing error";
      switch (parsed) {
        case NUMBER_PARSE_INVALID: problem = "invalid numeric literal"; break;
        case NUMBER_PARSE_INVALID_EXPONENT: problem = "invalid numeric exponent"; break;
        case NUMBER_PARSE_OUT_OF_RANGE: problem = "numeric literal out of range"; break;
        case NUMBER_PARSE_TOO_LONG: problem = "numeric literal is too long"; break;
        default: break;
      }
      snprintf(*translator->error, ERR_MSG_SIZE, "%s at byte %zu", problem, byte_offset);
      return false;
    }

    ExpressionKind kind = EXPR_U32;
    uint32_t data = 0;
    switch (number.type) {
      case TYPE_U32: data = number.as.u32; break;
      case TYPE_I32:
        kind = EXPR_I32;
        memcpy(&data, &number.as.i32, sizeof(data));
        break;
      case TYPE_F32:
        kind = EXPR_F32;
        memcpy(&data, &number.as.f32, sizeof(data));
        break;
      default:
        snprintf(*translator->error, ERR_MSG_SIZE, "Unsupported numeric type");
        return false;
    }

    if (!new_translation_expression(translator, kind, byte_offset, index)) return false;
    translation_expressions(translator)[*index].data = data;
    // Confetti decodes bare argument escapes before numeric parsing. Retain
    // the original lexeme for stringify/show, not the decoded numeric atom.
    return store_syntax_text(
      translator,
      spelling != NULL ? spelling : text,
      spelling != NULL ? spelling_length : length,
      &translator->syntax->sites[*index].numeric_text
    );
  }

  // Parse textual entry.
  if (length == 0 || length >= SYMBOL_NAME_SIZE) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Invalid or too long symbol name");
    return false;
  }

  char name[SYMBOL_NAME_SIZE] = {'\0'};
  memcpy(name, text, length);
  if (!new_translation_expression(translator, EXPR_NAME, byte_offset, index)) return false;
  return store_text(
    translator,
    name,
    length,
    &translation_expressions(translator)[*index].data
  );
}

// A generated reader has no source token of its own. Point both the call
// and its name at the shorthand so failures highlight the original input.
static bool new_reader_call(
  ConfettiTranslator *translator,
  const char *function,
  size_t byte_offset,
  uint32_t *index
) {
  if (!new_translation_expression(translator, EXPR_LIST, byte_offset, index)) return false;

  uint32_t name = EXPR_NONE;
  if (!new_name(translator, function, byte_offset, &name)) return false;
  translation_expressions(translator)[*index].first_child = name;
  return true;
}

// Only a bare value can stand for `(last-val)`. Assignment and indexed
// targets go through `translate_bare_atom` directly to preserve their names.
static bool translate_bare_value(
  ConfettiTranslator *translator,
  const char *text,
  size_t length,
  size_t byte_offset,
  const char *spelling,
  size_t spelling_length,
  uint32_t *index
) {
  // An index such as the “_” in “items[_]” ends at the closing bracket.
  // Check its exact length because the slice need not be NUL-terminated.
  if (length == 1 && text[0] == '_')
    return new_reader_call(translator, "last-val", byte_offset, index);

  return translate_bare_atom(
    translator,
    text,
    length,
    byte_offset,
    spelling,
    spelling_length,
    index
  );
}

// The square brackets and `$` are ordinary Confetti argument characters.
// Recognize only a single, unquoted NAME[INDEX] or $NAME[INDEX] argument.
// Empty [] means its index comes from an adjacent native Confetti block.
typedef struct {
  const char *name;
  size_t name_length;
  const char *index_text;
  size_t index_length;
  bool is_string;
  bool block_index;
  size_t byte_offset;
  size_t index_byte_offset;
} IndexedArgument;

static bool parse_indexed_argument(
  const ConfettiTranslator *translator,
  const conf_argument *argument,
  IndexedArgument *result
) {
  if (
    (argument == NULL || argument->value == NULL || argument->is_expression) ||
    argument->lexeme_offset >= translator->source_length ||
    // Quoted strings/arguments indicating this is a regular string literal
    translator->source[argument->lexeme_offset] == '"'
  ) return false;

  const char *text = argument->value;
  size_t length = strlen(text);
  if (length < 3 || text[length - 1] != ']') return false;

  const char *opening = strchr(text, '[');
  if (
    (opening == NULL || strchr(opening + 1, '[') != NULL) ||
    strchr(opening, ']') != text + length - 1
  ) return false;

  bool is_string = text[0] == '$';
  const char *name = text + (is_string ? 1 : 0);
  size_t name_length = (size_t)(opening - name);
  if (name_length == 0 || name_length >= SYMBOL_NAME_SIZE) return false;

  *result = (IndexedArgument) {
    .name = name,
    .name_length = name_length,
    .index_text = opening + 1,
    .index_length = (size_t)(text + length - 1 - (opening + 1)),
    .is_string = is_string,
    .block_index = opening[1] == ']',
    .byte_offset = argument->lexeme_offset,
    .index_byte_offset = argument->lexeme_offset + (size_t)(opening + 1 - text),
  };

  return true;
}

static bool translate_indexed_operation(
  ConfettiTranslator *translator,
  const IndexedArgument *target,
  const conf_directive *index_block,
  const conf_directive *assignment,
  long assignment_value_start,
  uint32_t *index
);

static bool translate_argument_impl(
  ConfettiTranslator *translator,
  const conf_argument *argument,
  uint32_t *index
) {
  if (argument == NULL || argument->value == NULL || argument->is_expression) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Invalid Confetti argument");
    return false;
  }
  if (argument->lexeme_offset >= translator->source_length) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Invalid Confetti argument offset");
    return false;
  }

  const char *text = argument->value;
  size_t length = strlen(text);

  // Detect a quoted string (which translates to Lispico string type).
  // Confetti by itself does not provide this information, so inspecting
  // original source `lexeme_offset` value to see the quotation mark.
  if (translator->source[argument->lexeme_offset] == '"') {
    return translate_string_value(translator, text, length, argument->lexeme_offset, index);
  } else {
    IndexedArgument indexed = {0};
    if (parse_indexed_argument(translator, argument, &indexed)) {
      return translate_indexed_operation(translator, &indexed, NULL, NULL, 0, index);
    } else {
      return translate_bare_value(
        translator,
        text,
        length,
        argument->lexeme_offset,
        translator->source + argument->lexeme_offset,
        argument->lexeme_length,
        index
      );
    }
  }
}

// Record the innermost argument's original position for translation errors.
// The surrounding directive wrapper handles errors outside argument parsing.
static bool translate_argument(
  ConfettiTranslator *translator,
  const conf_argument *argument,
  uint32_t *index
) {
  if (translate_argument_impl(translator, argument, index)) return true;
  if (argument != NULL) confetti_record_failure(translator, argument->lexeme_offset);
  return false;
}

// Check whether a Confetti argument is an unquoted literal matching `name`.
// Inspect the original source to distinguish bare arguments from quoted strings,
// since Confetti removes quotes when producing argument values.
// Expression arguments are excluded, even if their contents match `name`.
static bool is_bare_argument(
  const ConfettiTranslator *translator,
  const conf_argument *argument,
  const char *name
) {
  return (
    (argument != NULL && argument->value != NULL && !argument->is_expression) &&
    argument->lexeme_offset < translator->source_length &&
    translator->source[argument->lexeme_offset] != '"' &&
    strcmp(argument->value, name) == 0
  );
}

// Only bare markers introduce runtime blocks. A quoted “series” or “do”
// remains a regular argument, and `seq` keeps its parse-time splicing rules.
static bool is_runtime_sequence(
  const ConfettiTranslator *translator,
  const conf_argument *argument
) {
  return (
    is_bare_argument(translator, argument, "do") ||
    is_bare_argument(translator, argument, "series")
  );
}

static void append_child(
  ConfettiTranslator *translator,
  uint32_t parent_index,
  uint32_t *previous_child,
  uint32_t child_index
) {
  if (*previous_child == EXPR_NONE)
    translation_expressions(translator)[parent_index].first_child = child_index;
  else
    translation_expressions(translator)[*previous_child].next = child_index;
  *previous_child = child_index;
}

// Detect an operator argument
static bool is_operator(const char *name) {
  return (
    strcmp(name, "+") == 0 ||
    strcmp(name, "-") == 0 ||
    strcmp(name, "*") == 0 ||
    strcmp(name, "/") == 0 ||
    strcmp(name, "%") == 0 ||
    strcmp(name, "**") == 0 ||
    strcmp(name, "<") == 0 ||
    strcmp(name, "<=") == 0 ||
    strcmp(name, ">") == 0 ||
    strcmp(name, ">=") == 0 ||
    strcmp(name, "==") == 0 ||
    strcmp(name, "!=") == 0 ||
    strcmp(name, "&&") == 0 ||
    strcmp(name, "||") == 0 ||
    strcmp(name, "&") == 0 ||
    strcmp(name, "|") == 0 ||
    strcmp(name, "^") == 0 ||
    strcmp(name, "<<") == 0 ||
    strcmp(name, ">>") == 0
  );
}

// Complement is a unary prefix operator, not an infix continuation.
static bool is_prefix_operator(const char *name) {
  return is_operator(name) || strcmp(name, "~") == 0;
}

// Detect operators that allow repeated infix use. Binary operators are
// nested left-to-right, whereas variadic operators share one call.
static bool is_chainable_operator(const char *name) {
  return (
    strcmp(name, "+") == 0 ||
    strcmp(name, "-") == 0 ||
    strcmp(name, "*") == 0 ||
    strcmp(name, "/") == 0 ||
    strcmp(name, "%") == 0 ||
    strcmp(name, "**") == 0 ||
    strcmp(name, "&&") == 0 ||
    strcmp(name, "||") == 0 ||
    strcmp(name, "&") == 0 ||
    strcmp(name, "|") == 0 ||
    strcmp(name, "^") == 0 ||
    strcmp(name, "<<") == 0 ||
    strcmp(name, ">>") == 0
  );
}

// These operators require two operands per call, even when chained.
static bool is_binary_chained_operator(const char *name) {
  return (
    strcmp(name, "%") == 0 ||
    strcmp(name, "**") == 0 ||
    strcmp(name, "<<") == 0 ||
    strcmp(name, ">>") == 0
  );
}

// Translate Confetti operator spellings into Lispico function names.
// Keep the original spelling when checking homogeneous infix chains.
static const char *lispico_operator_name(const char *name) {
  if (strcmp(name, "%") == 0) return "mod";
  if (strcmp(name, "**") == 0) return "pow";
  if (strcmp(name, "&&") == 0) return "and";
  if (strcmp(name, "||") == 0) return "or";
  if (strcmp(name, "&") == 0) return "bit-and";
  if (strcmp(name, "|") == 0) return "bit-or";
  if (strcmp(name, "^") == 0) return "bit-xor";
  if (strcmp(name, "~") == 0) return "bit-not";
  if (strcmp(name, "<<") == 0) return "bit-shl";
  if (strcmp(name, ">>") == 0) return "bit-shr";
  return name;
}

// An infix expression is one operator repeated between operands, never mixed
// operators or implicit precedence. Confetti already separates each argument.
typedef struct {
  ConfettiTranslator *translator;
  const char *operator_name;
  uint32_t expression;
  uint32_t previous_child;
  size_t operands;
  size_t source_offset;
} InfixCall;

static bool start_infix_call(
  InfixCall *call,
  ConfettiTranslator *translator,
  const char *operator_name,
  size_t byte_offset
) {
  call->translator = translator;
  call->operator_name = operator_name;
  call->previous_child = EXPR_NONE;
  call->operands = 0;
  call->source_offset = byte_offset;

  // Allocate the call before its operands. Lispico starts evaluating at
  // expression index 0, so the first top-level expression must own that slot.
  if (!new_translation_expression(
    translator,
    EXPR_LIST,
    byte_offset,
    &call->expression
  )) return false;

  uint32_t name = EXPR_NONE;
  if (!new_name(translator, lispico_operator_name(operator_name), byte_offset, &name)) return false;
  append_child(translator, call->expression, &call->previous_child, name);
  return true;
}

static bool append_infix_operand(InfixCall *call, uint32_t operand) {
  ConfettiTranslator *translator = call->translator;
  if (call->operands >= 2 && !is_chainable_operator(call->operator_name)) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Operator “%s” cannot be chained; use nested { … } groups",
      call->operator_name
    );
    return false;
  }

  // `%` and `**` are binary and left-associative: each new operand wraps
  // the previous call, e.g. `(pow (pow a b) c)`. Other chainable operators
  // wrap only when they reach Lispico’s argument capacity.
  // Reuse the original index: evaluation begins at expression index 0.
  if (
    (is_binary_chained_operator(call->operator_name) && call->operands == 2) ||
    call->operands == EVAL_ARG_CAPACITY
  ) {
    uint32_t inner_index = EXPR_NONE;
    if (!new_translation_expression(
      translator,
      EXPR_LIST,
      call->source_offset,
      &inner_index
    )) return false;

    Expression *expressions = translation_expressions(translator);
    translator->syntax->sites[inner_index] = translator->syntax->sites[call->expression];
    expressions[inner_index] = expressions[call->expression];
    expressions[inner_index].next = EXPR_NONE;
    expressions[call->expression] = (Expression) {
      .kind = EXPR_LIST,
      .first_child = EXPR_NONE,
      .next = EXPR_NONE,
    };
    if (is_binary_chained_operator(call->operator_name))
      record_source_location(translator, call->expression, call->source_offset);

    call->previous_child = EXPR_NONE;
    uint32_t operator_index = EXPR_NONE;
    if (
      !new_name(
        translator,
        lispico_operator_name(call->operator_name),
        call->source_offset,
        &operator_index
      )
    ) return false;
    append_child(translator, call->expression, &call->previous_child, operator_index);
    append_child(translator, call->expression, &call->previous_child, inner_index);
    call->operands = 1;
  }

  append_child(translator, call->expression, &call->previous_child, operand);
  call->operands++;
  return true;
}

static bool check_infix_operator(
  ConfettiTranslator *translator,
  const conf_argument *argument,
  const char *expected
) {
  if (!is_bare_argument(translator, argument, expected)) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Mixed or unsupported infix operators; use nested { … } groups"
    );
    return false;
  }
  return true;
}

// Confetti does not expose a distinct flag for an empty block. Detect the
// opening brace after the directive’s final argument, ignoring whitespace and
// Confetti comments, so `do {}` works without adding a custom parser.
static bool has_directive_block(
  const ConfettiTranslator *translator,
  const conf_directive *directive
) {
  if (conf_get_directive_count(directive) != 0) return true;

  long count = conf_get_argument_count(directive);
  if (count <= 0) return false;
  const conf_argument *last = conf_get_argument(directive, count - 1);
  if (
    last == NULL ||
    last->lexeme_offset > translator->source_length ||
    last->lexeme_length > translator->source_length - last->lexeme_offset
  ) return false;

  size_t pos = last->lexeme_offset + last->lexeme_length;
  while (pos < translator->source_length) {
    char c = translator->source[pos];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
      pos++;
      continue;
    }
    if (c == '#') {
      while (pos < translator->source_length && translator->source[pos] != '\n') pos++;
      continue;
    }
    return c == '{';
  }
  return false;
}

// `operator { + }` quotes the operator as a name atom, not a call or string.
// A single native directive with a single bare operator token is required.
static bool translate_operator_reference(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long first,
  long end,
  bool include_block,
  uint32_t *index
) {
  if (end - first == 1 && include_block && conf_get_directive_count(directive) == 1) {
    const conf_directive *child = conf_get_directive(directive, 0);
    const conf_argument *name = conf_get_argument(child, 0);

    if (
      conf_get_argument_count(child) == 1 &&
      !has_directive_block(translator, child) &&
      name != NULL &&
      name->value != NULL &&
      is_bare_argument(translator, name, name->value) &&
      is_prefix_operator(name->value)
    )
      return new_name(
        translator,
        lispico_operator_name(name->value),
        argument_offset(name),
        index
      );
  }
  snprintf(
    *translator->error,
    ERR_MSG_SIZE,
    "`operator` expects a block containing exactly one bare operator"
  );
  return false;
}

static bool translate_directive(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
);

static bool translate_single_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
);

// Some expressions, notably `if` with an adjacent `then` or `else`, span
// multiple sibling Confetti directives. Advance `position` past all of them.
static bool translate_sequence_item(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  ConfettiExpressions *result
);

// Append all native subdirectives as operands of an infix call. Each
// subdirective is one logical argument, except an `id` continuation or
// conditional chain, which may consume several neighboring directives.
static bool append_infix_block_operands(
  InfixCall *call,
  const conf_directive *directive
) {
  ConfettiTranslator *translator = call->translator;
  long count = conf_get_directive_count(directive);
  if (count == 0) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Infix operator is missing an operand");
    return false;
  }

  for (long position = 0; position < count;) {
    ConfettiExpressions operands = { .first = EXPR_NONE, .last = EXPR_NONE };
    if (!translate_sequence_item(translator, directive, &position, &operands)) return false;
    for (uint32_t operand = operands.first; operand != EXPR_NONE;) {
      uint32_t next = translation_expressions(translator)[operand].next;
      if (!append_infix_operand(call, operand)) return false;
      operand = next;
    }
  }
  return true;
}

static bool translate_sequence_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
);

// Normalize a call regardless of whether it is a complete directive, an
// infix operand, or an assignment value. Parse-time calls are not special here.
static bool translate_seq_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
);

static bool translate_call_span(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long first,
  long end,
  bool include_block,
  const char *invalid_name,
  uint32_t *index
) {
  const conf_argument *head = conf_get_argument(directive, first);
  if (is_bare_argument(translator, head, "operator"))
    return translate_operator_reference(translator, directive, first, end, include_block, index);

  if (
    !new_translation_expression(
      translator,
      EXPR_LIST,
      argument_offset(conf_get_argument(directive, first)),
      index
    )
  ) return false;
  uint32_t previous_child = EXPR_NONE;
  bool explicit_sequence = (
    include_block &&
    (end - first) > 1 &&
    is_runtime_sequence(translator, conf_get_argument(directive, end - 1))
  );
  // A definition owns the sequence wrapper; do not flatten its block into
  // additional initializer arguments, even if the sequence is empty.
  bool definition_seq = (
    include_block &&
    (end - first) == 3 &&
    (
      is_bare_argument(translator, head, "define") ||
      is_bare_argument(translator, head, "local-define") ||
      is_bare_argument(translator, head, "define-reduced") ||
      is_bare_argument(translator, head, "local-define-reduced")
    ) &&
    is_bare_argument(translator, conf_get_argument(directive, end - 1), "seq")
  );
  // Exclude the block marker from the ordinary arguments.
  long argument_end = end;
  if (explicit_sequence || definition_seq) argument_end--;
  for (long i = first; i < argument_end; ++i) {
    uint32_t argument = EXPR_NONE;
    const conf_argument *item = conf_get_argument(directive, i);
    if (
      i == first &&
      item != NULL &&
      item->value != NULL &&
      is_prefix_operator(item->value) &&
      is_bare_argument(translator, item, item->value)
    ) {
      if (!new_name(
        translator,
        lispico_operator_name(item->value),
        argument_offset(item),
        &argument
      )) return false;
    } else if (!translate_argument(translator, item, &argument)) return false;
    append_child(translator, *index, &previous_child, argument);
  }

  if (definition_seq) {
    uint32_t argument = EXPR_NONE;
    if (!translate_seq_block(translator, directive, &argument)) return false;
    append_child(translator, *index, &previous_child, argument);
  } else if (explicit_sequence) {
    uint32_t argument = EXPR_NONE;
    if (!translate_sequence_block(translator, directive, &argument)) return false;
    append_child(translator, *index, &previous_child, argument);
  } else if (include_block) {
    long block_count = conf_get_directive_count(directive);
    for (long position = 0; position < block_count;) {
      ConfettiExpressions arguments = { .first = EXPR_NONE, .last = EXPR_NONE };
      if (!translate_sequence_item(translator, directive, &position, &arguments))
        return false;
      append_confetti_children(translator, *index, &previous_child, arguments);
    }
  }

  uint32_t name = translation_expressions(translator)[*index].first_child;
  if (translation_expressions(translator)[name].kind != EXPR_NAME) {
    snprintf(*translator->error, ERR_MSG_SIZE, "%s", invalid_name);
    return false;
  }
  return true;
}

// An operand containing several native arguments or an argument block is a
// function call. A single argument without a block remains an atom, so
// `x == foo` references `foo`, while `x == foo 42` evaluates `(foo 42)`.
// Operators delimit adjacent operands.
static bool translate_infix_argument_span(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long first,
  long end,
  bool include_block,
  uint32_t *index
) {
  if (end - first == 1 && !include_block)
    return translate_argument(translator, conf_get_argument(directive, first), index);
  return translate_call_span(
    translator,
    directive,
    first,
    end,
    include_block,
    "Expected a function name at operand start",
    index
  );
}

// Construct a literal string for a bare formal parameter in an args declaration.
// This must not go through Lispico’s quoted-string escape decoder.
static bool new_symbol_string(
  ConfettiTranslator *translator,
  const char *name,
  size_t length,
  size_t byte_offset,
  uint32_t *index
) {
  if (length == 0 || length >= SYMBOL_NAME_SIZE) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Invalid indexed or assignment symbol name");
    return false;
  }
  if (!new_translation_expression(translator, EXPR_STRING, byte_offset, index)) return false;
  return store_text(
    translator,
    name,
    length,
    &translation_expressions(translator)[*index].data
  );
}

// Preserve the bare target until macro substitution has finished. The child
// uses ordinary atom translation (so a numeric token is not a symbol name).
// E.g. `target[i]` becomes (arr-get QUOTED_NAME(target) i) in scratch syntax;
// only the final emitted expression uses the literal string "target".
static bool new_quoted_target(
  ConfettiTranslator *translator,
  const char *name,
  size_t length,
  size_t byte_offset,
  uint32_t *index
) {
  uint32_t child = EXPR_NONE;
  if (!translate_bare_atom(translator, name, length, byte_offset, NULL, 0, &child)) return false;
  if (translation_expressions(translator)[child].kind != EXPR_NAME) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Assignment or indexed target expects a bare symbol name"
    );
    return false;
  }
  if (!new_translation_expression(
    translator,
    MACRO_NODE_QUOTED_NAME,
    byte_offset,
    index
  )) return false;
  translation_expressions(translator)[*index].first_child = child;
  return true;
}

// Compound assignments use the same Lispico functions as ordinary operators.
// A plain `=` has no arithmetic operation and is handled separately.
static const char* compound_assignment_function(const char *operator_name) {
  if (operator_name == NULL) return NULL;
  if (strcmp(operator_name, "+=") == 0) return "+";
  if (strcmp(operator_name, "-=") == 0) return "-";
  if (strcmp(operator_name, "*=") == 0) return "*";
  if (strcmp(operator_name, "/=") == 0) return "/";
  if (strcmp(operator_name, "%=") == 0) return "mod";
  if (strcmp(operator_name, "**=") == 0) return "pow";
  if (strcmp(operator_name, "&&=") == 0) return "and";
  if (strcmp(operator_name, "||=") == 0) return "or";
  if (strcmp(operator_name, "&=") == 0) return "bit-and";
  if (strcmp(operator_name, "|=") == 0) return "bit-or";
  if (strcmp(operator_name, "^=") == 0) return "bit-xor";
  if (strcmp(operator_name, "<<=") == 0) return "bit-shl";
  if (strcmp(operator_name, ">>=") == 0) return "bit-shr";
  return NULL;
}

// Parse the scope prefix and reduction suffix independently of the shared
// runtime operator mapping. A plain assignment has no compound function.
typedef struct {
  const char *definition;
  const char *function;
} ParseTimeAssignment;

static bool parse_time_assignment_operator(
  const ConfettiTranslator *translator,
  const conf_argument *argument,
  ParseTimeAssignment *result
) {
  if (
    argument == NULL ||
    argument->value == NULL ||
    !is_bare_argument(translator, argument, argument->value)
  ) return false;

  const char *text = argument->value;
  if (text[0] != ':' && text[0] != '@') return false;
  size_t length = strlen(text);
  if (length < 2) return false;
  bool reduced = text[length - 1] == '!';
  // Exclude the scope prefix and, if present, the reduction suffix.
  size_t operator_length = (length - 1) - (reduced ? 1 : 0);
  char operator_name[4] = {0}; // Longest base operator: three bytes plus NUL.
  if (operator_length == 0 || operator_length >= sizeof(operator_name)) return false;
  memcpy(operator_name, text + 1, operator_length);
  const char *function = compound_assignment_function(operator_name);
  if (function == NULL && strcmp(operator_name, "=") != 0) return false;

  *result = (ParseTimeAssignment) {
    .definition =
      (text[0] == ':')
        ? (reduced ? "define-reduced" : "define")
        : (reduced ? "local-define-reduced" : "local-define"),
    .function = function,
  };
  return true;
}

static bool is_assignment_operator(
  const ConfettiTranslator *translator,
  const conf_argument *argument
) {
  if (is_bare_argument(translator, argument, "=")) return true;
  if (argument == NULL || argument->value == NULL) return false;
  if (!is_bare_argument(translator, argument, argument->value)) return false;
  return compound_assignment_function(argument->value) != NULL;
}

// Interpret the right-hand side as one expression. A bare atom is a value,
// several inline arguments form a function call, and a native block supplies
// one full expression. This also handles `= str-char "A"` and `= {x + 1}`.
static bool translate_assignment_rhs(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long first,
  uint32_t *index
) {
  long count = conf_get_argument_count(directive);
  bool has_block = has_directive_block(translator, directive);
  if (first == count && has_block)
    return translate_single_block(translator, directive, index);
  if (first >= count) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Assignment is missing a value");
    return false;
  }
  return translate_infix_argument_span(translator, directive, first, count, has_block, index);
}

// A compound assignment computes an updated value from the old value and
// one right-hand expression, then lets the surrounding (set/arr-set/str-set)
// store it. The original source operators themselves never reach Lispico.
static bool translate_compound_assignment_value(
  ConfettiTranslator *translator,
  const conf_directive *assignment,
  long value_start,
  const char *function,
  size_t operator_offset,
  uint32_t previous_value,
  uint32_t *index
) {
  if (!new_translation_expression(
    translator,
    EXPR_LIST,
    operator_offset,
    index
  )) return false;
  uint32_t previous = EXPR_NONE;
  uint32_t child = EXPR_NONE;
  if (!new_name(translator, function, operator_offset, &child)) return false;
  append_child(translator, *index, &previous, child);
  append_child(translator, *index, &previous, previous_value);
  if (!translate_assignment_rhs(translator, assignment, value_start, &child)) return false;
  append_child(translator, *index, &previous, child);
  return true;
}

// A computed index may use `do` or `series` for several steps.
// A plain `foo[] { … }` still requires exactly one expression.
static bool has_index_sequence_block(
  const ConfettiTranslator *translator,
  const conf_directive *directive
) {
  return (
    conf_get_argument_count(directive) == 2 &&
    is_runtime_sequence(translator, conf_get_argument(directive, 1)) &&
    has_directive_block(translator, directive)
  );
}

// Translate the index as a single expression. A computed index comes from
// the native block, while a bracket index is a bare number or name.
static bool translate_index_value(
  ConfettiTranslator *translator,
  const IndexedArgument *target,
  const conf_directive *index_block,
  uint32_t *index
) {
  if (index_block != NULL) {
    if (has_index_sequence_block(translator, index_block))
      return translate_sequence_block(translator, index_block, index);
    return translate_single_block(translator, index_block, index);
  }

  return translate_bare_value(
    translator,
    target->index_text,
    target->index_length,
    target->index_byte_offset,
    NULL,
    0,
    index
  );
}

// Translate indexed reads and writes. A compound write first binds its index
// via `(with-context INDEX EXPR)`, then the setter and getter both use
// `(get-context)`. This evaluates even a side-effecting index exactly once,
// without an implicit `(do)` or an extra symbol-table entry.
static bool translate_indexed_operation_impl(
  ConfettiTranslator *translator,
  const IndexedArgument *target,
  const conf_directive *index_block,
  const conf_directive *assignment,
  long assignment_value_start,
  bool use_context,
  uint32_t *index
) {
  if (target->block_index != (index_block != NULL)) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      target->block_index
        ? "Indexed access requires a { … } index block"
        : "Indexed access already has an index inside brackets"
    );
    return false;
  }

  const conf_argument *operator_argument =
    assignment != NULL
      ? conf_get_argument(assignment, assignment_value_start - 1)
      : NULL;
  const char *function =
    operator_argument != NULL
      ? compound_assignment_function(operator_argument->value)
      : NULL;

  if (function != NULL && !use_context) {
    // Bind INDEX before evaluating the indexed setter. The generated setter
    // is still one expression, even inside a single-expression Confetti block.
    if (!new_translation_expression(
      translator,
      EXPR_LIST,
      target->byte_offset,
      index
    )) return false;
    uint32_t previous = EXPR_NONE;
    uint32_t child = EXPR_NONE;
    if (!new_name(translator, "with-context", target->byte_offset, &child)) return false;
    append_child(translator, *index, &previous, child);
    if (!translate_index_value(translator, target, index_block, &child)) return false;
    append_child(translator, *index, &previous, child);
    if (!translate_indexed_operation_impl(
      translator,
      target,
      index_block,
      assignment,
      assignment_value_start,
      true,
      &child
    )) return false;
    append_child(translator, *index, &previous, child);
    return true;
  }

  if (!new_translation_expression(translator, EXPR_LIST, target->byte_offset, index)) return false;
  uint32_t previous = EXPR_NONE;
  uint32_t child = EXPR_NONE;
  const char *fn_name =
    assignment != NULL
      ? (target->is_string ? "str-set" : "arr-set")
      : (target->is_string ? "str-get" : "arr-get");
  if (!new_name(translator, fn_name, target->byte_offset, &child)) return false;
  append_child(translator, *index, &previous, child);

  if (!new_quoted_target(
    translator,
    target->name,
    target->name_length,
    target->byte_offset,
    &child
  )) return false;
  append_child(translator, *index, &previous, child);

  if (use_context) {
    // A compound assignment reads the index saved by its `(with-context)`.
    if (!new_reader_call(translator, "get-context", target->index_byte_offset, &child))
      return false;
  } else {
    if (!translate_index_value(translator, target, index_block, &child)) return false;
  }
  append_child(translator, *index, &previous, child);

  if (assignment != NULL) {
    if (function != NULL) {
      uint32_t old_value = EXPR_NONE;
      if (!translate_indexed_operation_impl(
        translator,
        target,
        index_block,
        NULL,
        0,
        true,
        &old_value
      )) return false;
      if (!translate_compound_assignment_value(
        translator,
        assignment,
        assignment_value_start,
        function,
        argument_offset(operator_argument),
        old_value,
        &child
      )) return false;
    } else {
      if (!translate_assignment_rhs(
        translator,
        assignment,
        assignment_value_start,
        &child
      )) return false;
    }
    append_child(translator, *index, &previous, child);
  }
  return true;
}

// Lower `foo[n]`, `$foo[n]`, `foo[] {EXPR}`, `foo[] do { … }`, or their
// assignment forms to arr-get/arr-set or str-get/str-set with a
// macro-substitutable target name.
static bool translate_indexed_operation(
  ConfettiTranslator *translator,
  const IndexedArgument *target,
  const conf_directive *index_block,
  const conf_directive *assignment,
  long assignment_value_start,
  uint32_t *index
) {
  return translate_indexed_operation_impl(
    translator,
    target,
    index_block,
    assignment,
    assignment_value_start,
    false,
    index
  );
}

// Lower `NAME = VALUE`. An indexed left-hand side uses the operation above.
// The left-hand name becomes data after macro substitution, not a reference
// to the variable’s current value.
static bool translate_scalar_assignment(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  const conf_argument *name = conf_get_argument(directive, 0);
  if (
    (name == NULL || name->value == NULL || name->is_expression) ||
    name->lexeme_offset >= translator->source_length ||
    translator->source[name->lexeme_offset] == '"'
  ) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Assignment expects a bare symbol name");
    return false;
  }

  if (!new_translation_expression(translator, EXPR_LIST, name->lexeme_offset, index)) return false;
  uint32_t previous = EXPR_NONE;
  uint32_t child = EXPR_NONE;
  if (!new_name(translator, "set", name->lexeme_offset, &child)) return false;
  append_child(translator, *index, &previous, child);

  if (
    !new_quoted_target(
      translator,
      name->value,
      strlen(name->value),
      name->lexeme_offset,
      &child
    )
  ) return false;
  append_child(translator, *index, &previous, child);

  const conf_argument *operator_argument = conf_get_argument(directive, 1);
  const char *function = compound_assignment_function(operator_argument->value);
  if (function != NULL) {
    uint32_t old_value = EXPR_NONE;
    if (!new_name(translator, name->value, name->lexeme_offset, &old_value)) return false;
    if (!translate_compound_assignment_value(
      translator,
      directive,
      2,
      function,
      argument_offset(operator_argument),
      old_value,
      &child
    )) return false;
  } else {
    if (!translate_assignment_rhs(translator, directive, 2, &child)) return false;
  }
  append_child(translator, *index, &previous, child);
  return true;
}

// Unlike runtime targets, a parse-time assignment always stores into the
// literal key. Its compound initializer reads the visible binding via expand,
// before the definition replaces the previous value.
static bool translate_parse_time_assignment(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  const ParseTimeAssignment *assignment,
  uint32_t *index
) {
  const conf_argument *name = conf_get_argument(directive, 0);
  IndexedArgument indexed = {0};
  if (
    parse_indexed_argument(translator, name, &indexed) ||
    name == NULL ||
    name->value == NULL ||
    !is_bare_argument(translator, name, name->value)
  ) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Parse-time assignment expects a bare name");
    return false;
  }
  size_t length = strlen(name->value);
  String atom = {
    .data = name->value,
    .base = name->value,
    .length = length,
    .nul_terminated = true,
  };
  if (is_number_start(atom)) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Parse-time assignment expects a bare name");
    return false;
  }

  size_t offset = name->lexeme_offset;
  if (!new_translation_expression(translator, EXPR_LIST, offset, index)) return false;
  uint32_t previous = EXPR_NONE;
  uint32_t child = EXPR_NONE;
  if (!new_name(translator, assignment->definition, offset, &child)) return false;
  append_child(translator, *index, &previous, child);
  if (!new_symbol_string(translator, name->value, length, offset, &child)) return false;
  append_child(translator, *index, &previous, child);

  if (assignment->function != NULL) {
    // Construct (expand NAME) as the left operand, retaining NAME as syntax
    // rather than quoting it or substituting the current macro argument.
    uint32_t old_value = EXPR_NONE;
    if (!new_translation_expression(translator, EXPR_LIST, offset, &old_value)) return false;
    uint32_t old_previous = EXPR_NONE;
    if (!new_name(translator, "expand", offset, &child)) return false;
    append_child(translator, old_value, &old_previous, child);
    if (!new_name(translator, name->value, offset, &child)) return false;
    append_child(translator, old_value, &old_previous, child);
    if (!translate_compound_assignment_value(
      translator,
      directive,
      2,
      assignment->function,
      argument_offset(conf_get_argument(directive, 1)),
      old_value,
      &child
    )) return false;
  } else {
    if (!translate_assignment_rhs(translator, directive, 2, &child)) return false;
  }
  append_child(translator, *index, &previous, child);
  return true;
}

// An operator continuation follows a completed expression as another
// Confetti subdirective. For example, `sin {pi / 2.0} - 1.0` is two
// native AST nodes, as is `id {gc} == 0`.
static bool append_operator_continuation(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  InfixCall *call,
  long first_argument
) {
  long argument_count = conf_get_argument_count(directive);
  bool has_block = has_directive_block(translator, directive);
  if (argument_count - first_argument + (has_block ? 1 : 0) < 2) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Operator continuation needs an operand");
    return false;
  }

  for (long i = first_argument; i < argument_count;) {
    const conf_argument *operator_arg = conf_get_argument(directive, i);
    if (!check_infix_operator(translator, operator_arg, call->operator_name)) return false;
    if (is_binary_chained_operator(call->operator_name))
      call->source_offset = argument_offset(operator_arg);
    ++i;

    // An explicit `id` before an operand is optional. This is useful for
    // continuations such as `id {gc} == id 0`, where Confetti puts the
    // operator and its right-hand operand in one native directive.
    bool explicit_id =
      i < argument_count &&
      is_bare_argument(translator, conf_get_argument(directive, i), "id") &&
      (i + 1 < argument_count || has_block);
    if (explicit_id) ++i;

    uint32_t operand = EXPR_NONE;
    if (i < argument_count) {
      long end = i + 1;
      if (!explicit_id) {
        const conf_argument *first = conf_get_argument(directive, i);
        if (
          first != NULL &&
          first->value != NULL &&
          is_operator(first->value) &&
          is_bare_argument(translator, first, first->value)
        ) {
          snprintf(*translator->error, ERR_MSG_SIZE, "Infix operator is missing an operand");
          return false;
        }

        // Stop at the next bare operator. Quoted operator spellings remain
        // ordinary function arguments, as represented by Confetti’s AST.
        while (end < argument_count) {
          const conf_argument *next = conf_get_argument(directive, end);
          if (
            next != NULL &&
            next->value != NULL &&
            is_operator(next->value) &&
            is_bare_argument(translator, next, next->value)
          ) break;
          ++end;
        }
      }
      // A trailing block belongs to the final right-hand call and expands
      // its native subdirectives into that call’s arguments. Never discard it.
      bool include_block = end == argument_count && has_block;
      if (include_block && explicit_id) {
        snprintf(
          *translator->error,
          ERR_MSG_SIZE,
          "`id` expects one argument or one expression block"
        );
        return false;
      }
      if (
        !translate_infix_argument_span(translator, directive, i, end, include_block, &operand)
      ) return false;
      i = end;
    } else if (has_block) {
      // The final block may contribute multiple operands to a chainable
      // operator. An explicit `id` requires exactly one expression.
      if (explicit_id) {
        if (!translate_single_block(translator, directive, &operand)) return false;
      } else {
        return append_infix_block_operands(call, directive);
      }
    } else {
      snprintf(*translator->error, ERR_MSG_SIZE, "Operator continuation is missing an operand");
      return false;
    }
    if (!append_infix_operand(call, operand)) return false;
  }
  return true;
}

// A right-hand named call may supply its arguments either inline or through
// a trailing block. In both cases the operator directive is a continuation,
// even when its native argument count is odd (for example `== arr 1 2 3`).
// Distinguish function names from numbers, quoted strings, and operators.
static bool has_named_call_operand(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  bool with_block
) {
  if (
    directive == NULL ||
    has_directive_block(translator, directive) != with_block ||
    conf_get_argument_count(directive) < (with_block ? 2 : 3)
  ) return false;

  const conf_argument *argument = conf_get_argument(directive, 1);
  if (
    argument == NULL ||
    argument->value == NULL ||
    argument->is_expression ||
    argument->lexeme_offset >= translator->source_length ||
    translator->source[argument->lexeme_offset] == '"' ||
    is_prefix_operator(argument->value)
  ) return false;

  String atom = {
    .data = argument->value,
    .base = argument->value,
    .length = strlen(argument->value),
    .nul_terminated = true,
  };
  return !is_number_start(atom);
}

// `+ {str-size {id "Hello"}}` also continues a preceding block call when
// the operator’s block contains exactly one native expression. Multiple
// subdirectives retain the ordinary prefix-call meaning of `+ {id 1; id 2}`.
static bool has_single_block_operand(
  ConfettiTranslator *translator,
  const conf_directive *directive
) {
  return (
    directive != NULL &&
    conf_get_argument_count(directive) == 1 &&
    has_directive_block(translator, directive) &&
    conf_get_directive_count(directive) == 1
  );
}

// A directive beginning with an operator can continue a preceding expression
// when it has operator/operand pairs. An operator without any operand is also
// treated as an incomplete continuation for a useful error. A prefix call
// such as `+ 1 2` remains a separate expression.
static bool begins_operator_continuation(
  ConfettiTranslator *translator,
  const conf_directive *directive
) {
  const conf_argument *first = conf_get_argument(directive, 0);
  if (
    first == NULL ||
    first->value == NULL ||
    !is_operator(first->value) ||
    !is_bare_argument(translator, first, first->value)
  ) return false;

  long count = conf_get_argument_count(directive);
  bool named_call_operand =
    has_named_call_operand(translator, directive, false) ||
    has_named_call_operand(translator, directive, true);
  if (has_directive_block(translator, directive)) count++;
  return (
    count == 1 ||
    (count >= 2 && count % 2 == 0) ||
    (count >= 3 && is_bare_argument(translator, conf_get_argument(directive, 1), "id")) ||
    named_call_operand
  );
}

// A block call followed by `- 1.0` or `+ 1 + 2` can supply the left
// operand of an infix expression. Distinguish those operator/operand pairs
// from a standalone prefix call such as `+ 1 2 3` using Confetti’s arguments.
static bool has_inline_operator_pairs(
  ConfettiTranslator *translator,
  const conf_directive *directive
) {
  if (directive == NULL || has_directive_block(translator, directive)) return false;
  long count = conf_get_argument_count(directive);
  if (count < 2 || count % 2 != 0) return false;

  for (long i = 2; i < count; i += 2) {
    const conf_argument *argument = conf_get_argument(directive, i);
    if (
      argument == NULL ||
      argument->value == NULL ||
      !is_operator(argument->value) ||
      !is_bare_argument(translator, argument, argument->value)
    ) return false;
  }
  return true;
}

// A plain call with inline arguments can also supply the left operand of a
// continuation, e.g. `is-frozen foo` followed by `&& is-frozen bar`.
// Keep assignments, prefix operators and already formed inline infix calls
// outside this new case; their existing grouping rules remain unchanged.
static bool has_inline_call_operand(
  ConfettiTranslator *translator,
  const conf_directive *directive
) {
  long count = conf_get_argument_count(directive);
  const conf_argument *head = conf_get_argument(directive, 0);
  if (
    count < 2 ||
    head == NULL ||
    head->value == NULL ||
    !is_bare_argument(translator, head, head->value) ||
    is_prefix_operator(head->value) ||
    is_assignment_operator(translator, conf_get_argument(directive, 1))
  ) return false;

  String atom = {
    .data = head->value,
    .base = head->value,
    .length = strlen(head->value),
    .nul_terminated = true,
  };
  if (is_number_start(atom)) return false;

  for (long i = 1; i < count; ++i) {
    const conf_argument *argument = conf_get_argument(directive, i);
    if (
      argument != NULL &&
      argument->value != NULL &&
      is_operator(argument->value) &&
      is_bare_argument(translator, argument, argument->value)
    ) return false;
  }
  return true;
}

// Contexts such as `if` branches and `id { … }` require exactly one source
// expression, which may expand to any number of siblings. A single source
// expression may span multiple directives, e.g. `id` with operator continuations.
static bool translate_single_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  long count = conf_get_directive_count(directive);
  if (count == 0) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Empty expression block; use `do {}`");
    return false;
  }
  long position = 0;
  ConfettiExpressions expressions = { .first = EXPR_NONE, .last = EXPR_NONE };
  if (!translate_sequence_item(translator, directive, &position, &expressions)) return false;
  if (
    position == count &&
    expressions.first != EXPR_NONE &&
    expressions.first == expressions.last
  ) {
    *index = expressions.first;
    return true;
  }

  snprintf(
    *translator->error,
    ERR_MSG_SIZE,
    "Block contains multiple expressions; use `do { … }` for a single sequence"
  );
  return false;
}

// Preserve the block name. Only `seq` splices its children during emission.
// Both `do` and `series` remain a single expression at runtime.
static bool translate_named_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  const char *function,
  size_t byte_offset,
  uint32_t *index
) {
  if (!new_translation_expression(translator, EXPR_LIST, byte_offset, index)) return false;
  uint32_t previous = EXPR_NONE;
  uint32_t name = EXPR_NONE;
  if (!new_name(translator, function, byte_offset, &name)) return false;
  append_child(translator, *index, &previous, name);

  long count = conf_get_directive_count(directive);
  for (long i = 0; i < count;) {
    ConfettiExpressions children = { .first = EXPR_NONE, .last = EXPR_NONE };
    if (!translate_sequence_item(translator, directive, &i, &children)) return false;
    append_confetti_children(translator, *index, &previous, children);
  }
  return true;
}

static bool translate_sequence_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  // The caller recognized the marker immediately before the block. The
  // final argument (count minus one for zero-based indexing) tells us
  // whether the runtime should enter a scope or reuse the current one.
  long count = conf_get_argument_count(directive);
  const conf_argument *marker = conf_get_argument(directive, count - 1);
  return translate_named_block(
    translator,
    directive,
    marker->value,
    directive_offset(directive),
    index
  );
}

static bool translate_seq_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  // The last argument is the explicit `seq` marker, e.g. in
  // `macro "example" args x seq { … }`. Use its own source location.
  // -1 converts the argument count to the final argument’s zero-based index.
  long marker = conf_get_argument_count(directive) - 1;
  size_t offset = argument_offset(conf_get_argument(directive, marker));
  return translate_named_block(translator, directive, "seq", offset, index);
}

// Translate `id atom` or `id {call}` to the value itself, without an
// extra Lispico function call. This also works as the last item in `(do)`.
static bool translate_id_directive(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  long count = conf_get_argument_count(directive);
  bool has_block = has_directive_block(translator, directive);
  if (count == 2 && !has_block)
    return translate_argument(translator, conf_get_argument(directive, 1), index);
  if (count == 1 && has_block)
    return translate_single_block(translator, directive, index);

  snprintf(
    *translator->error,
    ERR_MSG_SIZE,
    "`id` expects one argument or one expression block"
  );
  return false;
}

// Translate a homogeneous infix directive like `1 + 2 + 3`, optionally using
// its trailing native Confetti block as the final operand: `1 + { 2 * 3 }`.
static bool translate_infix_directive(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  const char *operator_name,
  uint32_t *index
) {
  long total =
    conf_get_argument_count(directive)
    + (has_directive_block(translator, directive) ? 1 : 0);
  if (total < 3) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Infix operator is missing an operand");
    return false;
  }

  InfixCall call;
  if (
    !start_infix_call(
      &call,
      translator,
      operator_name,
      argument_offset(conf_get_argument(directive, 1))
    )
  ) return false;

  uint32_t first = EXPR_NONE;
  if (!translate_argument(translator, conf_get_argument(directive, 0), &first)) return false;
  if (!append_infix_operand(&call, first)) return false;

  if (!append_operator_continuation(translator, directive, &call, 1)) return false;

  *index = call.expression;
  return true;
}

// A regular function call may precede an infix operator within one native
// Confetti directive: `div 7.5 2.0 == 3.0` becomes `(== (div 7.5 2.0) 3.0)`.
// The operator separates already-parsed Confetti arguments, so no additional
// source scanning or expression parser is necessary.
static bool translate_call_with_operator_suffix(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long operator_position,
  const char *operator_name,
  uint32_t *index
) {
  InfixCall call;
  if (
    !start_infix_call(
      &call,
      translator,
      operator_name,
      argument_offset(conf_get_argument(directive, operator_position))
    )
  ) return false;

  uint32_t function = EXPR_NONE;

  if (!translate_call_span(
    translator,
    directive,
    0,
    operator_position,
    false,
    "Expected a function name at directive start",
    &function
  ))
    return false;

  if (!append_infix_operand(&call, function)) return false;
  if (!append_operator_continuation(translator, directive, &call, operator_position)) return false;

  *index = call.expression;
  return true;
}

// An inline `if` or `while` condition uses Confetti’s ordinary arguments.
// A compound condition may repeat one infix operator, as in `if` branches.
static bool translate_condition_arguments(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long first,
  long end,
  const char *form_name,
  uint32_t *index
) {
  long count = end - first;
  if (count == 1)
    return translate_argument(translator, conf_get_argument(directive, first), index);

  if (count < 3 || count % 2 == 0) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "`%s` expects one condition or a homogeneous infix condition; use { … } for a call",
      form_name
    );
    return false;
  }

  const conf_argument *operator_arg = conf_get_argument(directive, first + 1);
  if (
    operator_arg == NULL ||
    operator_arg->value == NULL ||
    !is_operator(operator_arg->value) ||
    !is_bare_argument(translator, operator_arg, operator_arg->value)
  ) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Unsupported condition; use a single infix operator or { … } for a call"
    );
    return false;
  }

  InfixCall call;
  if (
    !start_infix_call(
      &call,
      translator,
      operator_arg->value,
      operator_arg->lexeme_offset
    )
  ) return false;

  for (long i = first; i < end; i += 2) {
    if (i != first) {
      const conf_argument *next_operator = conf_get_argument(directive, i - 1);
      if (!check_infix_operator(translator, next_operator, call.operator_name)) return false;
      if (is_binary_chained_operator(call.operator_name))
        call.source_offset = argument_offset(next_operator);
    }

    uint32_t operand = EXPR_NONE;
    if (!translate_argument(translator, conf_get_argument(directive, i), &operand)) return false;
    if (!append_infix_operand(&call, operand)) return false;
  }

  *index = call.expression;
  return true;
}

typedef struct {
  uint32_t expression;
  uint32_t previous_child;
} ConditionalCall;

static bool start_conditional_call(
  ConfettiTranslator *translator,
  ConditionalCall *call,
  const char *name,
  size_t byte_offset
) {
  call->previous_child = EXPR_NONE;
  if (!new_translation_expression(
    translator,
    EXPR_LIST,
    byte_offset,
    &call->expression
  )) return false;

  uint32_t head = EXPR_NONE;
  if (!new_name(translator, name, byte_offset, &head)) return false;
  append_child(translator, call->expression, &call->previous_child, head);
  return true;
}

static bool translate_conditional_branch(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  bool sequence,
  uint32_t *index
) {
  if (!has_directive_block(translator, directive)) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Conditional branch requires a { … } block");
    return false;
  }
  if (sequence) return translate_sequence_block(translator, directive, index);
  else return translate_single_block(translator, directive, index);
}

// A `do` or `series` preceding a blocked value belongs to the value,
// not to the subsequent body. Confetti splits the two blocks into sibling
// directives, so their separator is read from the following directive.
static bool is_blocked_control_value(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  long value_start
) {
  long argc = conf_get_argument_count(directive);
  return (
    has_directive_block(translator, directive) && (
      argc == value_start || (
        argc == value_start + 1 &&
        is_runtime_sequence(translator, conf_get_argument(directive, value_start))
      )
    )
  );
}

static bool translate_blocked_control_pair(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  long value_start,
  const char *form_name,
  uint32_t *value,
  uint32_t *body
) {
  const conf_directive *directive = conf_get_directive(container, *position);
  long argc = conf_get_argument_count(directive);
  if (
    argc == value_start + 1 &&
    is_runtime_sequence(translator, conf_get_argument(directive, value_start))
  ) {
    if (!translate_sequence_block(translator, directive, value)) return false;
  } else {
    if (!translate_single_block(translator, directive, value)) return false;
  }

  ++*position;
  if (*position >= conf_get_directive_count(container)) {
    if (strcmp(form_name, "if") == 0) {
      snprintf(
        *translator->error,
        ERR_MSG_SIZE,
        "A blocked `if` condition must be followed by `then { … }` or `do { … }`"
      );
    } else {
      snprintf(
        *translator->error,
        ERR_MSG_SIZE,
        "Blocked `%s` value must be followed by `then { … }` or `do { … }`",
        form_name
      );
    }
    return false;
  }

  const conf_directive *next = conf_get_directive(container, *position);
  const conf_argument *first = conf_get_argument(next, 0);
  long next_argc = conf_get_argument_count(next);
  bool is_then = is_bare_argument(translator, first, "then");
  bool is_sequence = is_runtime_sequence(translator, first);
  bool then_sequence = (
    next_argc == 2 &&
    is_then &&
    is_runtime_sequence(translator, conf_get_argument(next, 1))
  );
  if ((!is_then && !is_sequence) || (next_argc != 1 && !then_sequence)) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Expected `then { … }`, `do { … }`, or `then do { … }` after blocked `%s` value",
      form_name
    );
    return false;
  }
  bool sequence = is_sequence || then_sequence;
  if (!translate_conditional_branch(translator, next, sequence, body)) return false;
  ++*position;
  return true;
}

// Confetti gives each directive only one trailing block. Thus
// `if condition then {branch}` is one directive, but
// `if {condition} then {branch}` is an `if` node followed by `then`.
static bool translate_if_clause(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  long condition_start,
  uint32_t *condition,
  uint32_t *branch
) {
  const conf_directive *clause = conf_get_directive(container, *position);
  long argc = conf_get_argument_count(clause);
  bool has_block = has_directive_block(translator, clause);

  if (is_blocked_control_value(translator, clause, condition_start)) {
    return translate_blocked_control_pair(
      translator,
      container,
      position,
      condition_start,
      "if",
      condition,
      branch
    );
  }

  if (!has_block) {
    snprintf(*translator->error, ERR_MSG_SIZE, "`if` requires a branch block");
    return false;
  }

  long condition_end = argc;
  bool sequence = false;
  if (
    condition_end > condition_start &&
    is_runtime_sequence(translator, conf_get_argument(clause, condition_end - 1))
  ) {
    sequence = true;
    --condition_end;
  }
  if (
    condition_end > condition_start &&
    is_bare_argument(translator, conf_get_argument(clause, condition_end - 1), "then")
  ) --condition_end;

  if (condition_end == condition_start) {
    snprintf(*translator->error, ERR_MSG_SIZE, "`if` requires a condition");
    return false;
  }
  if (
    !translate_condition_arguments(
      translator,
      clause,
      condition_start,
      condition_end,
      "if",
      condition
    )
  ) return false;
  if (!translate_conditional_branch(translator, clause, sequence, branch)) return false;
  ++*position;
  return true;
}

// Preserve a semantic lowering error in an unselected parse-time branch.
// The scratch arrays own all partial nodes. Allocation failures, unlike
// semantic diagnostics, are fatal even when the branch would be excluded.
static bool defer_branch_error(
  ConfettiTranslator *translator,
  const char *error,
  const ParseDiagnostic *diagnostic,
  size_t offset,
  uint32_t *index
) {
  const char *message = error[0] != '\0' ? error : "Invalid conditional body";
  if (translator->syntax->allocation_failed) {
    snprintf(*translator->error, ERR_MSG_SIZE, "%s", message);
    if (diagnostic->has_location && translator->diagnostic != NULL)
      *translator->diagnostic = *diagnostic;
    return false;
  }
  if (diagnostic->has_location) offset = diagnostic->location.byte_offset;
  if (!new_translation_expression(translator, MACRO_NODE_SYNTAX_ERROR, offset, index))
    return false;
  return store_syntax_text(
    translator,
    message,
    strlen(message),
    &translation_expressions(translator)[*index].data
  );
}

// Lower a parse-time body or grouped control operand without evaluating it.
// `then` and plain `else` require one source expression, not one emitted node.
// Keep `do` and `series` as runtime blocks and let `seq` splice its children.
static bool translate_macro_control_block(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  const char *style,
  uint32_t *index
) {
  if (!has_directive_block(translator, directive)) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Conditional branch requires a { … } block");
    return false;
  }
  char error[ERR_MSG_SIZE] = {0};
  ParseDiagnostic diagnostic = {0};
  ConfettiTranslator branch = *translator;
  branch.error = &error;
  branch.diagnostic = &diagnostic;
  long count = conf_get_directive_count(directive);
  if (strcmp(style, "then") != 0) {
    // Keep successfully lowered siblings before a deferred diagnostic. If
    // selected, their effects must precede the failure in source order.
    size_t offset = directive_offset(directive);
    if (!new_translation_expression(translator, EXPR_LIST, offset, index)) return false;
    uint32_t previous = EXPR_NONE;
    uint32_t head = EXPR_NONE;
    if (!new_name(translator, style, offset, &head)) return false;
    append_child(translator, *index, &previous, head);
    for (long position = 0; position < count;) {
      ConfettiExpressions children = { .first = EXPR_NONE, .last = EXPR_NONE };
      offset = directive_offset(conf_get_directive(directive, position));
      if (!translate_sequence_item(&branch, directive, &position, &children)) {
        uint32_t failure = EXPR_NONE;
        if (!defer_branch_error(translator, error, &diagnostic, offset, &failure))
          return false;
        append_child(translator, *index, &previous, failure);
        return true;
      }
      append_confetti_children(translator, *index, &previous, children);
    }
    return true;
  }

  // A grouped control operand or a `then`/plain `else` body has one logical
  // expression, which may span multiple native directives.
  if (count == 0) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Empty expression block; use `seq {}`");
    return false;
  }
  long position = 0;
  ConfettiExpressions expressions = { .first = EXPR_NONE, .last = EXPR_NONE };
  if (!translate_sequence_item(&branch, directive, &position, &expressions))
    return defer_branch_error(translator, error, &diagnostic, directive_offset(directive), index);
  if (
    position != count ||
    expressions.first == EXPR_NONE ||
    expressions.first != expressions.last
  ) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Block contains multiple expressions; use `seq { … }` or `do { … }`"
    );
    return false;
  }
  *index = expressions.first;
  return true;
}

// Branch markers are structural syntax, not arguments of the condition.
static const char *macro_control_branch_style(
  ConfettiTranslator *translator,
  const conf_argument *argument
) {
  if (is_bare_argument(translator, argument, "then")) return "then";
  if (is_bare_argument(translator, argument, "seq")) return "seq";
  if (is_runtime_sequence(translator, argument)) return argument->value;
  return NULL;
}

static bool translate_macro_control_clause(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  long condition_start,
  const char *name,
  uint32_t *condition,
  uint32_t *branch
) {
  const conf_directive *clause = conf_get_directive(container, *position);
  long argc = conf_get_argument_count(clause);
  if (!has_directive_block(translator, clause)) {
    snprintf(*translator->error, ERR_MSG_SIZE, "`%s` requires a branch block", name);
    return false;
  }

  // A grouped condition or count and its body are separate native directives.
  // An inline condition may omit `then`, just like a runtime `if`.
  const char *style;
  if (argc == condition_start) {
    if (!translate_macro_control_block(translator, clause, "then", condition)) return false;
    ++*position;
    if (*position >= conf_get_directive_count(container)) {
      snprintf(*translator->error, ERR_MSG_SIZE, "`%s` requires a branch block", name);
      return false;
    }
    clause = conf_get_directive(container, *position);
    style = macro_control_branch_style(translator, conf_get_argument(clause, 0));
    if (conf_get_argument_count(clause) != 1 || style == NULL) {
      snprintf(*translator->error, ERR_MSG_SIZE, "Expected `then`, `seq`, or `do` branch");
      return false;
    }
  } else {
    long end = argc;
    // Inspect the last argument for an optional explicit branch marker.
    // If absent, every argument belongs to the inline condition.
    style = macro_control_branch_style(translator, conf_get_argument(clause, end - 1));
    if (style == NULL) style = "then";
    else --end;
    if (end == condition_start) {
      snprintf(*translator->error, ERR_MSG_SIZE, "`%s` requires a condition", name);
      return false;
    }
    // A nested loop or later else-macro-if condition may never be reached.
    // Preserve semantic lowering errors as for a grouped condition.
    char error[ERR_MSG_SIZE] = {0};
    ParseDiagnostic diagnostic = {0};
    ConfettiTranslator restricted = *translator;
    restricted.error = &error;
    restricted.diagnostic = &diagnostic;
    if (!translate_condition_arguments(
      &restricted,
      clause,
      condition_start,
      end,
      name,
      condition
    )) {
      size_t offset = argument_offset(conf_get_argument(clause, condition_start));
      if (!defer_branch_error(translator, error, &diagnostic, offset, condition)) return false;
    }
  }
  if (!translate_macro_control_block(translator, clause, style, branch)) return false;
  ++*position;
  return true;
}

// Loops use the same body styles as macro-if, without consuming an `else`
// continuation. A `seq` body remains a transparent list in the raw syntax.
static bool translate_macro_loop(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  const char *name,
  uint32_t *index
) {
  ConditionalCall call;
  if (!start_conditional_call(
    translator,
    &call,
    name,
    directive_offset(conf_get_directive(container, *position))
  )) return false;
  *index = call.expression;

  uint32_t condition = EXPR_NONE;
  uint32_t body = EXPR_NONE;
  if (!translate_macro_control_clause(
    translator,
    container,
    position,
    1, // The first argument is the directive name, not the condition or count.
    name,
    &condition,
    &body
  )) return false;
  append_child(translator, call.expression, &call.previous_child, condition);
  append_child(translator, call.expression, &call.previous_child, body);
  return true;
}

// Runtime and parse-time chains share the same sibling traversal. A later
// conditional becomes the false branch of its predecessor, never a sibling
// of the completed outer call.
static bool translate_if_chain(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  const char *name,
  uint32_t *index
) {
  bool parse_time = strcmp(name, "macro-if") == 0;
  ConditionalCall current;
  // Reserve the outermost expression before its children so root index 0
  // always points at the complete conditional call.
  if (
    !start_conditional_call(
      translator,
      &current,
      name,
      directive_offset(conf_get_directive(container, *position))
    )
  ) return false;
  *index = current.expression;

  uint32_t condition = EXPR_NONE;
  uint32_t branch = EXPR_NONE;
  bool success =
    parse_time
      ? translate_macro_control_clause(
        translator,
        container,
        position,
        1,
        name,
        &condition,
        &branch
      )
      : translate_if_clause(translator, container, position, 1, &condition, &branch);
  if (!success) return false;
  append_child(translator, current.expression, &current.previous_child, condition);
  append_child(translator, current.expression, &current.previous_child, branch);

  long sibling_count = conf_get_directive_count(container);
  while (*position < sibling_count) {
    const conf_directive *next = conf_get_directive(container, *position);
    if (!is_bare_argument(translator, conf_get_argument(next, 0), "else")) break;

    long argc = conf_get_argument_count(next);
    if (argc > 1 && is_bare_argument(translator, conf_get_argument(next, 1), name)) {
      ConditionalCall nested;
      if (
        !start_conditional_call(
          translator,
          &nested,
          name,
          argument_offset(conf_get_argument(next, 1))
        )
      ) return false;
      append_child(
        translator,
        current.expression,
        &current.previous_child,
        nested.expression
      );
      current = nested;
      success =
        parse_time
          ? translate_macro_control_clause(
            translator,
            container,
            position,
            2,
            name,
            &condition,
            &branch
          )
          : translate_if_clause(translator, container, position, 2, &condition, &branch);
      if (!success) return false;
      append_child(translator, current.expression, &current.previous_child, condition);
      append_child(translator, current.expression, &current.previous_child, branch);
      continue;
    }

    if (parse_time) {
      const char *style = "then";
      if (argc == 2)
        style = macro_control_branch_style(translator, conf_get_argument(next, 1));
      if (argc > 2 || style == NULL || (argc == 2 && strcmp(style, "then") == 0)) {
        snprintf(*translator->error, ERR_MSG_SIZE, "Expected `else`, `else seq`, or `else do`");
        return false;
      }
      if (!translate_macro_control_block(translator, next, style, &branch)) return false;
      append_child(translator, current.expression, &current.previous_child, branch);
      ++*position;
      break;
    }

    bool sequence = argc == 2 && is_runtime_sequence(translator, conf_get_argument(next, 1));
    if (argc != 1 && !sequence) {
      snprintf(*translator->error, ERR_MSG_SIZE, "`else` expects a block or `do { … }`");
      return false;
    }
    if (!translate_conditional_branch(translator, next, sequence, &branch)) return false;
    append_child(translator, current.expression, &current.previous_child, branch);
    ++*position;
    break;
  }

  return true;
}

// A control value can be an ordinary atom/infix expression, one grouping
// block, or a runtime sequence. A blocked value has a separate body
// directive that starts with `then`, `do` or `series`.
static bool translate_control_form(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  const char *form_name,
  uint32_t *index
) {
  const conf_directive *clause = conf_get_directive(container, *position);
  long argc = conf_get_argument_count(clause);
  bool blocked = is_blocked_control_value(translator, clause, 1);
  bool has_block = has_directive_block(translator, clause);

  if (!new_translation_expression(
    translator,
    EXPR_LIST,
    directive_offset(clause),
    index
  )) return false;
  uint32_t previous = EXPR_NONE;
  uint32_t name = EXPR_NONE;
  if (!new_name(translator, form_name, directive_offset(clause), &name)) return false;
  append_child(translator, *index, &previous, name);

  uint32_t value = EXPR_NONE;
  uint32_t body = EXPR_NONE;
  if (blocked) {
    if (!translate_blocked_control_pair(
      translator,
      container,
      position,
      1,
      form_name,
      &value,
      &body
    )) return false;
  } else {
    if (!has_block || argc < 2) {
      snprintf(*translator->error, ERR_MSG_SIZE, "`%s` requires a body block", form_name);
      return false;
    }

    const conf_argument *separator = conf_get_argument(clause, argc - 1);
    bool is_sequence = is_runtime_sequence(translator, separator);
    bool is_then = is_bare_argument(translator, separator, "then");
    bool then_sequence = (
      is_sequence &&
      argc >= 3 &&
      is_bare_argument(translator, conf_get_argument(clause, argc - 2), "then")
    );
    // Exclude the final separator and any preceding `then` from the value.
    long value_end = argc - 1;
    if (then_sequence) value_end--;
    if ((!is_sequence && !is_then) || value_end <= 1) {
      snprintf(
        *translator->error,
        ERR_MSG_SIZE,
        "`%s` requires a value before `then` or `do`",
        form_name
      );
      return false;
    }
    if (!translate_condition_arguments(
      translator,
      clause,
      1,
      value_end,
      form_name,
      &value
    )) return false;
    if (!translate_conditional_branch(translator, clause, is_sequence, &body)) return false;
    ++*position;
  }

  append_child(translator, *index, &previous, value);
  append_child(translator, *index, &previous, body);
  return true;
}

// An `fn` declaration names its function first and supplies its body last.
// Any intervening arguments form one declaration call: its first argument
// is the call name, and the remaining names become string literals.
// The name can also come from a preceding `fn { … }` directive.
static bool translate_named_definition(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  const conf_directive *tail,
  uint32_t *index,
  bool is_macro
) {
  size_t byte_offset = directive_offset(directive);
  if (!new_translation_expression(translator, EXPR_LIST, byte_offset, index)) return false;

  const char *fn_name = is_macro ? "macro" : "fn";

  uint32_t previous = EXPR_NONE;
  uint32_t child = EXPR_NONE;
  if (!new_name(translator, fn_name, byte_offset, &child)) return false;
  append_child(translator, *index, &previous, child);

  // A dynamic name occupies the entire first directive's single block.
  if (tail != directive) {
    if (!translate_single_block(translator, directive, &child)) return false;
  } else {
    if (!translate_argument(translator, conf_get_argument(directive, 1), &child))
      return false;
  }
  append_child(translator, *index, &previous, child);

  long first = tail == directive ? 2 : 0;
  long count = conf_get_argument_count(tail);
  bool has_block = has_directive_block(translator, tail);
  bool explicit_sequence = (
    has_block &&
    count > first &&
    is_runtime_sequence(translator, conf_get_argument(tail, count - 1))
  );
  // As with `do`, inspect the final argument (count - 1) for a body marker.
  bool explicit_seq = (
    is_macro &&
    has_block &&
    count > first &&
    is_bare_argument(translator, conf_get_argument(tail, count - 1), "seq")
  );
  // Exclude the explicit body marker or the final inline body expression (-1)
  // when determining where the parameter declaration ends.
  long declaration_end = count;
  if (!has_block || explicit_sequence || explicit_seq) declaration_end--;
  // An empty template is written as `macro "foo" args {}`. Without a
  // block, the final argument is the sole body expression, as with `fn`.

  if (declaration_end < first) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "`%s` requires a body expression",
      fn_name
    );
    return false;
  }

  if (declaration_end > first) {
    const conf_argument *declaration = conf_get_argument(tail, first);
    if (
      declaration == NULL ||
      declaration->value == NULL ||
      !is_bare_argument(translator, declaration, declaration->value)
    ) {
      snprintf(
        *translator->error,
        ERR_MSG_SIZE,
        "`%s` expects a bare declaration name",
        fn_name
      );
      return false;
    }

    // Build `(args "a" "b")`, `(var-args "a")`, or any other declaration
    // name verbatim. Lispico itself decides whether the declaration is valid.
    uint32_t declaration_index = EXPR_NONE;
    if (
      !new_translation_expression(
        translator,
        EXPR_LIST,
        argument_offset(declaration),
        &declaration_index
      )
    ) return false;
    uint32_t declaration_previous = EXPR_NONE;
    if (
      !new_name(
        translator,
        declaration->value,
        argument_offset(declaration),
        &child
      )
    ) return false;
    append_child(translator, declaration_index, &declaration_previous, child);

    for (long i = first + 1; i < declaration_end; ++i) {
      const conf_argument *name = conf_get_argument(tail, i);
      if (name == NULL || name->value == NULL || name->is_expression) {
        snprintf(
          *translator->error,
          ERR_MSG_SIZE,
          "Invalid `%s` argument name",
          fn_name
        );
        return false;
      }
      if (
        name->lexeme_offset < translator->source_length &&
        translator->source[name->lexeme_offset] == '"'
      ) {
        if (!translate_argument(translator, name, &child)) return false;
      } else {
        // Unquoted parameter names are strings, never symbol references.
        size_t length = strlen(name->value);
        if (length == 0 || length >= SYMBOL_NAME_SIZE) {
          snprintf(
            *translator->error,
            ERR_MSG_SIZE,
            "Invalid `%s` argument name",
            fn_name
          );
          return false;
        }
        if (
          !new_symbol_string(
            translator,
            name->value,
            length,
            argument_offset(name),
            &child
          )
        ) return false;
      }
      append_child(translator, declaration_index, &declaration_previous, child);
    }
    append_child(translator, *index, &previous, declaration_index);
  }

  // Macro bodies are raw sibling expressions, never an implicit (do).
  // `macro "foo" args a b { 1 + a; 3 + b }` is equivalent to
  // `(macro "foo" (args "a" "b") (+ 1 a) (+ 3 b))`.
  if (is_macro && has_block && !explicit_sequence && !explicit_seq) {
    long body_count = conf_get_directive_count(tail);
    for (long position = 0; position < body_count;) {
      ConfettiExpressions body = { .first = EXPR_NONE, .last = EXPR_NONE };
      if (!translate_sequence_item(translator, tail, &position, &body)) return false;
      append_confetti_children(translator, *index, &previous, body);
    }
    return true;
  }

  // Keep the entire runtime body as one expression. A macro can also
  // request `seq` to splice the children during expansion.
  if (has_block) {
    if (explicit_sequence) {
      if (!translate_sequence_block(translator, tail, &child)) return false;
    } else if (explicit_seq) {
      if (!translate_seq_block(translator, tail, &child)) return false;
    } else {
      if (!translate_single_block(translator, tail, &child)) return false;
    }
  } else {
    if (!translate_argument(translator, conf_get_argument(tail, count - 1), &child))
      return false;
  }
  append_child(translator, *index, &previous, child);
  return true;
}

// Keep conditional bodies even if their flags are not currently defined:
// `(define "X")` earlier in the enclosing expression or in a macro expansion
// can change the selected branch. Syntax lowering itself has no parse-time
// effects. Save a semantic lowering error as a private node instead of failing
// immediately, so excluded bodies do not report lowering errors. The native
// Confetti parser has already validated the structural syntax of the file.
static bool translate_compile_time_condition(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  size_t offset = directive_offset(directive);
  if (!new_translation_expression(translator, EXPR_LIST, offset, index)) return false;
  uint32_t previous = EXPR_NONE;
  long count = conf_get_argument_count(directive);

  // The head and flag are always validated, even for an excluded body.
  for (long i = 0; i < count && i < 2; ++i) {
    uint32_t child = EXPR_NONE;
    if (!translate_argument(translator, conf_get_argument(directive, i), &child)) return false;
    append_child(translator, *index, &previous, child);
  }

  // With a pure argument block, its first logical item supplies the flag,
  // e.g. `when-defined {str "DE" "BUG"; println "Debug"}`. Lower only that
  // item eagerly; semantic errors in the remaining body stay deferred.
  long body_start = 0;
  if (count == 1 && conf_get_directive_count(directive) > 0) {
    ConfettiExpressions flag = { .first = EXPR_NONE, .last = EXPR_NONE };
    if (!translate_sequence_item(translator, directive, &body_start, &flag)) return false;
    append_confetti_children(translator, *index, &previous, flag);
  }

  // Use local diagnostics while lowering the body; never overwrite the
  // caller's error state unless allocation of the deferred node itself fails.
  char error[ERR_MSG_SIZE] = {0};
  ParseDiagnostic diagnostic = {0};
  ConfettiTranslator branch = *translator;
  branch.error = &error;
  branch.diagnostic = &diagnostic;
  size_t failure_offset = offset;
  // Match ordinary calls: a trailing `do { … }` is one sequence expression,
  // e.g. `when-defined "DEBUG" do {id 1; id 2}` lowers to
  // `(when-defined "DEBUG" (do 1 2))`, not `(when-defined "DEBUG" do 1 2)`.
  bool explicit_sequence = (
    count > 2 &&
    has_directive_block(translator, directive) &&
    is_runtime_sequence(translator, conf_get_argument(directive, count - 1))
  );
  // The final argument (count - 1) may explicitly name a scope-free body.
  bool explicit_seq = (
    count > 2 &&
    has_directive_block(translator, directive) &&
    is_bare_argument(translator, conf_get_argument(directive, count - 1), "seq")
  );
  // The last argument is a block marker, not a separate expression (-1).
  long argument_end = count;
  if (explicit_sequence || explicit_seq) argument_end--;
  for (long i = 2; i < argument_end; ++i) {
    uint32_t child = EXPR_NONE;
    failure_offset = argument_offset(conf_get_argument(directive, i));
    if (!translate_argument(&branch, conf_get_argument(directive, i), &child)) goto defer_error;
    append_child(translator, *index, &previous, child);
  }
  if (explicit_sequence || explicit_seq) {
    uint32_t child = EXPR_NONE;
    // -1 selects the final argument, which names the explicit body block.
    failure_offset = argument_offset(conf_get_argument(directive, count - 1));
    bool success =
      explicit_sequence
        ? translate_sequence_block(&branch, directive, &child)
        : translate_seq_block(&branch, directive, &child);
    if (!success) goto defer_error;
    append_child(translator, *index, &previous, child);
    return true;
  }
  long children = conf_get_directive_count(directive);
  for (long i = body_start; i < children;) {
    ConfettiExpressions added = { .first = EXPR_NONE, .last = EXPR_NONE };
    failure_offset = directive_offset(conf_get_directive(directive, i));
    if (!translate_sequence_item(&branch, directive, &i, &added)) goto defer_error;
    append_confetti_children(translator, *index, &previous, added);
  }
  return true;

  defer_error:
    // No later sibling is needed: a selected branch fails at this point, and
    // an excluded branch emits nothing. Scratch storage owns partial nodes.
    uint32_t child = EXPR_NONE;
    if (!defer_branch_error(translator, error, &diagnostic, failure_offset, &child)) return false;
    append_child(translator, *index, &previous, child);
    return true;
}

static bool translate_sequence_item_one(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  uint32_t *index
) {
  const conf_directive *directive = conf_get_directive(container, *position);
  const conf_argument *first = conf_get_argument(directive, 0);
  // A parse-time assignment is a complete directive, even if its key
  // happens to spell a control word or its initializer ends in a block.
  ParseTimeAssignment assignment = {0};
  if (parse_time_assignment_operator(translator, conf_get_argument(directive, 1), &assignment)) {
    if (!translate_parse_time_assignment(translator, directive, &assignment, index)) return false;
    ++*position;
    return true;
  }
  if (is_bare_argument(translator, first, "if"))
    return translate_if_chain(translator, container, position, "if", index);
  if (is_bare_argument(translator, first, "macro-if"))
    return translate_if_chain(translator, container, position, "macro-if", index);
  if (is_bare_argument(translator, first, "macro-repeat"))
    return translate_macro_loop(translator, container, position, "macro-repeat", index);
  if (is_bare_argument(translator, first, "macro-while"))
    return translate_macro_loop(translator, container, position, "macro-while", index);

  long count = conf_get_directive_count(container);
  const conf_directive *next =
    *position + 1 < count ? conf_get_directive(container, *position + 1) : NULL;

  // Recognize explicit control separators without changing ordinary
  // two-argument calls or native argument blocks. A blocked value may use
  // a plain group, `do` or `series`, followed by a sibling body block.
  const char *form_name = NULL;
  if (is_bare_argument(translator, first, "while")) form_name = "while";
  else if (is_bare_argument(translator, first, "repeat")) form_name = "repeat";
  else if (is_bare_argument(translator, first, "with-context")) form_name = "with-context";

  if (form_name != NULL) {
    long argc = conf_get_argument_count(directive);
    bool has_block = has_directive_block(translator, directive);
    bool blocked = is_blocked_control_value(translator, directive, 1);
    bool separated_body = (
      !blocked &&
      has_block &&
      argc >= 2 && (
        is_bare_argument(translator, conf_get_argument(directive, argc - 1), "then") ||
        is_runtime_sequence(translator, conf_get_argument(directive, argc - 1))
      )
    );
    if (blocked && next != NULL) {
      const conf_argument *separator = conf_get_argument(next, 0);
      separated_body = (
        is_bare_argument(translator, separator, "then") ||
        is_runtime_sequence(translator, separator)
      );
    }
    if (separated_body)
      return translate_control_form(translator, container, position, form_name, index);

    // Unlike `(repeat (do …))`, `(while (do …))` without a body has
    // never been valid. Keep reporting the missing condition at parse time.
    if (
      strcmp(form_name, "while") == 0 &&
      blocked &&
      argc == 2 &&
      is_runtime_sequence(translator, conf_get_argument(directive, 1))
    ) {
      snprintf(
        *translator->error,
        ERR_MSG_SIZE,
        "`while` requires a condition before `%s`",
        conf_get_argument(directive, 1)->value
      );
      return false;
    }
  }

  if (
    is_bare_argument(translator, first, "when-defined") ||
    is_bare_argument(translator, first, "when-not-defined")
  ) {
    if (!translate_compile_time_condition(translator, directive, index)) return false;
    ++*position;
    return true;
  }

  // Like fn, macro has declaration shorthand, but expansion is an ordinary call.
  if (is_bare_argument(translator, first, "macro") && conf_get_argument_count(directive) >= 3) {
    if (!translate_named_definition(translator, directive, directive, index, true)) return false;
    ++*position;
    return true;
  }

  if (is_bare_argument(translator, first, "fn")) {
    long argc = conf_get_argument_count(directive);
    bool has_block = has_directive_block(translator, directive);

    // `fn {name-expression} declaration … body` is represented by two
    // neighboring directives, unless the first block already contains the
    // complete legacy `(fn NAME [DECLARATION] BODY)` argument sequence.
    if (argc == 1 && has_block && conf_get_directive_count(directive) == 1) {
      if (next == NULL) {
        snprintf(*translator->error, ERR_MSG_SIZE, "`fn` requires a body expression");
        return false;
      }
      if (!translate_named_definition(translator, directive, next, index, false)) return false;
      *position += 2;
      return true;
    }

    // Retain the original braced function syntax, where a block supplies
    // separate declaration and body expressions, without rewriting them.
    if (argc >= 3) {
      if (!translate_named_definition(translator, directive, directive, index, false)) return false;
      ++*position;
      return true;
    }
    if (!translate_directive(translator, directive, index)) return false;
    ++*position;
    return true;
  }

  // A computed-index assignment is two adjacent native Confetti directives:
  // `foo[] {i * 2} = 42` or `foo[] do { … } += 5`.
  // The first directive owns the index block; the second supplies the value.
  IndexedArgument indexed = {0};
  long indexed_argc = conf_get_argument_count(directive);
  if (
    parse_indexed_argument(translator, first, &indexed) &&
    indexed.block_index &&
    has_directive_block(translator, directive) &&
    (indexed_argc == 1 || has_index_sequence_block(translator, directive)) &&
    next != NULL
  ) {
    if (parse_time_assignment_operator(translator, conf_get_argument(next, 0), &assignment)) {
      snprintf(*translator->error, ERR_MSG_SIZE, "Parse-time assignment expects a bare name");
      return false;
    }
    if (is_assignment_operator(translator, conf_get_argument(next, 0))) {
      if (!translate_indexed_operation(
        translator,
        &indexed,
        directive,
        next,
        1,
        index
      )) return false;
      *position += 2;
      return true;
    }
  }

  const conf_argument *next_operator = next == NULL ? NULL : conf_get_argument(next, 0);

  bool next_has_id_marker = (
    next != NULL &&
    is_bare_argument(translator, conf_get_argument(next, 1), "id") &&
    (
      conf_get_argument_count(next) > 2 ||
      has_directive_block(translator, next)
    )
  );

  bool next_has_inline_pairs = has_inline_operator_pairs(translator, next);

  bool next_has_named_call = (
    has_named_call_operand(translator, next, false) ||
    has_named_call_operand(translator, next, true)
  );

  bool next_has_single_block = has_single_block_operand(translator, next);
  if (
    (
      is_bare_argument(translator, first, "id") ||
      is_bare_argument(translator, first, "operator") ||
      (
        (
          has_directive_block(translator, directive) ||
          has_inline_call_operand(translator, directive)
        ) &&
        next_operator != NULL &&
        next_operator->value != NULL &&
        (
          (
            conf_get_argument_count(next) >= 2 &&
            (
              !is_chainable_operator(next_operator->value) ||
              next_has_id_marker ||
              next_has_inline_pairs ||
              next_has_named_call
            )
          ) ||
          next_has_single_block
        )
      )
    ) &&
    next != NULL &&
    begins_operator_continuation(translator, next)
  ) {
    const char *operator_name = conf_get_argument(next, 0)->value;
    InfixCall call;
    // Allocate the outer expression first to preserve Lispico’s entry index.
    if (
      !start_infix_call(
        &call,
        translator,
        operator_name,
        argument_offset(next_operator)
      )
    ) return false;
    uint32_t first_operand = EXPR_NONE;
    if (!translate_directive(translator, directive, &first_operand)) return false;
    if (!append_infix_operand(&call, first_operand)) return false;
    ++*position;

    while (
      *position < count &&
      begins_operator_continuation(translator, conf_get_directive(container, *position))
    ) {
      if (
        !append_operator_continuation(
          translator,
          conf_get_directive(container, *position),
          &call,
          0
        )
      ) return false;
      ++*position;
    }
    *index = call.expression;
    return true;
  }

  if (
    is_bare_argument(translator, first, "else") ||
    is_bare_argument(translator, first, "then")
  ) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Unexpected `else` or `then` without `if`");
    return false;
  }

  if (!translate_directive(translator, directive, index)) return false;
  ++*position;
  return true;
}

static bool translate_directive(
  ConfettiTranslator *translator,
  const conf_directive *directive,
  uint32_t *index
) {
  long count = conf_get_argument_count(directive);
  if (count <= 0) {
    snprintf(*translator->error, ERR_MSG_SIZE, "Confetti directive has no arguments");
    return false;
  }

  const conf_argument *first = conf_get_argument(directive, 0);
  bool has_block = has_directive_block(translator, directive);

  // Recognize explicit assignment syntax before interpreting the target as
  // a control word or service directive (e.g. `id := 42`).
  ParseTimeAssignment assignment = {0};
  if (
    count >= 2 &&
    parse_time_assignment_operator(translator, conf_get_argument(directive, 1), &assignment)
  ) return translate_parse_time_assignment(translator, directive, &assignment, index);

  // A standalone `_` is already a complete call. Sending it through the
  // ordinary call builder would put `(last-val)` in function position.
  // Leave longer directives to the infix and assignment rules below.
  if (
    count == 1 &&
    !has_block &&
    is_bare_argument(translator, first, "_")
  ) return translate_argument(translator, first, index);

  // A single quoted string or numeric literal is already an expression.
  // Lispico only permits a name as the head of a call, so neither literal
  // could be interpreted as a zero-argument function invocation. Keep bare
  // names as calls, and preserve explicit `id` for name references.
  if (count == 1 && !has_block && first != NULL && first->value != NULL) {
    if (
      first->lexeme_offset < translator->source_length &&
      translator->source[first->lexeme_offset] == '"'
    ) return translate_argument(translator, first, index);

    String atom = {
      .data = first->value,
      .base = first->value,
      .length = strlen(first->value),
      .nul_terminated = true,
    };

    if (is_number_start(atom))
      return translate_argument(translator, first, index);
  }

  // `expr` constructs a list without interpreting its head as a parser directive.
  if (is_bare_argument(translator, first, "expr")) {
    if (count != 1 || !has_block) {
      snprintf(*translator->error, ERR_MSG_SIZE, "`expr` expects an expression block");
      return false;
    }
    if (!new_translation_expression(
      translator,
      MACRO_NODE_RAW_LIST,
      directive_offset(directive),
      index
    )) return false;
    uint32_t previous = EXPR_NONE;
    long children = conf_get_directive_count(directive);
    for (long i = 0; i < children;) {
      ConfettiExpressions added = { .first = EXPR_NONE, .last = EXPR_NONE };
      if (!translate_sequence_item(translator, directive, &i, &added)) return false;
      append_confetti_children(translator, *index, &previous, added);
    }
    return true;
  }

  if (is_bare_argument(translator, first, "id"))
    return translate_id_directive(translator, directive, index);
  if (is_bare_argument(translator, first, "operator"))
    return translate_operator_reference(translator, directive, 0, count, has_block, index);

  // Standalone `do` or `series` consumes all of its subdirectives as a single sequence.
  if (count == 1 && has_block && is_runtime_sequence(translator, first))
    return translate_sequence_block(translator, directive, index);

  IndexedArgument indexed = {0};
  bool has_index = parse_indexed_argument(translator, first, &indexed);

  // Assignment has its own translation path: the left-hand name must become
  // a literal string after substitution; indexed targets select arr-set/str-set.
  if (count >= 2 && is_assignment_operator(translator, conf_get_argument(directive, 1))) {
    if (has_index) {
      return translate_indexed_operation(translator, &indexed, NULL, directive, 2, index);
    } else {
      return translate_scalar_assignment(translator, directive, index);
    }
  }

  // An indexed argument by itself is an expression, not a function call.
  // A computed [] index uses one grouping expression or a runtime sequence.
  if (has_index && (count == 1 || has_index_sequence_block(translator, directive))) {
    return translate_indexed_operation(
      translator,
      &indexed,
      has_block ? directive : NULL,
      NULL,
      0,
      index
    );
  }

  if (count > 1) {
    const conf_argument *second = conf_get_argument(directive, 1);
    if (
      second != NULL && second->value != NULL &&
      is_operator(second->value) &&
      is_bare_argument(translator, second, second->value)
    ) return translate_infix_directive(translator, directive, second->value, index);
  }

  // A named call followed by an operator in the same directive uses the
  // completed call as the operator’s left operand. Keep prefix operators
  // themselves separate: mixed operators still require explicit grouping.
  if (first != NULL && first->value != NULL && !is_prefix_operator(first->value)) {
    for (long i = 2; i < count; ++i) {
      const conf_argument *argument = conf_get_argument(directive, i);
      if (
        argument != NULL && argument->value != NULL &&
        is_operator(argument->value) &&
        is_bare_argument(translator, argument, argument->value)
      ) return translate_call_with_operator_suffix(
        translator, directive, i, argument->value, index
      );
    }
  }

  // Ordinary directives and macro invocations use the same call builder.
  return translate_call_span(
    translator,
    directive,
    0,
    count,
    has_block,
    "Expected a function name at directive start",
    index
  );
}

// Convert the indexed Confetti syntax tree to the shared, owned MacroNode
// representation. Only this subtree is copied; no runtime slots are used.
static bool copy_confetti_macro_node(
  ConfettiTranslator *translator,
  uint32_t index,
  uint32_t depth,
  MacroNode **result
) {
  Parser *parser = translator->parser;
  if (depth >= PARSER_MAX_DEPTH)
    return parser_fail(parser, "Maximum macro syntax nesting depth exceeded");

  const ConfettiSyntax *syntax = translator->syntax;
  const Expression *expression = &syntax->expressions[index];
  MacroNode *node = memory_allocate(&translator->interpreter->memory, sizeof(*node));
  if (node == NULL) return parser_fail(parser, "Unable to allocate macro expression");
  *node = (MacroNode) {
    .kind = expression->kind,
    .data = expression->data,
    .location = syntax->sites[index].location,
  };
  *result = node;
  if (
    expression->kind == EXPR_NAME ||
    expression->kind == EXPR_STRING ||
    expression->kind == MACRO_NODE_SYNTAX_ERROR
  ) {
    const ExpressionAllocation *text = &syntax->texts[expression->data];
    node->text_length = text->length;
    if (!copy_macro_text(parser, text->data, text->length, &node->text)) return false;
  }
  if (
    expression->kind == EXPR_U32 ||
    expression->kind == EXPR_I32 ||
    expression->kind == EXPR_F32
  ) {
    const ExpressionAllocation *text = &syntax->texts[syntax->sites[index].numeric_text];
    node->text_length = text->length;
    if (!copy_macro_text(parser, text->data, text->length, &node->text)) return false;
  }
  MacroNode **tail = &node->first_child;
  for (
    uint32_t child = expression->first_child;
    child != EXPR_NONE;
    child = syntax->expressions[child].next
  ) {
    if (!copy_confetti_macro_node(translator, child, depth + 1u, tail)) return false;
    tail = &(*tail)->next;
  }
  return true;
}

// Look up a normalized name/string without interpreting it as a runtime value.
static const ExpressionAllocation* syntax_text(
  const ConfettiSyntax *syntax,
  uint32_t index,
  ExpressionKind kind
) {
  if (index == EXPR_NONE || syntax->expressions[index].kind != kind) return NULL;
  return &syntax->texts[syntax->expressions[index].data];
}

static bool emit_confetti_syntax(
  ConfettiTranslator *translator,
  uint32_t index,
  ConfettiExpressions *result
) {
  Parser *parser = translator->parser;
  const ConfettiSyntax *syntax = translator->syntax;
  const Expression *node = &syntax->expressions[index];
  ExpressionSourceLocation site = syntax->sites[index].location;
  parser->position = site.byte_offset;
  parser->line = site.line;
  parser->column = site.column;
  *result = (ConfettiExpressions) { .first = EXPR_NONE, .last = EXPR_NONE };

  // Captured generated includes contribute normalized AST, not runtime slots.
  if (parser->capture != NULL) {
    MacroNode *raw = NULL;
    bool success = copy_confetti_macro_node(translator, index, 0, &raw);
    if (success) success = emit_macro_node(
      parser,
      raw,
      source_macro_bindings(parser),
      parser->active_macro,
      result
    );
    free_macro_nodes(&parser->interpreter->memory, raw);
    return success;
  }

  if (node->kind == MACRO_NODE_SYNTAX_ERROR)
    return parser_fail(parser, syntax->texts[node->data].data);

  if (node->kind == EXPR_LIST) {
    const ExpressionAllocation *head = syntax_text(syntax, node->first_child, EXPR_NAME);
    const char *name = head != NULL ? head->data : "";

    uint32_t first =
      node->first_child == EXPR_NONE
        ? EXPR_NONE
        : syntax->expressions[node->first_child].next;

    // Detect effects by the normalized list head, never by the native
    // directive that happened to contain it. For example `42 == expand-macro
    // "answer"` and `expand-macro "answer" == 42` reach this same branch.
    // `descend` emits a parse-time value; `macro-get-arg` substitutes raw
    // argument syntax. `expr-get` substitutes a selected AST child, while
    // `expr-flatten-seq` substitutes a structurally flattened AST.
    // Internal functions remain ordinary runtime calls.
    ParseNativeCapability capability = parse_native_capability(name);
    if (
      (capability == PARSE_NATIVE_STRUCTURAL || capability == PARSE_NATIVE_BOTH) &&
      parse_time_kind(parser, source_macro_bindings(parser), name) != SYM_NATIVE_FUNCTION
    ) return parser_fail(parser, "Attempt to call a non-function parse-time binding");
    bool descend = strcmp(name, "descend") == 0;
    if (
      strcmp(name, "macro") == 0 ||
      strcmp(name, "instruction") == 0 ||
      strcmp(name, "define") == 0 ||
      strcmp(name, "local-define") == 0 ||
      strcmp(name, "define-reduced") == 0 ||
      strcmp(name, "local-define-reduced") == 0 ||
      strcmp(name, "undefine") == 0 ||
      strcmp(name, "error") == 0 ||
      strcmp(name, "error-poly") == 0 ||
      strcmp(name, "macro-assert") == 0 ||
      strcmp(name, "macro-defer") == 0 ||
      strcmp(name, "macro-if") == 0 ||
      strcmp(name, "macro-repeat") == 0 ||
      strcmp(name, "macro-while") == 0 ||
      strcmp(name, "macro-get-arg") == 0 ||
      strcmp(name, "macro-splice") == 0 ||
      strcmp(name, "expr-get") == 0 ||
      strcmp(name, "expr-flatten-seq") == 0 ||
      descend ||
      strcmp(name, "expand") == 0 ||
      strcmp(name, "expand-from") == 0 ||
      strcmp(name, "expand-macro") == 0
    ) {
      if (
        strcmp(name, "expand-macro") == 0 ||
        strcmp(name, "expand") == 0 ||
        strcmp(name, "expand-from") == 0 ||
        descend
      ) parser->has_source_expressions = true;
      MacroNode *raw = NULL;
      bool success = copy_confetti_macro_node(translator, index, 0, &raw);
      if (success) success = emit_macro_node(
        parser,
        raw,
        source_macro_bindings(parser),
        parser->active_macro,
        result
      );
      free_macro_nodes(&translator->interpreter->memory, raw);
      return success;
    }
    if (strcmp(name, "include") == 0 && parser->includes != NULL) {
      MacroNode *raw = NULL;
      bool success = copy_confetti_macro_node(translator, index, 0, &raw);
      if (success) success = emit_macro_node(
        parser,
        raw,
        source_macro_bindings(parser),
        parser->active_macro,
        result
      );
      free_macro_nodes(&translator->interpreter->memory, raw);
      return success;
    }
    bool defined_case = strcmp(name, "when-defined") == 0;
    bool conditional = defined_case || strcmp(name, "when-not-defined") == 0;
    if (conditional || strcmp(name, "seq") == 0) {
      uint32_t body = first;
      if (conditional) {
        bool preserve = parser->definitions->preserve_retired;
        MacroNode *checkpoint = parser->macros->temporary_syntax;
        MacroNode *raw = NULL;
        MacroLiteral literal = {0};
        bool valid = first == EXPR_NONE || copy_confetti_macro_node(translator, first, 0, &raw);
        if (valid) valid = resolve_directive_string(
          parser,
          raw,
          source_macro_bindings(parser),
          "Parse-time condition expects a parse-time string flag name",
          "Parse-time flag name must be nonempty and contain no null bytes",
          &literal
        );
        uint32_t kind =
          valid
            ? parse_time_kind(parser, source_macro_bindings(parser), literal.node.text)
            : SYM_EMPTY;
        bool selected = valid && ((kind != SYM_EMPTY) == defined_case);
        clean_macro_literal(&translator->interpreter->memory, &literal);
        free_macro_nodes(&translator->interpreter->memory, raw);
        release_macro_temporaries(parser, checkpoint, preserve);
        if (!valid) return false;
        if (!selected) return true;
        // A conditional’s first argument is its flag, not part of the body.
        body = syntax->expressions[first].next;
      }

      // Emit each child directly, preserving its source location and the
      // order of parse-time effects. The wrapper itself occupies no slot
      // and does not affect the top-level `include-once` placement rule.
      if (parser->depth >= (PARSER_MAX_DEPTH - parser->splice_depth))
        return parser_fail(parser, "Maximum nesting depth exceeded");
      parser->splice_depth++;
      bool success = true;
      for (
        uint32_t child = body;
        child != EXPR_NONE;
        child = syntax->expressions[child].next
      ) {
        ConfettiExpressions added;
        if (!emit_confetti_syntax(translator, child, &added)) {
          success = false;
          break;
        }
        append_expressions(parser->interpreter, result, added);
      }
      parser->splice_depth--;
      return success;
    }
    if (parser->depth >= (PARSER_MAX_DEPTH - parser->splice_depth))
      return parser_fail(parser, "Maximum nesting depth exceeded");
  }

  // Ordinary (non-template) targets need no macro binding lookup. Unwrap the
  // name and emit it as a string directly, without allocating a runtime node
  // for the private wrapper or its name child.
  uint32_t kind = node->kind == MACRO_NODE_RAW_LIST ? EXPR_LIST : node->kind;
  if (kind == MACRO_NODE_QUOTED_NAME) {
    node = &syntax->expressions[node->first_child];
    kind = EXPR_STRING;
  }

  // Emit an ordinary normalized node directly, without copying it to a
  // MacroNode or reserving runtime slots for its unexpanded arguments.
  parser->has_source_expressions = true;
  uint32_t runtime = EXPR_NONE;
  if (!new_expression(parser, kind, &runtime)) return false;
  Interpreter *interpreter = parser->interpreter;
  interpreter->storage.expressions[runtime].data = node->data;
  if (kind == EXPR_NAME || kind == EXPR_STRING) {
    const ExpressionAllocation *text = &syntax->texts[node->data];
    uint32_t allocation;
    if (!allocate_text(parser, text->data, text->length, &allocation)) return false;
    interpreter->storage.expressions[runtime].data = allocation;
  }
  if (interpreter->storage.expression_source_locations != NULL) {
    interpreter->storage.expression_source_locations[runtime] = site;
    if (
      parser->active_macro != NULL &&
      parser->active_macro->trace != NULL &&
      parser->includes != NULL &&
      parser->includes->registry != NULL &&
      !record_macro_expression_trace(parser, runtime, parser->active_macro->trace)
    ) return false;
  }
  *result = (ConfettiExpressions) { .first = runtime, .last = runtime };
  if (kind == EXPR_LIST) {
    if (parser->depth >= (PARSER_MAX_DEPTH - parser->splice_depth))
      return parser_fail(parser, "Maximum nesting depth exceeded");
    parser->depth++;
    ConfettiExpressions children = { .first = EXPR_NONE, .last = EXPR_NONE };
    for (
      uint32_t child = node->first_child;
      child != EXPR_NONE;
      child = syntax->expressions[child].next
    ) {
      ConfettiExpressions added;
      if (!emit_confetti_syntax(translator, child, &added)) {
        parser->depth--;
        return false;
      }
      append_expressions(interpreter, &children, added);
    }
    parser->depth--;
    // Recursive emission may have relocated the final expression table.
    interpreter->storage.expressions[runtime].first_child = children.first;
  }
  return true;
}

// Lower a complete logical sequence item into scratch indices. Neither this
// function nor its recursive calls can perform parse-time effects.
static bool translate_sequence_item(
  ConfettiTranslator *translator,
  const conf_directive *container,
  long *position,
  ConfettiExpressions *result
) {
  size_t offset = directive_offset(conf_get_directive(container, *position));
  if (translator->syntax_depth >= PARSER_MAX_DEPTH) {
    confetti_record_failure(translator, offset);
    snprintf(*translator->error, ERR_MSG_SIZE, "Maximum nesting depth exceeded");
    return false;
  }
  uint32_t expression = EXPR_NONE;
  translator->syntax_depth++;
  bool success = translate_sequence_item_one(translator, container, position, &expression);
  translator->syntax_depth--;
  if (success) *result = (ConfettiExpressions) { .first = expression, .last = expression };
  else confetti_record_failure(translator, offset);
  return success;
}

// Preserve the containing file’s path spelling. Resolve relative include names
// against the directory up to and including its last `/`, or against cwd for
// stdin and paths without a directory component.
static char* confetti_include_path(const ConfettiTranslator *translator, const char *name) {
  size_t name_length = strlen(name);
  size_t directory_length = 0;
  if (name[0] != '/' && translator->path != NULL) {
    const char *separator = strrchr(translator->path, '/');
    if (separator != NULL)
      directory_length = (size_t)(separator - translator->path) + 1;
  }
  if (name_length == SIZE_MAX || directory_length > SIZE_MAX - name_length - 1) return NULL;
  char *path = memory_allocate(
    include_memory(translator->parser),
    directory_length + name_length + 1
  );
  if (path == NULL) return NULL;
  if (directory_length != 0) memcpy(path, translator->path, directory_length);
  memcpy(path + directory_length, name, name_length + 1); // Include the terminating NUL.
  return path;
}

// Append the direct include site while unwinding a failed parse. Unlike
// evaluation include traces this works with source mapping disabled.
static void append_confetti_include_trace(
  ConfettiTranslator *translator,
  ExpressionSourceLocation site
) {
  ParseDiagnostic *diagnostic = translator->diagnostic;
  if (diagnostic == NULL || diagnostic->include_trace_truncated) return;
  size_t used = strlen(diagnostic->include_trace);
  int written = snprintf(
    diagnostic->include_trace + used,
    sizeof(diagnostic->include_trace) - used,
    "Included from %s:%" PRIu32 ":%" PRIu32 "\n",
    translator->path != NULL ? translator->path : "/dev/stdin",
    site.line,
    site.column
  );
  if (written < 0 || (size_t)written >= sizeof(diagnostic->include_trace) - used) {
    diagnostic->include_trace[used] = '\0';
    diagnostic->include_trace_truncated = true;
  }
}

static bool parse_include_file(
  Parser *parser,
  const char *name,
  size_t include_position,
  size_t include_line,
  size_t include_column,
  ParsedExpressions *result
) {
  ConfettiTranslator parent = {
    .interpreter = parser->interpreter,
    .source = parser->source,
    .source_length = parser->length,
    .path = parser->path,
    .source_id = parser->source_id,
    .parser = parser,
    .diagnostic = parser->diagnostic,
    .error = parser->error,
    .location_scan_line = 1,
    .location_scan_column = 1,
  };
  ConfettiTranslator *translator = &parent;
  size_t offset = include_position;
  ExpressionSourceLocation site = {
    .source_id = parser->source_id,
    .byte_offset = (uint32_t)include_position,
    .line = (uint32_t)include_line,
    .column = (uint32_t)include_column,
  };
  char *path = confetti_include_path(translator, name);
  if (path == NULL) return parser_fail(parser, "Unable to allocate include path");

  char message[ERR_MSG_SIZE] = {'\0'};
  FILE *file = fopen(path, "rb");
  if (file == NULL) {
    snprintf(message, sizeof(message), "Unable to open include “%s”", path);
    goto fail;
  }

  struct stat info = {0};
  if (fstat(fileno(file), &info) != 0) {
    snprintf(message, sizeof(message), "Unable to inspect include “%s”", path);
    goto close_fail;
  }
  // Check opted-in identities before active-cycle detection, including aliases.
  for (
    const IncludeOnceEntry *entry = *parser->include_once_entries;
    entry != NULL;
    entry = entry->next
  ) {
    if (entry->device == info.st_dev && entry->inode == info.st_ino) {
      fclose(file);
      memory_shred(include_memory(parser), path, strlen(path) + 1u); // +1 to include `\0`
      memory_deallocate(include_memory(parser), path);
      *result = (ParsedExpressions) { .first = EXPR_NONE, .last = EXPR_NONE };
      return true;
    }
  }
  for (
    const IncludeFrame *frame = parser->includes->active;
    frame != NULL;
    frame = frame->previous
  ) {
    if (frame->device == info.st_dev && frame->inode == info.st_ino) {
      snprintf(message, sizeof(message), "Circular include: “%s”", path);
      goto close_fail;
    }
  }

  // Confetti's parser needs a NUL-terminated buffer. Reserve an extra byte;
  // the source itself must be strictly shorter than SOURCE_CAPACITY.
  char *source = memory_allocate(include_memory(parser), SOURCE_CAPACITY + 1);
  if (source == NULL) {
    snprintf(message, sizeof(message), "Unable to allocate include source buffer");
    goto close_fail;
  }
  size_t length = fread(source, 1, SOURCE_CAPACITY, file);
  if (ferror(file)) {
    snprintf(message, sizeof(message), "Unable to read include “%s”", path);
    goto source_fail;
  }
  if (length >= SOURCE_CAPACITY) {
    snprintf(message, sizeof(message), "Include exceeds Confetti source capacity: “%s”", path);
    goto source_fail;
  }
  if (memchr(source, '\0', length) != NULL) {
    snprintf(message, sizeof(message), "Include contains a NUL byte: “%s”", path);
    goto source_fail;
  }
  source[length] = '\0';
  fclose(file);

  bool retain = translator->interpreter->storage.expression_source_locations != NULL;
  uint32_t source_id = 0;
  if (retain) {
    // Initialize the unused tail before transferring ownership. The registry
    // records the entire allocation size for final wiping and storage reporting.
    memory_initialize(include_memory(parser), source + length, (SOURCE_CAPACITY + 1u) - length);
    if (
      parser->includes->registry == NULL ||
      !register_owned_source_file_sized(
        parser->includes->registry,
        path,
        source,
        length,
        SOURCE_CAPACITY + 1u, // +1 for the terminating NUL.
        &source_id
      )
    ) {
      snprintf(message, sizeof(message), "Unable to register include source “%s”", path);
      goto buffer_fail;
    }
    // This source occurrence now belongs to the registry, including failures.
    if (!set_source_include_location(parser->includes->registry, source_id, site)) {
      snprintf(*translator->error, ERR_MSG_SIZE, "Unable to record include source location");
      confetti_record_failure(translator, offset);
      return false;
    }
  }

  IncludeFrame frame = {
    .device = info.st_dev,
    .inode = info.st_ino,
    .previous = parser->includes->active,
  };
  IncludeContext includes = {
    .registry = parser->includes->registry,
    .active = &frame,
  };
  Parser child_parser = *parser;
  child_parser.source = source;
  child_parser.length = length;
  child_parser.path = path;
  child_parser.source_id = source_id;
  child_parser.is_included = true;
  child_parser.includes = &includes;
  child_parser.file_base_depth = parser->depth;
  child_parser.has_source_expressions = false;
  child_parser.splice_depth = 0;
  child_parser.position = 0;
  child_parser.line = 1;
  child_parser.column = 1;
  ConfettiTranslator included = {
    .interpreter = translator->interpreter,
    .source = source,
    .source_length = length,
    .path = path,
    .source_id = source_id,
    .parser = &child_parser,
    .diagnostic = translator->diagnostic,
    .error = translator->error,
    .location_scan_line = 1,
    .location_scan_column = 1,
  };
  bool success = translate_confetti_unit(&included, result);
  if (!success) append_confetti_include_trace(translator, site);

  if (!retain) {
    memory_shred(include_memory(parser), source, SOURCE_CAPACITY + 1u);
    memory_deallocate(include_memory(parser), source);
    memory_shred(include_memory(parser), path, strlen(path) + 1);
    memory_deallocate(include_memory(parser), path);
  }
  return success;

  source_fail:
    memory_shred(include_memory(parser), source, SOURCE_CAPACITY + 1u);
    memory_deallocate(include_memory(parser), source);
    goto close_fail;

  close_fail:
    fclose(file);
    goto fail;

  buffer_fail:
    memory_shred(include_memory(parser), source, SOURCE_CAPACITY + 1u);
    memory_deallocate(include_memory(parser), source);
    goto fail;

  fail:
    snprintf(*translator->error, ERR_MSG_SIZE, "%s", message);
    confetti_record_failure(translator, offset);
    memory_shred(include_memory(parser), path, strlen(path) + 1);
    memory_deallocate(include_memory(parser), path);
    return false;
}

// Confetti supplies the original allocation size when releasing memory via
// its allocator callback. Wipe its parser buffers without modifying the
// dependency or making assumptions about its internal data structures.
static void* allocate_confetti_memory(void *user_data, void *data, size_t size) {
  const MemoryState *memory = user_data;
  if (data == NULL) return memory_allocate(memory, size);
  memory_shred(memory, data, size);
  memory_deallocate(memory, data);
  return NULL;
}

// Parse one Confetti source and append its translated expressions to the
// same shared Lispico tables. Only the outer public entry point cleans them.
static bool translate_confetti_unit(
  ConfettiTranslator *translator,
  ConfettiExpressions *result
) {
  *result = (ConfettiExpressions) { .first = EXPR_NONE, .last = EXPR_NONE };
  conf_error error = {0};
  const conf_options options = {
    .allocator = allocate_confetti_memory,
    .user_data = &translator->interpreter->memory,
  };
  conf_unit *unit = conf_parse(translator->source, &options, &error);
  if (unit == NULL) {
    snprintf(
      *translator->error,
      ERR_MSG_SIZE,
      "Confetti parse error at byte %zu: %s",
      error.where,
      error.description
    );
    confetti_record_failure(translator, error.where);
    return false;
  }

  const conf_directive *root = conf_get_root(unit);
  long count = conf_get_directive_count(root);
  ConfettiSyntax syntax = {0};
  translator->syntax = &syntax;
  bool success = true;
  for (long i = 0; i < count;) {
    ConfettiExpressions normalized = { .first = EXPR_NONE, .last = EXPR_NONE };
    ConfettiExpressions emitted = { .first = EXPR_NONE, .last = EXPR_NONE };
    if (
      !translate_sequence_item(translator, root, &i, &normalized) ||
      !emit_confetti_syntax(translator, normalized.first, &emitted)
    ) {
      success = false;
      break;
    }
    append_expressions(translator->interpreter, result, emitted);
    reset_confetti_syntax(&translator->interpreter->memory, &syntax);
  }
  clean_confetti_syntax(&translator->interpreter->memory, &syntax);
  translator->syntax = NULL;
  conf_free(unit);
  return success;
}

static bool parse_confetti_source_impl(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  const ParseTimeDefinition *definitions,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE],
  ParseDiagnostic *diagnostic,
  bool with_includes
) {
  if (error == NULL) return false;
  (*error)[0] = '\0';
  if (diagnostic != NULL) *diagnostic = (ParseDiagnostic) {0};
  if (metadata != NULL) free_program_metadata(metadata);
  if (interpreter == NULL || !interpreter->configured || source == NULL) {
    snprintf(*error, ERR_MSG_SIZE, "Interpreter or source is not initialized");
    return false;
  }
  if (registry != NULL)
    registry->memory.shredding_disabled = interpreter->memory.shredding_disabled;
  clean_expressions(interpreter);
  if (registry != NULL) reset_macro_expansion_traces(registry);
  if (memchr(source, '\0', length) != NULL) {
    snprintf(*error, ERR_MSG_SIZE, "Source contains a NUL byte");
    return false;
  }
  if (
    with_includes &&
    interpreter->storage.expression_source_locations != NULL &&
    get_source_file(registry, 0) == NULL
  ) {
    snprintf(*error, ERR_MSG_SIZE, "Main source is not registered for source mapping");
    return false;
  }

  const char *path = source_path;
  if (path != NULL && strcmp(path, "/dev/stdin") == 0) path = NULL;
  IncludeFrame root_frame = {0};
  IncludeContext includes = { .registry = registry };
  struct stat info = {0};
  if (with_includes && source_path != NULL && stat(source_path, &info) == 0) {
    root_frame = (IncludeFrame) { .device = info.st_dev, .inode = info.st_ino };
    includes.active = &root_frame;
  }
  ProgramMetadata collected = { .memory = interpreter->memory };
  MacroContext macros = {0};
  ParseTimeDefinitionContext flags = { .host = definitions };
  IncludeOnceEntry *include_once_entries = NULL;
  Parser parser = {
    .interpreter = interpreter,
    .syntax_renderer = EXPRESSION_RENDER_CONFETTI,
    .source = source,
    .length = length,
    .path = path,
    .includes = with_includes ? &includes : NULL,
    .metadata = &collected,
    .macros = &macros,
    .definitions = &flags,
    .include_once_entries = &include_once_entries,
    .line = 1,
    .column = 1,
    .diagnostic = diagnostic,
    .error = error,
  };
  ConfettiTranslator translator = {
    .interpreter = interpreter,
    .source = source,
    .source_length = length,
    .path = path,
    .parser = &parser,
    .diagnostic = diagnostic,
    .error = error,
    .location_scan_line = 1,
    .location_scan_column = 1,
  };
  ConfettiExpressions expressions = { .first = EXPR_NONE, .last = EXPR_NONE };
  bool success = translate_confetti_unit(&translator, &expressions);
  while (include_once_entries != NULL) {
    IncludeOnceEntry *next = include_once_entries->next;
    memory_shred(&interpreter->memory, include_once_entries, sizeof(*include_once_entries));
    memory_deallocate(&interpreter->memory, include_once_entries);
    include_once_entries = next;
  }
  free_macro_context(&interpreter->memory, &macros);
  free_source_definitions(&interpreter->memory, &flags);
  if (!success) {
    clean_expressions(interpreter);
    free_program_metadata(&collected);
    if (registry != NULL) reset_macro_expansion_traces(registry);
    return false;
  }
  if (metadata != NULL) *metadata = collected;
  else free_program_metadata(&collected);
  return true;
}

bool parse_confetti_source(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  char (*error)[ERR_MSG_SIZE]
) {
  return parse_confetti_source_with_definitions(
    interpreter,
    source,
    length,
    NULL,
    NULL,
    error
  );
}

bool parse_confetti_source_with_metadata(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE]
) {
  return parse_confetti_source_with_definitions(
    interpreter,
    source,
    length,
    NULL,
    metadata,
    error
  );
}

bool parse_confetti_source_with_definitions(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const ParseTimeDefinition *definitions,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE]
) {
  return parse_confetti_source_impl(
    interpreter,
    source,
    length,
    NULL,
    NULL,
    definitions,
    metadata,
    error,
    NULL,
    false
  );
}

bool parse_confetti_source_with_includes(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  char (*error)[ERR_MSG_SIZE]
) {
  return parse_confetti_source_with_includes_diagnostic(
    interpreter,
    source,
    length,
    source_path,
    registry,
    error,
    NULL
  );
}

bool parse_confetti_source_with_includes_diagnostic(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  char (*error)[ERR_MSG_SIZE],
  ParseDiagnostic *diagnostic
) {
  return parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    interpreter,
    source,
    length,
    source_path,
    registry,
    NULL,
    NULL,
    error,
    diagnostic
  );
}

bool parse_confetti_source_with_includes_diagnostic_metadata(
  Interpreter *interpreter,
  const char *source,
  size_t length,
  const char *source_path,
  SourceRegistry *registry,
  ProgramMetadata *metadata,
  char (*error)[ERR_MSG_SIZE],
  ParseDiagnostic *diagnostic
) {
  return parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    interpreter,
    source,
    length,
    source_path,
    registry,
    NULL,
    metadata,
    error,
    diagnostic
  );
}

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
) {
  return parse_confetti_source_impl(
    interpreter,
    source,
    length,
    source_path,
    registry,
    definitions,
    metadata,
    error,
    diagnostic,
    true
  );
}
