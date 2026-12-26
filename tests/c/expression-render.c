#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/expression-render.h"
#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"

#define PARSE parse_confetti_source_with_metadata
#define RENDERER EXPRESSION_RENDER_CONFETTI
#define SOURCE "define \"KEY\" \"custom\"\n" \
  "instruction {str \"include-\" \"once\"}\n" \
  "instruction {id KEY; type i32 123; descend {* f32-max 2.0}; \"A\\\\x00B\"}\n" \
  "instruction \"custom\" 2.0\n" \
  "instruction \"include-once\"\n" \
  "macro \"generate\" args n {\n" \
  "  macro-defer {99}\n" \
  "  macro-repeat n {descend {type i32 42}}\n" \
  "}\n" \
  "expand-macro \"generate\" 2\n" \
  "macro-if true {10 + {2 * 3}} else {error \"unreachable\"}\n" \
  "expr {descend {type name \"macro-if\"}; id true; 123}\n" \
  "macro \"select\" var-args {descend argc; macro-get-arg 1}\n" \
  "expand-macro \"select\" {0; 20 + 22}\n" \
  "expr {descend {type name \"macro-get-arg\"}; 0}\n" \
  "expr {descend {type name \"123\"}; 42}\n" \
  "descend {type name \"some name\"}\n" \
  "expr {}\n" \
  "\"A\\\\x4142\\\\n\\\\t\\\\r\\\\\\\"\\\\\\\\\"\n"
#define LONG_STRING_START "descend {str {\""
#define FRAGMENT_SEPARATOR "\"; \""
#define LONG_STRING_END "\"}}\n"
#define HEX_ESCAPE "\\\\x"
#define BAD_HEX_1 "\"\\\\x\""
#define BAD_HEX_2 "\"\\\\x4\""
#define BAD_HEX_3 "\"\\\\xGG\""
#define BAD_HEX_4 "\"\\\\x4G\""
#define BAD_INSTRUCTION "instruction \"bad\" {type name \"value\"}"

// The renderer must work without symbols or source locations.
#define TEST_CAPACITY 1024u

typedef struct {
  Interpreter interpreter;
  ProgramMetadata metadata;
  Expression expressions[TEST_CAPACITY];
  ExpressionAllocation allocations[TEST_CAPACITY];
  EvalRuntimeAllocation runtime[1];
  uint32_t deferred[1];
} TestProgram;

static void configure(TestProgram *program) {
  InterpreterStorage storage = {
    .expressions = program->expressions,
    .expression_capacity = TEST_CAPACITY,
    .expression_allocations = program->allocations,
    .expression_allocation_capacity = TEST_CAPACITY,
    .runtime_allocations = program->runtime,
    .runtime_allocation_capacity = 1,
    .deferred_expression_indices = program->deferred,
    .deferred_expression_capacity = 1,
  };
  assert(configure_interpreter_storage(&program->interpreter, &storage));
}

static void parse(TestProgram *program, const char *source) {
  char error[ERR_MSG_SIZE] = {0};
  if (!PARSE(
    &program->interpreter,
    source,
    strlen(source),
    &program->metadata,
    &error
  )) {
    fprintf(stderr, "%s\n%s\n", error, source);
    assert(false);
  }
}

static void compare_tree(
  const TestProgram *a,
  const TestProgram *b,
  uint32_t left,
  uint32_t right
) {
  while (left != EXPR_NONE && right != EXPR_NONE) {
    const Expression *x = &a->expressions[left];
    const Expression *y = &b->expressions[right];
    assert(x->kind == y->kind);
    if (x->kind == EXPR_LIST) {
      compare_tree(a, b, x->first_child, y->first_child);
    } else if (x->kind == EXPR_NAME || x->kind == EXPR_STRING) {
      const ExpressionAllocation *p = get_expression_allocation(&a->interpreter, x->data);
      const ExpressionAllocation *q = get_expression_allocation(&b->interpreter, y->data);
      assert(p != NULL && q != NULL);
      assert(p->length == q->length);
      assert(memcmp(p->data, q->data, p->length) == 0);
    } else {
      assert(x->data == y->data);
    }
    left = x->next;
    right = y->next;
  }
  assert(left == EXPR_NONE && right == EXPR_NONE);
}

