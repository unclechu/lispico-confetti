#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../lispico/src/evaluate.h"
#include "../../lispico/src/storage.h"
#include "../../src/confetti-translate.h"

#include "../../lispico/src/stdlib-bitwise-extras.h"

// The extras are a host opt-in, unlike core standard-library functions.
static void register_bitwise_extras(EvalSettingsInterface *interface) {
  Interpreter *interpreter = interface->interpreter;
  const char *symbol_name;
  POPULATE_STDLIB_BITWISE_EXTRAS();
  return;

  symbol_define_fail:
    interface->report_failure(interface, "Unable to register bitwise extras");
    return;
}

// Compare exact numeric bits, including signed zero, subnormals and infinity.
static uint32_t numeric_bits(Value value, ExpressionKind *kind) {
  uint32_t bits = 0;
  switch (value.type) {
    case TYPE_U32:
      *kind = EXPR_U32;
      return value.as.u32;
    case TYPE_I32:
      *kind = EXPR_I32;
      memcpy(&bits, &value.as.i32, sizeof(bits));
      return bits;
    case TYPE_F32:
      *kind = EXPR_F32;
      memcpy(&bits, &value.as.f32, sizeof(bits));
      return bits;
    default:
      assert(false);
      return 0;
  }
}

int main(void) {
  static Expression expressions[1024] = {0};
  static ExpressionAllocation allocations[1024] = {0};
  static Symbol symbols[512] = {0};
  static EvalRuntimeAllocation runtime[512] = {0};
  static uint32_t deferred[64] = {0};
  InterpreterStorage storage = {
    .expressions = expressions,
    .expression_capacity = 1024,
    .expression_allocations = allocations,
    .expression_allocation_capacity = 1024,
    .symbols = symbols,
    .symbol_capacity = 512,
    .runtime_allocations = runtime,
    .runtime_allocation_capacity = 512,
    .deferred_expression_indices = deferred,
    .deferred_expression_capacity = 64,
  };
  Interpreter interpreter = {0};
  assert(configure_interpreter_storage(&interpreter, &storage));

  // Core population alone deliberately does not register runtime extras.
  const char *optional = "bit-count 1";
  char optional_error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(&interpreter, optional, strlen(optional), &optional_error));
  assert(evaluate(&interpreter, NULL, NULL).kind != EVAL_OK);
  clean_evaluation(&interpreter);
  clean_symbols(&interpreter);
  clean_expressions(&interpreter);


  static const struct {
    const char *runtime;
    const char *parse_time;
    bool success;
  } cases[] = {
    // The integer type, exact representation and validation agree at both stages.
    { "bit-and 0xFF 0b1111 0o7", "descend {bit-and 0xFF 0b1111 0o7}", true },
    { "bit-and -1 -2", "descend {bit-and -1 -2}", true },
    { "bit-or 1 2 4 8", "descend {bit-or 1 2 4 8}", true },
    { "bit-or -8 -2", "descend {bit-or -8 -2}", true },
    { "bit-xor 1 2 3", "descend {bit-xor 1 2 3}", true },
    { "bit-xor -1 -2", "descend {bit-xor -1 -2}", true },
    { "bit-not 0", "descend {bit-not 0}", true },
    { "bit-not -1", "descend {bit-not -1}", true },
    { "bit-shl 1 31", "descend {bit-shl 1 31}", true },
    { "bit-shl -1 31", "descend {bit-shl -1 31}", true },
    { "bit-shl 0x80000000 1", "descend {bit-shl 0x80000000 1}", true },
    { "bit-shl 0xFFFFFFFF 0", "descend {bit-shl 0xFFFFFFFF 0}", true },
    { "bit-shr -8 1", "descend {bit-shr -8 1}", true },
    { "bit-shr 0xFFFFFFFF 31", "descend {bit-shr 0xFFFFFFFF 31}", true },
    { "bit-sar -8 1", "descend {bit-sar -8 1}", true },
    { "bit-sar -1 31", "descend {bit-sar -1 31}", true },
    { "bit-sar -1 0", "descend {bit-sar -1 0}", true },
    { "bit-rol 0x80000000 1", "descend {bit-rol 0x80000000 1}", true },
    { "bit-rol -1 0", "descend {bit-rol -1 0}", true },
    { "bit-ror 1 1", "descend {bit-ror 1 1}", true },
    { "bit-ror -2 31", "descend {bit-ror -2 31}", true },
    { "bit-ror 1 0", "descend {bit-ror 1 0}", true },
    { "bit-cast u32 -1", "descend {bit-cast u32 -1}", true },
    { "bit-cast i32 0xFFFFFFFF", "descend {bit-cast i32 0xFFFFFFFF}", true },
    { "bit-cast f32 0x3F800000", "descend {bit-cast f32 0x3F800000}", true },
    { "bit-cast u32 -0.0", "descend {bit-cast u32 -0.0}", true },
    { "bit-cast f32 0x7F812345", "descend {bit-cast f32 0x7F812345}", true },
    { "bit-cast f32 0xFF812345", "descend {bit-cast f32 0xFF812345}", true },
    { "bit-cast f32 0x7FC12345", "descend {bit-cast f32 0x7FC12345}", true },
    { "bit-cast f32 1", "descend {bit-cast f32 1}", true },
    { "bit-cast f32 0x80000000", "descend {bit-cast f32 0x80000000}", true },
    { "bit-cast u32 123", "descend {bit-cast u32 123}", true },
    { "bit-cast i32 -1", "descend {bit-cast i32 -1}", true },
    { "bit-cast f32 -0.0", "descend {bit-cast f32 -0.0}", true },
    { "bit-and", "descend {bit-and}", false },
    { "bit-and 1", "descend {bit-and 1}", false },
    { "bit-and -1 1", "descend {bit-and -1 1}", false },
    { "bit-or 1.0 2.0", "descend {bit-or 1.0 2.0}", false },
    { "bit-xor 1 \"x\"", "descend {bit-xor 1 \"x\"}", false },
    { "bit-not", "descend {bit-not}", false },
    { "bit-not 1 2", "descend {bit-not 1 2}", false },
    { "bit-not 1.0", "descend {bit-not 1.0}", false },
    { "bit-shl 1 32", "descend {bit-shl 1 32}", false },
    { "bit-shl 1 -1", "descend {bit-shl 1 -1}", false },
    { "bit-shr 1 1.0", "descend {bit-shr 1 1.0}", false },
    { "bit-sar 1 1", "descend {bit-sar 1 1}", false },
    { "bit-sar -1 32", "descend {bit-sar -1 32}", false },
    { "bit-rol 1 32", "descend {bit-rol 1 32}", false },
    { "bit-ror -1 -1", "descend {bit-ror -1 -1}", false },
    { "bit-cast", "descend {bit-cast}", false },
    { "bit-cast s 1", "descend {bit-cast s 1}", false },
    { "bit-cast 1 \"x\"", "descend {bit-cast 1 \"x\"}", false },
    { "bit-cast -1 1", "descend {bit-cast -1 1}", false },
    { "bit-cast 1 2 3", "descend {bit-cast 1 2 3}", false },
    { "host-endianness", "descend {host-endianness}", true },
    { "host-endianness 1", "descend {host-endianness 1}", false },
    { "bit-bswap 0x12345678", "descend {bit-bswap 0x12345678}", true },
    { "bit-bswap -128", "descend {bit-bswap -128}", true },
    { "bit-bswap", "descend {bit-bswap}", false },
    { "bit-bswap 1 2", "descend {bit-bswap 1 2}", false },
    { "bit-bswap 1.0", "descend {bit-bswap 1.0}", false },
    { "bit-bswap \"x\"", "descend {bit-bswap \"x\"}", false },
    { "bit-count 0", "descend {bit-count 0}", true },
    { "bit-count -1", "descend {bit-count -1}", true },
    { "bit-count 0xAAAAAAAA", "descend {bit-count 0xAAAAAAAA}", true },
    { "bit-clz 0", "descend {bit-clz 0}", true },
    { "bit-clz -1", "descend {bit-clz -1}", true },
    { "bit-clz 1", "descend {bit-clz 1}", true },
    { "bit-ctz 0", "descend {bit-ctz 0}", true },
    { "bit-ctz 0x80000000", "descend {bit-ctz 0x80000000}", true },
    { "bit-ctz -8", "descend {bit-ctz -8}", true },
    { "bit-test 8 3", "descend {bit-test 8 3}", true },
    { "bit-test 8 2", "descend {bit-test 8 2}", true },
    { "bit-test -1 31", "descend {bit-test -1 31}", true },
    { "bit-set 0 31", "descend {bit-set 0 31}", true },
    { "bit-set -2147483648 0", "descend {bit-set -2147483648 0}", true },
    { "bit-clear 0xFFFFFFFF 31", "descend {bit-clear 0xFFFFFFFF 31}", true },
    { "bit-clear -1 31", "descend {bit-clear -1 31}", true },
    { "bit-toggle 8 3", "descend {bit-toggle 8 3}", true },
    { "bit-toggle -1 31", "descend {bit-toggle -1 31}", true },
    { "bit-reverse 1", "descend {bit-reverse 1}", true },
    { "bit-reverse -2147483648", "descend {bit-reverse -2147483648}", true },
    { "bit-count 1.0", "descend {bit-count 1.0}", false },
    { "bit-clz", "descend {bit-clz}", false },
    { "bit-ctz 1 2", "descend {bit-ctz 1 2}", false },
    { "bit-test 1 32", "descend {bit-test 1 32}", false },
    { "bit-set 1 -1", "descend {bit-set 1 -1}", false },
    { "bit-clear 1 0.0", "descend {bit-clear 1 0.0}", false },
    { "bit-toggle 1 \"x\"", "descend {bit-toggle 1 \"x\"}", false },
    { "bit-reverse \"x\"", "descend {bit-reverse \"x\"}", false },
    // String queries emit numeric literals and preserve the runtime diagnostics.
    { "str-len \"\"", "descend {str-len \"\"}", true },
    { "str-size \"\"", "descend {str-size \"\"}", true },
    { "str-len \"abc\"", "descend {str-len \"abc\"}", true },
    { "str-size \"abc\"", "descend {str-size \"abc\"}", true },
    { "str-len \"a\\\\0bc\"", "descend {str-len \"a\\\\0bc\"}", true },
    { "str-size \"a\\\\0bc\"", "descend {str-size \"a\\\\0bc\"}", true },
    { "str-len \"\\\\0abc\"", "descend {str-len \"\\\\0abc\"}", true },
    { "str-size \"\\\\0abc\"", "descend {str-size \"\\\\0abc\"}", true },
    { "str-len \"é\"", "descend {str-len \"é\"}", true },
    { "str-size \"é\"", "descend {str-size \"é\"}", true },
    { "str-char \"A\"", "descend {str-char \"A\"}", true },
    { "str-char \"\\\\0\"", "descend {str-char \"\\\\0\"}", true },
    { "str-char \"a\\\\0b\" 1", "descend {str-char \"a\\\\0b\" 1}", true },
    { "str-char \"a\\\\0b\" 2", "descend {str-char \"a\\\\0b\" 2}", true },
    { "str-char \"é\" 0", "descend {str-char \"é\" 0}", true },
    { "str-char \"é\" 1", "descend {str-char \"é\" 1}", true },
    { "str-len", "descend {str-len}", false },
    { "str-size 1", "descend {str-size 1}", false },
    { "str-len \"a\" \"b\"", "descend {str-len \"a\" \"b\"}", false },
    { "str-size \"a\" \"b\" \"c\"", "descend {str-size \"a\" \"b\" \"c\"}", false },
    { "str-char", "descend {str-char}", false },
    { "str-char \"\"", "descend {str-char \"\"}", false },
    { "str-char \"AB\"", "descend {str-char \"AB\"}", false },
    { "str-char \"é\"", "descend {str-char \"é\"}", false },
    { "str-char \"A\" 1", "descend {str-char \"A\" 1}", false },
    { "str-char \"A\" -1", "descend {str-char \"A\" -1}", false },
    { "str-char \"A\" 0.0", "descend {str-char \"A\" 0.0}", false },
    { "str-char \"A\" \"0\"", "descend {str-char \"A\" \"0\"}", false },
    { "str-char 1 0", "descend {str-char 1 0}", false },
    { "str-char \"A\" 0 0", "descend {str-char \"A\" 0 0}", false },
    {
      "str-char {str \"a\" \"b\"; 0 + 1}",
      "descend {str-char {str \"a\" \"b\"; 0 + 1}}",
      true
    },
    {
      "str-len {str \"a\" \"b\"}",
      "descend {str-len {str \"a\" \"b\"}}",
      true
    },
    {
      "str-size {str \"a\" \"b\"}",
      "descend {str-size {str \"a\" \"b\"}}",
      true
    },
    // Shared eager boolean operations use the same numeric literal adapter.
    { "not 0", "descend {not 0}", true },
    { "not 12", "descend {not 12}", true },
    { "not -5", "descend {not -5}", true },
    { "not -0.0", "descend {not -0.0}", true },
    { "not 0.1", "descend {not 0.1}", true },
    { "not true", "descend {not true}", true },
    { "not false", "descend {not false}", true },
    { "xor", "descend {xor}", true },
    { "xor 0", "descend {xor 0}", true },
    { "xor 12", "descend {xor 12}", true },
    { "xor 12 21", "descend {xor 12 21}", true },
    { "xor 0.0 -0.5", "descend {xor 0.0 -0.5}", true },
    { "xor 12 -21 0.5", "descend {xor 12 -21 0.5}", true },
    { "xor 1 1 1 1", "descend {xor 1 1 1 1}", true },
    { "xor 1 1 1 1 1", "descend {xor 1 1 1 1 1}", true },
    { "not", "descend {not}", false },
    { "not 1 0", "descend {not 1 0}", false },
    { "not \"text\"", "descend {not \"text\"}", false },
    { "xor 1 1 \"text\"", "descend {xor 1 1 \"text\"}", false },
    { "not {not -7}", "descend {not {not -7}}", true },
    { "not {f32-max * 2.0}", "descend {not {f32-max * 2.0}}", true },
    { "xor 0 {f32-max * 2.0}", "descend {xor 0 {f32-max * 2.0}}", true },
    {
      "not {- {* f32-max 2.0; * f32-max 2.0}}",
      "descend {not {- {* f32-max 2.0; * f32-max 2.0}}}",
      true
    },
    { "pow {-7; descend {type i32 2}}", "descend {pow {-7; type i32 2}}", true },
    { "min 7", "descend {min 7}", true },
    { "max -7", "descend {max -7}", true },
    { "- 20 3 2", "descend {- 20 3 2}", true },
    { "/ 20 3 2", "descend {/ 20 3 2}", true },
    { "/ 20 2 0", "descend {/ 20 2 0}", false },
    { "+ 7 2", "descend {+ 7 2}", true },
    { "+ -7 -2", "descend {+ -7 -2}", true },
    { "+ 7.5 2.0", "descend {+ 7.5 2.0}", true },
    { "- 7 2", "descend {- 7 2}", true },
    { "- -7 -2", "descend {- -7 -2}", true },
    { "- 7.5 2.0", "descend {- 7.5 2.0}", true },
    { "* 7 2", "descend {* 7 2}", true },
    { "* -7 -2", "descend {* -7 -2}", true },
    { "* 7.5 2.0", "descend {* 7.5 2.0}", true },
    { "/ 7 2", "descend {/ 7 2}", true },
    { "/ -7 -2", "descend {/ -7 -2}", true },
    { "/ 7.5 2.0", "descend {/ 7.5 2.0}", true },
    { "div 7 2", "descend {div 7 2}", true },
    { "div -7 -2", "descend {div -7 -2}", true },
    { "div 7.5 2.0", "descend {div 7.5 2.0}", true },
    { "mod 7 2", "descend {mod 7 2}", true },
    { "mod -7 -2", "descend {mod -7 -2}", true },
    { "mod 7.5 2.0", "descend {mod 7.5 2.0}", true },
    { "min 7 2", "descend {min 7 2}", true },
    { "min -7 -2", "descend {min -7 -2}", true },
    { "min 7.5 2.0", "descend {min 7.5 2.0}", true },
    { "max 7 2", "descend {max 7 2}", true },
    { "max -7 -2", "descend {max -7 -2}", true },
    { "max 7.5 2.0", "descend {max 7.5 2.0}", true },
    { "pow 7 2", "descend {pow 7 2}", true },
    { "pow 7.5 2.0", "descend {pow 7.5 2.0}", true },
    { "floor 7", "descend {floor 7}", true },
    { "floor -7", "descend {floor -7}", true },
    { "floor -2.5", "descend {floor -2.5}", true },
    { "floor -0.0", "descend {floor -0.0}", true },
    { "ceiling 7", "descend {ceiling 7}", true },
    { "ceiling -7", "descend {ceiling -7}", true },
    { "ceiling -2.5", "descend {ceiling -2.5}", true },
    { "ceiling -0.0", "descend {ceiling -0.0}", true },
    { "round 7", "descend {round 7}", true },
    { "round -7", "descend {round -7}", true },
    { "round -2.5", "descend {round -2.5}", true },
    { "round -0.0", "descend {round -0.0}", true },
    { "trunc 7", "descend {trunc 7}", true },
    { "trunc -7", "descend {trunc -7}", true },
    { "trunc -2.5", "descend {trunc -2.5}", true },
    { "trunc -0.0", "descend {trunc -0.0}", true },
    { "abs 7", "descend {abs 7}", true },
    { "abs -7", "descend {abs -7}", true },
    { "abs -2.5", "descend {abs -2.5}", true },
    { "abs -0.0", "descend {abs -0.0}", true },
    { "sqrt 9.0", "descend {sqrt 9.0}", true },
    { "log e", "descend {log e}", true },
    { "log10 100.0", "descend {log10 100.0}", true },
    { "exp 1.0", "descend {exp 1.0}", true },
    { "sin pi", "descend {sin pi}", true },
    { "cos pi", "descend {cos pi}", true },
    { "tan 0.5", "descend {tan 0.5}", true },
    { "asin 0.5", "descend {asin 0.5}", true },
    { "acos 0.5", "descend {acos 0.5}", true },
    { "atan 0.5", "descend {atan 0.5}", true },
    { "atan2 1.0 -1.0", "descend {atan2 1.0 -1.0}", true },
    { "hypot 3.0 4.0", "descend {hypot 3.0 4.0}", true },
    { "clamp 7 2 5", "descend {clamp 7 2 5}", true },
    { "clamp -7 -5 -2", "descend {clamp -7 -5 -2}", true },
    { "clamp 7.5 2.0 5.0", "descend {clamp 7.5 2.0 5.0}", true },
    { "+ u32-max 1", "descend {+ u32-max 1}", true },
    { "- 0 1", "descend {- 0 1}", true },
    { "* u32-max 2", "descend {* u32-max 2}", true },
    { "mod i32-min -1", "descend {mod i32-min -1}", true },
    { "pow 2 31", "descend {pow 2 31}", true },
    { "pow {id i32-min; descend {type i32 1}}", "descend {pow {id i32-min; type i32 1}}", true },
    { "* f32-max 2.0", "descend {* f32-max 2.0}", true },
    { "mod {* f32-max 2.0; 2.0}", "descend {mod {* f32-max 2.0; 2.0}}", true },
    { "floor {* f32-max 2.0}", "descend {floor {* f32-max 2.0}}", true },
    { "min -0.0 0.0", "descend {min -0.0 0.0}", true },
    { "max 0.0 -0.0", "descend {max 0.0 -0.0}", true },
    { "/ f32-true-min 2.0", "descend {/ f32-true-min 2.0}", true },
    { "+ 1 2 3 4", "descend {+ 1 2 3 4}", true },
    { "div 20.0 3.0 2.0", "descend {div 20.0 3.0 2.0}", true },
    { "+", "descend {+}", false },
    { "+ 1", "descend {+ 1}", false },
    { "+ 1 2.0", "descend {+ 1 2.0}", false },
    { "+ {id i32-max; descend {type i32 1}}", "descend {+ {id i32-max; type i32 1}}", false },
    { "- {id i32-min; descend {type i32 1}}", "descend {- {id i32-min; type i32 1}}", false },
    { "* i32-min -2", "descend {* i32-min -2}", false },
    { "/ i32-min -1", "descend {/ i32-min -1}", false },
    { "/ 1 0", "descend {/ 1 0}", false },
    { "div 1.0 0.0", "descend {div 1.0 0.0}", false },
    { "mod 1 0", "descend {mod 1 0}", false },
    { "pow 2 32", "descend {pow 2 32}", false },
    { "pow -2 -1", "descend {pow -2 -1}", false },
    { "pow f32-max 2.0", "descend {pow f32-max 2.0}", false },
    { "abs i32-min", "descend {abs i32-min}", false },
    { "clamp 1 3 2", "descend {clamp 1 3 2}", false },
    { "min", "descend {min}", false },
    { "max 1 2.0", "descend {max 1 2.0}", false },
    { "sqrt -1.0", "descend {sqrt -1.0}", false },
    { "sqrt 4", "descend {sqrt 4}", false },
    { "log 0.0", "descend {log 0.0}", false },
    { "log10 -1.0", "descend {log10 -1.0}", false },
    { "exp 1000.0", "descend {exp 1000.0}", false },
    { "asin 2.0", "descend {asin 2.0}", false },
    { "acos -2.0", "descend {acos -2.0}", false },
    { "atan2 1 2", "descend {atan2 1 2}", false },
    { "hypot 1.0 2", "descend {hypot 1.0 2}", false },
    { "sin 1.0 2.0", "descend {sin 1.0 2.0}", false },
    { "floor \"text\"", "descend {floor \"text\"}", false },
    { "mod \"text\" \"text\"", "descend {mod \"text\" \"text\"}", false },
    { "abs {* f32-max 2.0}", "descend {abs {* f32-max 2.0}}", false },
    { "min {* f32-max 2.0; 0.0}", "descend {min {* f32-max 2.0; 0.0}}", false },
    { "id pi", "descend pi", true },
    { "id e", "descend e", true },
    { "id u32-min", "descend u32-min", true },
    { "id u32-max", "descend u32-max", true },
    { "id i32-min", "descend i32-min", true },
    { "id i32-max", "descend i32-max", true },
    { "id f32-min", "descend f32-min", true },
    { "id f32-max", "descend f32-max", true },
    { "id f32-min-positive", "descend f32-min-positive", true },
    { "id f32-true-min", "descend f32-true-min", true },
    { "id f32-epsilon", "descend f32-epsilon", true },
  };

  for (size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++) {
    char error[ERR_MSG_SIZE] = {0};
    const char *source = cases[i].runtime;
    if (!parse_confetti_source(&interpreter, source, strlen(source), &error)) {
      fprintf(stderr, "Runtime source %s: %s\n", source, error);
      assert(false);
    }
    EvalOutcome outcome = evaluate(&interpreter, register_bitwise_extras, NULL);
    if ((outcome.kind == EVAL_OK) != cases[i].success) {
      fprintf(stderr, "Unexpected runtime outcome: %s\n", source);
      assert(false);
    }
    clean_evaluation(&interpreter);
    clean_symbols(&interpreter);
    clean_expressions(&interpreter);

    // Parsing the equivalent restricted expression must not change the
    // evaluation outcome. Failures must report exactly the runtime message.
    source = cases[i].parse_time;
    ProgramMetadata metadata = {0};
    ParseDiagnostic diagnostic = {0};
    EvalOutcome before_parse = interpreter.eval_outcome;
    bool success = parse_confetti_source_with_includes_diagnostic_metadata_definitions(
      &interpreter,
      source,
      strlen(source),
      NULL,
      NULL,
      NULL,
      &metadata,
      &error,
      &diagnostic
    );
    assert(interpreter.eval_outcome.kind == before_parse.kind);
    if (success != cases[i].success) {
      fprintf(stderr, "Unexpected parse outcome for %s: %s\n", source, error);
      assert(false);
    }
    if (success) {
      assert(outcome.result.kind == SYM_VARIABLE);
      ExpressionKind kind = 0;
      uint32_t bits = numeric_bits(outcome.result.as.value, &kind);
      assert(interpreter.expression_count == 1);
      assert(interpreter.expression_allocation_count == 0);
      assert(expressions[0].kind == kind);
      assert(expressions[0].data == bits);
      assert(expressions[0].first_child == EXPR_NONE);
      assert(expressions[0].next == EXPR_NONE);
    } else {
      if (strcmp(error, outcome.as.fail_msg) != 0) {
        fprintf(
          stderr,
          "Different diagnostic for %s: %s / %s\n",
          source,
          error,
          outcome.as.fail_msg
        );
        assert(false);
      }
      assert(diagnostic.has_location);
      assert(interpreter.expression_count == 0);
      assert(interpreter.expression_allocation_count == 0);
    }
    free_program_metadata(&metadata);
    clean_expressions(&interpreter);
  }

  // A restricted sum can exceed the runtime native-call argument capacity.
  const char *large =
    "descend {+ 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 "
    "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1}";
  char error[ERR_MSG_SIZE] = {0};
  assert(parse_confetti_source(&interpreter, large, strlen(large), &error));
  assert(interpreter.expression_count == 1);
  assert(expressions[0].kind == EXPR_U32);
  assert(expressions[0].data == 40);
  clean_expressions(&interpreter);

  // An odd number of truthy operands beyond the runtime argument capacity.
  const char *large_xor =
    "descend {xor 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 "
    "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1}";
  assert(parse_confetti_source(&interpreter, large_xor, strlen(large_xor), &error));
  assert(interpreter.expression_count == 1);
  assert(expressions[0].kind == EXPR_U32);
  assert(expressions[0].data == 1);
  clean_expressions(&interpreter);

  // Host-provided values override the shared defaults without changing
  // the runtime constants or the caller’s borrowed definition storage.
  ParseTimeDefinition host = {
    .name = "pi",
    .value = { .kind = EXPR_U32, .data = 42u },
  };
  const char *overridden = "descend {pi + 1}";
  ProgramMetadata metadata = {0};
  ParseDiagnostic diagnostic = {0};
  assert(parse_confetti_source_with_includes_diagnostic_metadata_definitions(
    &interpreter,
    overridden,
    strlen(overridden),
    NULL,
    NULL,
    &host,
    &metadata,
    &error,
    &diagnostic
  ));
  assert(interpreter.expression_count == 1);
  assert(expressions[0].kind == EXPR_U32);
  assert(expressions[0].data == 43);
  assert(host.value.kind == EXPR_U32 && host.value.data == 42u);
  free_program_metadata(&metadata);
  clean_expressions(&interpreter);

  const char *restored = "descend pi";
  assert(parse_confetti_source(&interpreter, restored, strlen(restored), &error));
  assert(expressions[0].kind == EXPR_F32);
  clean_expressions(&interpreter);

  printf("Numeric parity: %zu cases passed\n", sizeof(cases) / sizeof(cases[0]));
  return 0;
}