static void compare_metadata(const ProgramMetadata *a, const ProgramMetadata *b) {
  assert(a->instructions_count == b->instructions_count);
  const ProgramInstruction *x = a->instructions;
  const ProgramInstruction *y = b->instructions;
  while (x != NULL && y != NULL) {
    assert(strcmp(x->name, y->name) == 0);
    assert(x->argc == y->argc);
    const ProgramMetadataArg *p = x->args;
    const ProgramMetadataArg *q = y->args;
    while (p != NULL && q != NULL) {
      assert(p->value.type == q->value.type);
      switch (p->value.type) {
        case TYPE_U32: assert(p->value.as.u32 == q->value.as.u32); break;
        case TYPE_I32: assert(p->value.as.i32 == q->value.as.i32); break;
        case TYPE_F32: {
          uint32_t u = 0;
          uint32_t v = 0;
          memcpy(&u, &p->value.as.f32, sizeof(u));
          memcpy(&v, &q->value.as.f32, sizeof(v));
          assert(u == v);
          break;
        }
        case TYPE_STRING:
          assert(p->value.as.string.length == q->value.as.string.length);
          assert(memcmp(
            p->value.as.string.data,
            q->value.as.string.data,
            p->value.as.string.length
          ) == 0);
          break;
        default: assert(false); break;
      }
      p = p->next;
      q = q->next;
    }
    assert(p == NULL && q == NULL);
    x = x->next;
    y = y->next;
  }
  assert(x == NULL && y == NULL);
}

static char* read_stream(FILE *stream) {
  assert(fflush(stream) == 0);
  long length = ftell(stream);
  assert(length >= 0);
  rewind(stream);
  char *result = malloc((size_t)length + 1u); // Include the terminating NUL.
  assert(result != NULL);
  assert(fread(result, 1, (size_t)length, stream) == (size_t)length);
  result[length] = '\0';
  return result;
}

static void round_trip(TestProgram *original, TestProgram *reparsed) {
  FILE *output = tmpfile();
  assert(output != NULL);
  char error[ERR_MSG_SIZE] = {0};
  // Rendering must not mutate even the interpreter’s evaluation state.
  unsigned char snapshot[sizeof(Interpreter)];
  memcpy(snapshot, &original->interpreter, sizeof(snapshot));
  assert(render_expressions(&original->interpreter, &original->metadata, RENDERER, output, &error));
  assert(memcmp(snapshot, &original->interpreter, sizeof(snapshot)) == 0);
  char *source = read_stream(output);
  assert(fclose(output) == 0);
  parse(reparsed, source);
  free(source);
  assert(original->interpreter.expression_count == reparsed->interpreter.expression_count);
  uint32_t root = original->interpreter.expression_count == 0 ? EXPR_NONE : 0u;
  compare_tree(original, reparsed, root, root);
  compare_metadata(&original->metadata, &reparsed->metadata);
}

// Both rendering paths must produce the same bytes for an ordinary tree,
// including reconstructed typed literals and escaped byte strings. The debug
// stream adds a final newline; the string value deliberately does not.
static void check_stringification(TestProgram *expanded, TestProgram *stringified) {
  static const char definition[] =
    "define \"AST\" {foo {42 + 2; \"A\\\\0B\\\\n\"; "
    "descend {type i32 42}; descend {bit-cast f32 0x7F800000}; "
    "descend {type name \"some name\"}}}\n";
  char source[1024] = {0};
  snprintf(source, sizeof(source), "%sexpand AST", definition);
  parse(expanded, source);
  FILE *output = tmpfile();
  assert(output != NULL);
  char error[ERR_MSG_SIZE] = {0};
  assert(render_expressions(&expanded->interpreter, NULL, RENDERER, output, &error));
  char *rendered = read_stream(output);
  assert(fclose(output) == 0);
  size_t length = strlen(rendered);
  assert(length != 0 && rendered[length - 1u] == '\n');
  length--; // Exclude the debug stream’s terminating newline.

  snprintf(source, sizeof(source), "%sdescend {stringify AST}", definition);
  parse(stringified, source);
  // Stringifying an AST must not reserve slots for the rendered tree itself.
  assert(stringified->interpreter.expression_count == 1u);
  assert(stringified->interpreter.expression_allocation_count == 1u);
  const Expression *literal = &stringified->expressions[0];
  assert(literal->kind == EXPR_STRING);
  const ExpressionAllocation *text = get_expression_allocation(
    &stringified->interpreter,
    literal->data
  );
  assert(text != NULL && text->length == length);
  assert(memcmp(text->data, rendered, length) == 0);

  // Show wraps the exact same rendered bytes, without allocating AST slots.
  snprintf(source, sizeof(source), "%sdescend {show AST}", definition);
  parse(stringified, source);
  assert(stringified->interpreter.expression_count == 1u);
  assert(stringified->interpreter.expression_allocation_count == 1u);
  literal = &stringified->expressions[0];
  assert(literal->kind == EXPR_STRING);
  text = get_expression_allocation(&stringified->interpreter, literal->data);
  // The prefix includes the opening parenthesis, but not the terminating NUL.
  const char prefix[] = "TYPE_EXPR(";
  size_t prefix_length = sizeof(prefix) - 1u;
  assert(text != NULL);
  assert(text->length == ((prefix_length + length) + 1u)); // +1 for the closing parenthesis.
  assert(memcmp(text->data, prefix, prefix_length) == 0);
  const char *shown = text->data;
  assert(memcmp(shown + prefix_length, rendered, length) == 0);
  assert(shown[prefix_length + length] == ')');
  free(rendered);
}

// Stringify splices the outer sequence. Reparse its contents and inspect the
// children directly so an ordinary list with the same spelling cannot pass.
static void check_nested_sequences(TestProgram *original, TestProgram *reparsed) {
  parse(
    original,
    "A := seq {\n"
    "  song seq { id a-minor; id a-minor }\n"
    "  foo 123 \"hello\" seq { seq {}; seq { synth A2 } }\n"
    "  foo seq {}\n"
    "  foo seq\n"
    "  foo \"seq\" { id a-minor }\n"
    "  foo { expr {id seq; id a-minor} }\n"
    "}\n"
    "B := seq {\n"
    "  song { seq { id a-minor; id a-minor } }\n"
    "  foo 123 \"hello\" { seq { seq {}; seq { synth A2 } } }\n"
    "  foo { seq {} }\n"
    "  foo { id seq }\n"
    "  foo \"seq\" a-minor\n"
    "  foo { expr {id seq; id a-minor} }\n"
    "}\n"
    "macro-assert {show A == {show B}}\n"
    "descend {stringify A}\n"
  );
  assert(original->interpreter.expression_count == 1u);
  const Expression *literal = &original->expressions[0];
  assert(literal->kind == EXPR_STRING);
  const ExpressionAllocation *text = get_expression_allocation(
    &original->interpreter,
    literal->data
  );
  assert(text != NULL);

  char source[2048];
  int length = snprintf(
    source,
    sizeof(source),
    "TREE := seq {\n%s\n}\n"
    "macro-assert {expr-size TREE == 6}\n"
    "entry := expr-get TREE 0\n"
    "macro-assert {expr-size entry == 2}\n"
    "macro-assert {stringify {expr-get entry 0} == \"song\"}\n"
    "items := expr-get entry 1\n"
    "macro-assert {expr-is-seq items}\n"
    "macro-assert {expr-size items == 2}\n"
    "macro-assert {stringify {expr-get items 1} == \"a-minor\"}\n"
    "nested := expr-get {expr-get TREE 1; 3}\n"
    "macro-assert {expr-is-seq nested}\n"
    "macro-assert {expr-is-seq {expr-get nested 0}}\n"
    "macro-assert {expr-size {expr-get nested 0} == 0}\n"
    "macro-assert {expr-is-seq {expr-get nested 1}}\n"
    "macro-assert {expr-is-seq {expr-get {expr-get TREE 2; 1}}}\n"
    "macro-assert {type-of {expr-get {expr-get TREE 3; 1}} == name}\n"
    "macro-assert {type-of {expr-get {expr-get TREE 4; 1}} == s}\n"
    "macro-assert {not {expr-is-seq {expr-get {expr-get TREE 5; 1}}}}\n"
    "42",
    (const char *)text->data
  );
  assert(length > 0 && (size_t)length < sizeof(source));
  parse(reparsed, source);
}

static void cleanup(TestProgram *program) {
  free_program_metadata(&program->metadata);
  clean_expressions(&program->interpreter);
}

int main(void) {
  static TestProgram original = {0};
  static TestProgram reparsed = {0};
  configure(&original);
  configure(&reparsed);
  parse(&original, "");
  round_trip(&original, &reparsed);
  check_stringification(&original, &reparsed);
  check_nested_sequences(&original, &reparsed);

  // Generate all 256 possible byte values, split into source literals. This
  // checks hexadecimal decoding, long strings and both escaping layers.
  FILE *input = tmpfile();
  assert(input != NULL);
  fputs(SOURCE, input);
  fputs(LONG_STRING_START, input);
  for (unsigned int i = 0; i < 256u; ++i) {
    if (i == 128u) fputs(FRAGMENT_SEPARATOR, input);
    fprintf(input, HEX_ESCAPE "%02X", i);
  }
  fputs(LONG_STRING_END, input);
  char *source = read_stream(input);
  assert(fclose(input) == 0);
  parse(&original, source);
  free(source);
  assert(original.metadata.instructions_count == 4);
  assert(original.metadata.instructions->next->args->value.type == TYPE_I32);
  assert(original.metadata.instructions->next->args->value.as.i32 == 123);
  // Check that the generated bytes were not already lost during initial parsing.
  const Expression *last = &original.expressions[0];
  while (last->next != EXPR_NONE) last = &original.expressions[last->next];
  assert(last->kind == EXPR_STRING);
  const ExpressionAllocation *bytes = get_expression_allocation(&original.interpreter, last->data);
  assert(bytes != NULL && bytes->length == 256u);
  for (unsigned int i = 0; i < 256u; ++i) assert(((unsigned char*)bytes->data)[i] == i);
  round_trip(&original, &reparsed);

  // Ordinary calls using internal or removed names must remain runtime ASTs.
  parse(&original, "type i32 1; get \"key\"; str \"x\"; is-defined \"key\"; macro-type 42");
  assert(original.expressions[0].kind == EXPR_LIST);
  round_trip(&original, &reparsed);

  // Exercise every exceptional float category, including arbitrary NaN bits.
  // These are host-constructed scalar payloads, not decimal reparsings.
  parse(&original, "0.0");
  static const uint32_t patterns[] = {
    0u, 0x80000000u, 1u, 0x80000001u, 0x007fffffu, 0x807fffffu,
    0x00800000u, 0x80800000u, 0x7f7fffffu, 0xff7fffffu, 0x3f800001u,
    0x7f800000u, 0xff800000u, 0x7fc12345u, 0xffc12345u,
    0x7f812345u, 0xff812345u, 0x7fffffffu, 0xffffffffu,
  };
  for (size_t i = 0; i < sizeof(patterns) / sizeof(*patterns); ++i) {
    original.expressions[0].data = patterns[i];
    round_trip(&original, &reparsed);
  }

  // Check metadata’s floating-point payloads independently of AST literals.
  parse(&original, "instruction \"bits\" {bit-cast f32 0x7F812345}\n");
  assert(original.metadata.instructions_count == 1);
  uint32_t bits = 0;
  memcpy(&bits, &original.metadata.instructions->args->value.as.f32, sizeof(bits));
  assert(bits == UINT32_C(0x7F812345));
  round_trip(&original, &reparsed);

  // Invalid hexadecimal escapes and name-valued metadata must fail atomically.
  static const char *const invalid[] = {
    BAD_HEX_1, BAD_HEX_2, BAD_HEX_3, BAD_HEX_4, BAD_INSTRUCTION,
  };
  for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    char error[ERR_MSG_SIZE] = {0};
    assert(!PARSE(
      &original.interpreter,
      invalid[i],
      strlen(invalid[i]),
      &original.metadata,
      &error
    ));
    assert(error[0] != '\0');
    assert(original.metadata.instructions_count == 0);
    assert(original.interpreter.expression_count == 0);
    assert(original.interpreter.expression_allocation_count == 0);
  }

  // A malformed host tree must fail rather than follow a cycle indefinitely.
  parse(&original, "1");
  original.expressions[0].next = 0;
  FILE *output = tmpfile();
  assert(output != NULL);
  char error[ERR_MSG_SIZE] = {0};
  assert(!render_expressions(&original.interpreter, NULL, RENDERER, output, &error));
  assert(error[0] != '\0');
  assert(fclose(output) == 0);
  original.expressions[0].next = EXPR_NONE;

  // Buffered output failures must be detected at the final flush.
  output = fopen("/dev/full", "w");
  if (output != NULL) {
    assert(!render_expressions(&original.interpreter, NULL, RENDERER, output, &error));
    fclose(output);
  }
  cleanup(&original);
  cleanup(&reparsed);
  puts("Expression rendering round trips passed");
  return 0;
}
