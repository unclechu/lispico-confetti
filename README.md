# Lispico Confetti

An alternative syntax for [Lispico](https://github.com/unclechu/lispico),
using [Confetti](https://github.com/hgs3/confetti) for parsing. Confetti’s
native directive and subdirective AST is translated into Lispico expressions and
evaluated by the original interpreter and standard library.

This frontend uses **Confetti’s native `{ … }` blocks exclusively** for nested
expressions. It does not enable Confetti’s parenthesized-expression extension,
and it does not tokenize or parse expression strings independently.

## Relationship to Lispico

Lispico Confetti is an alternative **frontend**, not another implementation
of Lispico’s runtime. Its standard library, value types, error behavior,
variable and array semantics, allocation limits, and memory management
(including manual garbage collection) come from Lispico itself.

**[Lispico](https://github.com/unclechu/lispico) is still in active
development.** Its features and behavior will continue to evolve. When this
project updates its pinned Lispico dependency, new runtime capabilities will
become available here too, although some may need additional translation rules.

For the complete feature set and runtime documentation, consult
**[Lispico’s README](https://github.com/unclechu/lispico#readme)**. This README
concentrates on expressing Lispico programs using Confetti syntax.

## Example programs

See [examples](examples) for smaller programs demonstrating
individual language features.

### Labyrinth

[Labyrinth](examples/games/labyrinth.confetti) is a fully playable terminal
game written entirely in Lispico Confetti. Find your way through a
procedurally generated labyrinth and reach the exit.

![Labyrinth — Intro screen](https://raw.githubusercontent.com/unclechu/lispico-confetti/2d38d6fc3f798d935bfdc076e79beebeaa24b82a/labyrinth-game/labyrinth-intro-screen-small.gif)

The game demonstrates how various features of the language can be combined
to build a complete interactive application:

- User-defined functions and macros.
- Extensive parse-time metaprogramming, including expression inspection
  and manipulation, macro expansion, loops, conditional code generation
  and evaluation of parse-time expressions.
- Modular program organization across multiple source files using
  `include` and `instruction "include-once"`.
- Host instructions for configuring interpreter storage capacity.
- Typed arrays, mutable strings and manually managed reusable buffers.
- Pseudorandom number generation and procedural labyrinth generation
  using randomized depth-first search (DFS).
- Interactive terminal I/O, ANSI escape sequences, Unicode text graphics
  and terminal column width calculation.

The game also makes extensive use of metaprogramming to move computations
from runtime to parse time. For example, the display widths of static
Unicode strings are calculated while parsing the program.

![Labyrinth — Gameplay](https://raw.githubusercontent.com/unclechu/lispico-confetti/2d38d6fc3f798d935bfdc076e79beebeaa24b82a/labyrinth-game/labyrinth-gameplay-small.gif)

Every new game generates a different labyrinth. You can switch between
two wall rendering styles at any time.

| Key                        | Action                                            |
| ---                        | ---                                               |
| `Enter`                    | Start playing                                     |
| `HJKL`, `WASD`, arrow keys | Move                                              |
| `G`                        | Toggle wall rendering style                       |
| `Esc`, `Q`                 | Open the exit confirmation dialog during gameplay |

Run it from the repository root after [building](#build-and-run)
the interpreter:

```sh
./lispico-confetti examples/games/labyrinth.confetti
```

Or run it directly if you have `lispico-confetti` in your `PATH`:

```sh
examples/games/labyrinth.confetti
```

See the [entry point](examples/games/labyrinth.confetti),
[game implementation](examples/games/labyrinth) and
[shared modules](examples/games/modules) for the complete source code.

### Mandelbrot Set

[Mandelbrot Set](examples/graphics/mandelbrot-set.confetti) is a procedural
animation generator written entirely in Lispico Confetti.

The animation progressively reveals the boundary of the Mandelbrot set
by increasing the maximum number of iterations of the recurrence
at a rate of 30 additional iterations per second.

![Mandelbrot Set animation](https://raw.githubusercontent.com/unclechu/lispico-confetti/913462ff6c0c9ca609f1870a86a751ee182bc048/examples/graphics/mandelbrot-set.gif)

The example demonstrates:

- Floating-point arithmetic and mathematical functions
- Complex number arithmetic implemented using scalar operations
- Normalized screen coordinates and aspect ratio compensation
- Parse-time macros and metaprogramming
- Runtime configuration through command-line variables
- Mutable strings used as reusable binary RGB frame buffers
- Binary file output in the PPM (Portable Pixmap) image format
- Sharing reusable animation infrastructure between programs using `include`

Every pixel is calculated by the Lispico interpreter. No external
graphics libraries are involved in rendering the frames. FFmpeg is
used to assemble the generated images into a video/gif.

#### Rendering a single frame

```sh
LISPICO_EXECUTABLE=./lispico-confetti \
  examples/graphics/show-single-frame.sh \
  examples/graphics/mandelbrot-set.confetti
```

#### Rendering an animation

```sh
LISPICO_EXECUTABLE=./lispico-confetti \
  WIDTH=320 HEIGHT=240 FPS=30 DURATION=3.0 \
  examples/graphics/show-animation.sh \
  examples/graphics/mandelbrot-set.confetti
```

The animation rendering script requires FFmpeg and opens the resulting
video using `xdg-open` by default.

The resolution, frame rate, duration, zoom level and position within
the complex plane are configurable without modifying the program’s
source code.

See the [animation implementation](examples/graphics/mandelbrot-set.confetti)
and the [shared animation boilerplate](examples/graphics/modules/animation-boilerplate.confetti)
for the complete source code.

#### Inspecting the generated Lispico expressions

You can also inspect the fully expanded program in Lispico’s native
S-expression syntax, after all parse-time metaprogramming has taken place:

```sh
./lispico-confetti \
  --debug-expressions \
  --debug-expressions-renderer=lispico \
  examples/games/labyrinth.confetti
```

See [Debugging expanded expressions](#debugging-expanded-expressions)
for more details.

## Build and run

For a local build, initialize the Git submodules first:

```sh
git submodule update --init --recursive
./build.sh
./lispico-confetti examples/hello.confetti
./lispico-confetti examples/blocks.confetti
./lispico-confetti examples/arrays.confetti
./lispico-confetti examples/infix.confetti
./lispico-confetti examples/prefix.confetti
./lispico-confetti examples/strings.confetti
./tests/run-examples.sh
```

Or use Nix with pinned Lispico and Confetti sources:

```sh
nix-build -A lispico-confetti
./result/bin/lispico-confetti examples/hello.confetti
```

To use locally initialized submodules instead of the pins:

```sh
nix-build -A lispico-confetti --arg useLocalSubmodules true
```

## Command-line interface

Lispico Confetti has the same command-line interface as original Lispico.
See for details: https://github.com/unclechu/lispico#command-line-interface

```sh
lispico-confetti --help
```

### Memory management and shredding

Lispico Confetti uses Lispico’s host-configurable `MemoryOperations` interface
for its interpreter and translator, including allocations made through the
Confetti parser’s allocator callback. Hosts can use the simple or contextual
callback kind; see Lispico’s memory management documentation in its README.

The desktop executable defaults to no memory shredding, while embedded
interpreters retain the secure default. The `--memory-shredding` and
`--no-memory-shredding` CLI options lock the policy before parsing and override
source instructions. Without a CLI override, the following instructions take
effect immediately in encounter order during translation:

```confetti
instruction "memory-shredding"
instruction "no-memory-shredding"
```

Initialization required for correctness is always performed. Shredding is
optional and applies only to subsequent cleanup; it cannot erase previously
released memory. Confetti initially parses a whole source unit before its
instructions are processed. Use `--memory-shredding` to enable erasure before
that initial parsing stage when source or parse-time data is sensitive.

A host supplying custom callbacks must keep their context alive until all
interpreter, metadata and source-registry allocations have been released.
The registry uses its own allocator configuration, established before source
registration. The underlying Confetti dependency is unchanged.

### Symbol name caching

Lispico Confetti uses the same allocation-indexed name hashes and bounded
scoped hash and symbol index caches as Lispico. Hash preparation occurs after
translation, before evaluation, and is optional. The desktop enables both
caches by default; the following options control them independently:

```sh
lispico-confetti --no-symbol-hash-cache program.confetti
lispico-confetti --no-symbol-index-cache program.confetti
lispico-confetti --symbol-hash-cache --symbol-index-cache program.confetti
```

Embedded hosts can opt in through Lispico’s shared C API. The cache capacities
and memory ownership rules are documented in the Lispico README. No Confetti
syntax or translation semantics are changed.

### Storage usage reporting

Use `--print-storage-usage` or the zero-argument host instruction below to
report the interpreter’s retained storage to stderr:

```confetti
instruction "print-storage-usage"
var "message" {str "hello" " world"}
println message
```

```sh
lispico-confetti --print-storage-usage program.confetti
lispico-confetti --debug-expressions --print-storage-usage program.confetti \
  > expanded.confetti
```

Reporting is disabled by default. `--no-print-storage-usage` overrides the
instruction; the last explicit CLI option wins. The report is printed after
evaluation, including explicit exits and reported evaluation failures, and
before cleanup. In `--debug-expressions` mode only parser storage is reported,
so the expanded program on stdout is unaffected. Invalid or duplicate
storage usage instructions are rejected, including during rendering.

The shared report includes occupied entries, allocated capacities and byte
sizes for expression, source-location, source-file, macro provenance, symbol,
runtime allocation tracking and other evaluator tables. It also includes the
main source buffer, full retained include buffers and paths, macro trace
records, program instruction metadata, and the actual expression and runtime
backing allocations. References to the same storage are not counted again.
The totals use bytes, KiB or MiB with exact byte counts for larger amounts.
This is a retained-storage snapshot, not a peak-memory or process-memory
measurement. Temporary translation and parser allocations already released,
allocator overhead and borrowed CLI data are excluded. See
[Lispico’s storage usage reporting documentation][storage-usage-reporting]
for the complete accounting rules.

[storage-usage-reporting]:
  https://github.com/unclechu/lispico#storage-usage-reporting

### Debugging expanded expressions

```sh
lispico-confetti --debug-expressions program.confetti
lispico-confetti --debug-expressions \
  --debug-expressions-renderer lispico-confetti program.confetti
lispico-confetti --debug-expressions \
  --debug-expressions-renderer=lispico program.confetti
```

Debug mode parses the complete program and writes the expanded expression
tree and all collected instructions to stdout, without runtime evaluation
or evaluation-specific host instruction validation. The storage usage
instruction is still recognized and validated. The default renderer is
`lispico-confetti`;
`lispico` renders the same expression table in Lispico syntax. Either renderer
option spelling is supported, and selecting a renderer requires debug mode.

Confetti output is desugared: assignments, indexing, infix operations and
special control syntax are not reconstructed. Ordinary prefix calls and `id`
references are used wherever unambiguous. For ambiguous lists the renderer
uses the `expr` helper, described below. All instructions, including repeated
`include-once`, remain in encounter order at the beginning of the program.

Reconstruction is intended to be reparsable. Typed values and arbitrary byte
strings use the same reconstruction rules as Lispico: `descend` with
`type`, `str`, or `bit-cast`. Comments identify exceptional floats; all 32
stored bits, including NaN sign and payload, are preserved. Expanded output may
exceed the frontend’s source or native block nesting limits. Runtime inputs and
original source provenance are not serialized. See Lispico’s
`expression-render.h` for the shared read-only C interface.

Future extensions: compact renderers, instruction filtering and deduplication,
and source annotations.

### Explicit expression lists (`expr`)

`expr { … }` constructs one raw Lispico list from its block’s expressions.
Unlike `seq`, it retains the list wrapper. Unlike `do`, it adds no implicit
function name. The children undergo normal expansion in source order; the
list itself does not dispatch its head as a parse-time or Confetti syntax
operation. An empty `expr {}` represents `()`.

```confetti
expr {
  descend {type name "macro-if"}
  id true
  123
}
```

This produces the same final expression tree as Lispico:

```lisp
((descend (type name "macro-if")) true 123)
```

This is a low-level syntax helper like `id`, not a runtime function. It can
also represent non-name list heads or generated names. Runtime evaluation
still requires a valid function name and arguments.

### Immutable command-line references

The interpreter uses the same **immutable-reference** behavior as Lispico.
An immutable reference means a **read-only view**, not a permanently frozen
underlying allocation. The command-line values are held by the host for the
whole evaluation; Lispico Confetti borrows them instead of making redundant
runtime-managed copies:

- `--var NAME s:VALUE` supplies an immutable string reference. Numeric CLI
  variables remain ordinary numeric values.
- `--arr` and `--arr-new` supply immutable array references. String-array
  elements are immutable string references too, including empty elements.
- Built-in `argv` and `args` are immutable array references; each contained
  argument is also an immutable string reference. They keep their original
  argument bytes rather than copying them into the evaluator.
- The `--arr-set` option still initializes a CLI array *before evaluation*.
  Scripts cannot modify these borrowed arrays or strings in place; use
  `(copy)` to obtain independent writable storage.
- `--freeze NAME` still freezes the **symbol binding**, independently of the
  value’s immutable-reference flag. Without `--freeze`, an immutable-reference
  variable may be rebound using `(override)`.

In Confetti syntax, these checks can be written as:

```confetti
assert { is-immutable-ref argv }
assert { is-immutable-ref args }
assert { is-immutable-ref { arr-get argv 0 } }
assert { has-immutable-refs argv }
var "writable-argv" { copy argv }
assert { is-immutable-ref writable-argv == false }
```

Named function arguments, `(immutable-ref)`, `(copy)`, and zero-copy slices use
Lispico’s existing runtime semantics after translation; no special Confetti
syntax is required. Both the CLI buffers and their descriptor arrays must
remain alive until evaluation has finished and the interpreter has been
cleaned. This does not change Confetti’s parse-time argument handling.

### Parse-time includes and source-aware diagnostics

`include "PATH"` inserts expressions from another Confetti source file during
parsing and translation, **before evaluation**. The path is a parse-time
expression resolving to a nonempty string without embedded NUL
bytes. For example, `include {str "lib/" "setup.confetti"}` computes the
path during parsing. Relative paths resolve against the directory containing
the source with the include directive; for stdin, they resolve against the
current working directory. Absolute paths work as written.

For example, with `lib/setup.confetti`:

```confetti
var "threshold" 10
fn "ready" args value {value >= threshold}
```

The main program can simply use:

```confetti
include "lib/setup.confetti"
assert {ready 12}
```

Includes work within `do { … }`, function bodies, and native Confetti
argument blocks. An include expands to **zero or more sibling expressions**:
there is no wrapper call or newly introduced scope. This is equivalent to
copy-pasting the included file’s directives at that position, except that the
included source retains its original file locations. A grouping block that
requires one source expression may still emit zero or more siblings after
expansion. Included files must themselves contain complete valid Confetti
syntax, rather than incomplete fragments of a parent directive.

Repeated inclusion reparses the file on each occurrence. Circular inclusions
are rejected by filesystem identity (device and inode), including symlink and
hard-link aliases. Included paths are not normalized. A file can opt into
include-once behavior with `instruction "include-once"` before its source
expressions; later inclusions of the same file identity are skipped, including
recursive inclusions. There is no namespace isolation. The file extension is not
restricted, but **all included files are parsed as Confetti**, not as Lispico
S-expressions; a future `include-lisp` would be a separate feature.

Source mapping is enabled by default. Evaluation failures identify the exact
source file, line, and byte column, display that file’s excerpt, and print the
chain of `Included from` sites back to the main source. Confetti syntax errors,
translation errors, and include-loading or cycle errors also report a filename,
line, byte column, source excerpt, and include trace. For example:

```text
[FAIL] Evaluation failed: lib/logic.confetti:2:4: Undefined variable
2 | id missing
  |    ↑
Included from main.confetti:1:1
```

```sh
lispico-confetti --source-highlight=none program.confetti
lispico-confetti --source-context-before=5 program.confetti
lispico-confetti --no-source-map program.confetti
```

`--no-source-map` skips retained source-location storage and evaluation
excerpts/traces, but **does not disable includes**. Parsing failures still
report their filename and include trace (without an excerpt). The standard
Lispico `--source-highlight` modes `bat`, `none`, and `sh` remain available;
`bat` falls back to the plain renderer when unavailable, and the `sh` mode
receives the original *failing source file* through stdin and the usual
`LISPICO_SOURCE_CONTEXT_*` environment variables. Confetti uses the `confetti`
file type for source highlighting.

The original in-memory `parse_confetti_source()` API remains available without
filesystem inclusion; the file-aware `parse_confetti_source_with_includes()` and
`parse_confetti_source_with_includes_diagnostic()` entry points support includes
and optional structured parsing diagnostics. When mapping is enabled, the host
registers the main source as source ID 0 and keeps the source registry alive
until after evaluation and error reporting. Include expansion and cycle
detection do not depend on source mapping.

### Parse-time instructions, conditions, macros and errors

These forms are processed during translation rather than evaluation. They
share Lispico’s AST macro expansion semantics, instruction metadata, and
parse-time definition set. Definitions and instructions are visible across
includes in encounter order; no runtime expressions are emitted for a macro,
flag or instruction declaration.

```confetti
instruction "symbols-capacity" 4096
instruction "print-result"

when-defined "DEBUG" {
  println "Debug build"
}
when-not-defined "DEBUG" {
  println "Regular build"
}
```

A plain conditional block splices its expressions into the surrounding
sequence without adding a scope. An explicit trailing `do { … }` works as
in ordinary calls: it emits one scoped sequence expression when selected.
For example, `when-defined "DEBUG" do {id 1; id 2}` is equivalent to Lispico’s
`(when-defined "DEBUG" (do 1 2))`. The same applies to `when-not-defined`.
The flag name is a parse-time expression resolving to a nonempty string
without embedded NUL bytes. For a computed name, place it first in an
argument block, followed by the body:

```confetti
when-defined {
  str "DE" "BUG"
  println "Debug build"
}
```

`define "NAME" [AST]` stores an unreduced AST fragment in a global
parse-time binding. `undefine "NAME"` removes the visible local definition
first, or otherwise the global binding; removing an absent name is harmless.
Omitting the fragment stores the `u32` literal `1`.
Definitions may contain literals, names, expressions or sequences.

```confetti
define "FLAG"
define "FOO" {1 + 2 + bar}
define "bar" 321
define "SNAPSHOT" {descend FOO}
define "ITEMS" seq {1; 2; 3}
define "EMPTY" seq {}
define "ITEMS2" {seq {1; 2; 3}}
define "EMPTY2" {seq {}}
```

Both sequence forms store a single sequence AST, including when empty.
An empty sequence is distinct from the flag’s literal `1`. `expand NAME`
inserts the stored AST as descended expressions or values; `descend NAME`
reduces it and inserts the descended value.
For example, `println {expand FOO}` evaluates `bar` at runtime, whereas
`println {descend FOO}` prints `324` without runtime lookup of `bar`.

#### Reduced definitions

`define-reduced KEY EXPR` reduces the initializer and stores its resulting
parse-time value instead of retaining the unreduced AST. It has the same
value semantics as `define KEY {descend EXPR}`, without emitting anything
into runtime storage. `local-define-reduced KEY EXPR` does the same for an
invocation-local definition. Both require exactly two operands. The string
key is computed first, and the initializer is reduced once before replacing
the previous binding.

```confetti
define "EXPR" {20 + 22}
define-reduced "VALUE" {20 + 22}
macro-assert {type-of EXPR == expr}
macro-assert {type-of VALUE == u32}
macro "counter" {
  args
  local-define-reduced "i" 0
  macro-repeat 3 {
    local-define-reduced "i" {i + 1}
  }
  macro-assert {i == 3}
}
expand-macro "counter"
```

The local variant follows the same scope, shadowing and cleanup rules as
`local-define`. Names explicitly constructed with `type name` retain their
literal-name semantics. An initializer that cannot be reduced to a parse-time
value causes a parse-time failure.

#### Parse-time assignment operators

The parse-time assignment operators combine a scope prefix (`:` for global
bindings, `@` for invocation-local bindings), an assignment operator, and
an optional `!` suffix that reduces the entire initializer before storing it.
They create or replace definitions, unlike the runtime assignment operators.

| Runtime | Global AST | Global reduced | Local AST | Local reduced |
| ---     | ---        | ---            | ---       | ---           |
| `=`     | `:=`       | `:=!`          | `@=`      | `@=!`         |
| `+=`    | `:+=`      | `:+=!`         | `@+=`     | `@+=!`        |
| `-=`    | `:-=`      | `:-=!`         | `@-=`     | `@-=!`        |
| `*=`    | `:*=`      | `:*=!`         | `@*=`     | `@*=!`        |
| `/=`    | `:/=`      | `:/=!`         | `@/=`     | `@/=!`        |
| `%=`    | `:%=`      | `:%=!`         | `@%=`     | `@%=!`        |
| `**=`   | `:**=`     | `:**=!`        | `@**=`    | `@**=!`       |
| `&&=`   | `:&&=`     | `:&&=!`        | `@&&=`    | `@&&=!`       |
| `\|\|=` | `:\|\|=`   | `:\|\|=!`      | `@\|\|=`  | `@\|\|=!`     |
| `&=`    | `:&=`      | `:&=!`         | `@&=`     | `@&=!`        |
| `\|=`   | `:\|=`     | `:\|=!`        | `@\|=`    | `@\|=!`       |
| `^=`    | `:^=`      | `:^=!`         | `@^=`     | `@^=!`        |
| `<<=`   | `:<<=`     | `:<<=!`        | `@<<=`    | `@<<=!`       |
| `>>=`   | `:>>=`     | `:>>=!`        | `@>>=`    | `@>>=!`       |

The four plain assignments translate as follows:

| Confetti  | Equivalent definition        |
| ---       | ---                          |
| `a := b`  | `define "a" b`               |
| `a :=! b` | `define-reduced "a" b`       |
| `a @= b`  | `local-define "a" b`         |
| `a @=! b` | `local-define-reduced "a" b` |

The target must be a bare name. It becomes a literal string key without
implicit macro substitution. Indexed targets are not supported. The
right-hand side follows the same grouping rules as runtime assignments,
including inline calls such as `a := expand B` and braced expressions.

Compound assignments use the same operation mapping as runtime compound
assignments (see
[Assignment and indexed access](#assignment-and-indexed-access)).
The old operand is obtained using `expand`, so the previous AST is captured
before replacing the definition. For example, `a :+= 123` is equivalent to
`define "a" {expand a + 123}`, and `a @+=! 123` is equivalent to
`local-define-reduced "a" {expand a + 123}`. The suffix reduces the whole
compound expression, not just its right-hand operand. An unreduced compound
assignment constructs AST without evaluating its arithmetic.

The prefix selects the destination scope; the old operand uses ordinary
visible-name lookup. For example, `a :+=! 1` inside a macro reads a local
`a` if one exists, but stores the reduced result in the global `a`.
A compound assignment requires an existing visible binding; the local
operators require an active macro invocation.

```confetti
AST := 10
AST :+= 20
AST :*= 3
VALUE :=! 10
VALUE :+=! 20
VALUE :*=! 3

macro "counter" args {
  i @=! 0
  macro-repeat 3 {i @+=! 1}
  macro-assert {i == 3}
}
expand-macro "counter"
```

`AST` contains `(* (+ 10 20) 3)`, whereas `VALUE` contains the reduced
`u32` value `90`. See the
[parse-time assignments example](examples/parse-time-assignments.confetti)
for a complete example.

#### Invocation-local definitions and references

`local-define KEY [AST]` works like `define`, but requires an active macro
invocation and creates a binding local to it. Both sequence initializer forms
are supported, including an empty sequence:

```confetti
local-define "ITEMS" seq {1; 2; 3}
local-define "EMPTY" {seq {}}
```

Locals take priority over arguments and globals of the same short name.
Ordinary `define` always writes the global key; repeat `local-define` to
update a local binding. `undefine` removes a local first, revealing the
previously shadowed argument or global binding. All parse-time lookup,
substitution and inspection operations observe this order. Nested macros
have independent local scopes; pass values or references as arguments.
Loops and branches do not introduce additional scopes.

The shared Lispico engine stores local names as `_LOCAL_N_NAME`, with a
unique, monotonically increasing invocation identifier within each parse.
Generated names remain ordinary shared namespace keys; collisions and
explicit manipulation are allowed and may interfere with lookup and cleanup.

`define-ref KEY` reduces a string key and returns the actual stored name
as an independently owned `s` value. Global, local, host, CLI and built-in
value definitions are valid targets. Macro arguments, macros, native
functions and undefined names are not. An argument shadowing a global
binding is not referenceable; save its value in a local definition first.
References identify names and can outlive their bindings, but do not keep
those bindings alive. Redefining the referenced key changes its value.

```confetti
macro "increment" args ref {
  define {id ref; descend {get ref + 1}}
}
macro "example" {
  args
  local-define "counter" 0
  macro-defer {macro-assert {counter == 2}}
  expand-macro "increment" {descend {define-ref "counter"}}
  expand-macro "increment" {descend {define-ref "counter"}}
  descend counter
}
expand-macro "example" # Emits 2.
```

Local cleanup occurs after all user-defined `macro-defer` blocks, including
for locals declared inside a deferred block. On failure it releases locals
without running pending user defers. Generated includes may explicitly
inspect and define locals in the active invocation without inheriting its
named macro arguments or automatically substituting runtime names.

The CLI supports `-DNAME`, `-D NAME`, `--define NAME`, and `--define=NAME`,
including `NAME=TYPE:VALUE` assignments in each form. The `=` is required to
separate a definition name from its typed value. The last CLI definition of
a name wins. Numeric values use the runtime CLI scalar parser; strings and
names use the bytes after `TYPE:`. Quote arguments containing spaces for the
shell. For example:

```sh
lispico-confetti -DDEBUG -Dlimit=u32:123 -Doffset=i32:-123 \
  -Dratio=f32:1.25 '-Dmessage=s:Hello there' -Dtarget=name:foo program.confetti
```

Definitions take effect in encounter order across includes, selected
conditions and macro expansions. Macro parameters shadow earlier definitions;
a subsequent global definition shadows the parameter until removed. Local
definitions take precedence over both. Within macros, only visible named
arguments and invocation-local definitions are automatically substituted,
including in function-name positions and implicitly quoted targets. Global,
host, CLI and built-in value definitions require explicit `expand` or
`descend` in ordinary syntax. Outside macros, ordinary runtime names remain
unchanged unless explicitly expanded. Explicit parse-time lookup and
reduction remain unchanged.

Use explicit reduction when updating a counter; otherwise a definition can
accumulate expression trees or contain a self-reference:

```confetti
define "i" 0
define "i" {descend {i + 1}}
```

The previous binding is available while constructing the replacement AST.
Forward references are allowed. Dedicated circular-dependency and infinite-
reduction detection is deferred; existing parser limits still apply.

Authored references to visible named arguments and local definitions inside
a macro are substituted when constructing a stored AST. Use `expand` to
capture global syntax. Inserted fragments are not recursively substituted:

```confetti
define "FOO" {2 + x}
macro "save" args x {
  define "SAVED" {expand FOO}
  define "CAPTURED" {2 + x}
}
expand-macro "save" {5 - 3}
expand SAVED # (+ 2 x)
expand CAPTURED # (+ 2 (- 5 3))
```

Stored or supplied syntax inserted into the runtime AST is not reprocessed
for parse-time functions such as `define`, `expand-macro` or `when-defined`.
Such calls remain ordinary runtime calls. Sequences are spliced in place.

`get` accepts a name or string key, which must be nonempty and contain no
embedded NUL bytes. An absent target is a parse-time error. Explicitly
constructed name literals (using `type name "foo"`) remain names; use
`get` to resolve their spelling. String keys are not subject to the runtime
symbol-name length limit.

```confetti
define "foo" 123
define "key" {descend {type name "foo"}}
descend {get key} # 123
descend {get {str "f" "oo"}} # 123
```

Syntax inspection preserves the stored or supplied AST kind. `stringify`
renders literals and unreduced expression trees; `show` renders the same
syntax with its type. Arithmetic and other value-consuming functions
reduce operands as needed without changing the stored AST.

Presence tests are independent of truth values: a definition containing
`0` or `""` still has kind `var-kind` and satisfies `when-defined`. Numeric
values may be tested for truth in parse-time boolean expressions.

```confetti
# Run with `-DDEBUG=i32:42`.
when-defined "DEBUG" {println "Before"}
undefine "DEBUG"
when-not-defined "DEBUG" {println "After"}
define "DEBUG" # Restores presence with the default u32 value 1.
when-defined "DEBUG" {println "Defined again"}
```

Both forms accept a parse-time expression producing a string as
the key. For example:

```confetti
define "foo" {descend {str "some" "-" "name"}}
define {id foo; 123}
define {str "b" "ar"; 321}
descend {type s some-name} # "123"
descend {id bar} # 321
undefine {str "some-" "name"}
```

A standalone `bar` is still a zero-argument runtime call; `descend {id bar}`
or `expand bar` is required to insert the parse-time binding. Keys must be
nonempty strings without embedded NUL bytes, a leading dash or an `=`
character. The key is reduced and the AST is captured before the entry is
modified. CLI `name` values follow the symbol-key size and nonempty
requirements of `type name`.
Both operations are allowed before `include-once` and consume no runtime
expressions, symbols, expression allocations or program instruction metadata.
Source changes are stored separately from borrowed host definitions. An
explicit definition retains its encounter order even when its value matches
the initial host value. Replaced values and removed source-only entries are
wiped and freed, and all remaining
source overrides are released at the end of each parse, including on failure.
A new parse starts with the original host values.

Unselected branches have no parse-time or runtime effects: their flag changes,
macro definitions, includes, instructions and expressions do not take effect.
Confetti still checks the structural syntax of the entire source. Its syntax
normalizer retains conditional bodies and defers lowering errors in those
bodies until the corresponding branch is selected. This lets a condition in
a macro template observe flags defined *after* the macro was declared, and a
nested condition observe definitions in earlier siblings of the same block.
Instructions take parse-time name and argument expressions and are
collected for the host, including custom instruction names. The name must
resolve to a nonempty string without embedded NUL bytes. Arguments must resolve
to `u32`, `i32`, `f32`, or string values; `name` values are rejected. For
example, `instruction {str "symbols-" "capacity"; 1024 * 4}` registers a
capacity instruction with value 4096. The CLI interprets `symbols-capacity`,
`print-result`, and `print-storage-usage` (explicit CLI options take
precedence); the parser handles `include-once`.

`macro` follows the same inline declaration syntax as `fn`: bare formal
parameter names become strings in the Lispico `(args …)` or `(var-args …)`
declaration. A macro requires a name expression resolving to a nonempty
string without embedded NUL bytes and an argument declaration; its body may
contain zero or more expressions:

```confetti
macro "foo" args a b {
  1 + a
  3 + b
}

+ 10 {expand-macro "foo" 20 30}
```

The definition is equivalent to
`(macro "foo" (args "a" "b") (+ 1 a) (+ 3 b))`. The expansion splices two
expressions into the enclosing call: `(+ 10 (+ 1 20) (+ 3 30))`, which
returns 64. There is no implicit `do`, runtime call or evaluation of macro
arguments during parsing. An explicit `do { … }` in a template introduces
an ordinary scope expression.

```confetti
macro "identity" args x x
macro "answer" args {id 42}
macro "empty" args {}
macro "apply" args operation value {operation value 1}
macro "twice" args x {x + x}
assert {expand-macro "apply" {operator {+}; id 41} == 42}
assert {42 == expand-macro "apply" {operator {+}; id 41}}
assert {expand-macro "twice" {1 + 2} == 6}
assert {expand-macro "answer" == 42}
assert {42 == expand-macro "answer"}
```

#### Capturing macro expansion as AST

An authored `expand-macro NAME EXPR…` in a definition initializer or
parse-time expression captures the expanded AST instead of reserving
runtime expression slots. An invocation emitting no expressions produces
an empty sequence; a single expression retains its own AST type; two or
more become a structural sequence, in emission order, including deferred
output.

```confetti
macro "list" {
  var-args
  local-define "result" {nil}
  local-define-reduced "i" argc
  macro-repeat argc seq {
    local-define-reduced "i" {i - 1}
    local-define "result" {cons {macro-get-arg i; expand result}}
  }
  expand result
}

define "some-list" {expand-macro "list" 10 20 30 40 50}
macro-assert {expr-size some-list == 3}
macro-assert {expr-get some-list 1 == 10}
println {descend {stringify some-list}}
```

The expansion may be inspected directly by `type-of`, `stringify`, `show`,
`expr-size`, `expr-is-seq` and `expr-get`, or reduced by a value-consuming
function. The captured AST is the translated Lispico AST, not Confetti’s
original syntax. Raw `expr` lists preserve their distinction from
structural sequences. Ordinary emitted expressions are not evaluated
merely because their enclosing macro expands.

Parse-time effects, including generated includes, global definitions and
instructions, execute normally during capture. Deferred output is captured
before local definitions are removed. A stored result owns its AST and
later substitution does not recursively dispatch the inserted syntax.
Actual arguments remain lazy; finite nested calls supplied by the caller
can expand when selected, but recursive macro bodies remain errors.

#### Variadic macros and indexed argument substitution

As with `fn`, `var-args` accepts any number of arguments when no formal
names are supplied, or at least the number of declared names otherwise.
`args` still requires exact arity. Every macro invocation has an implicit
parse-time `argc` (`u32`) counting actual arguments after explicit
`macro-splice` operations, including the named ones. Use `descend argc` to
emit the count; a bare `argc` in ordinary syntax is still a runtime name unless explicitly declared as a
macro parameter. A parameter named `argc` shadows the implicit binding.
The usual encounter-order definition rules also apply.

`macro-get-arg INDEX` selects a zero-based argument, including named ones.
The index must resolve to a `u32` within the actual argument count.
Outside parse-time expressions the helper substitutes raw syntax, like a
named parameter; inside parse-time expressions it resolves the selected
argument in its caller’s environment. It is not a runtime function.

```confetti
macro "sum" var-args first {
  expr {
    operator {+}
    id first
    define "i" 1
    macro-while i < argc seq {
      macro-get-arg i
      define "i" {descend {i + 1}}
    }
    undefine "i"
  }
}

expand-macro "sum" {10; 10 + 20; 2}
# Expands to Lispico (+ 10 (+ 10 20) 2).
```

```confetti
macro "last-plus-one" var-args {
  macro-assert {argc > 0}
  descend {macro-get-arg {argc - 1} + 1}
}

expand-macro "last-plus-one" 10 41
# Emits the literal 42.
```

Counts are per invocation, even during deferred expansion and nested calls.
Generated macros have their own count and indexed references. As in Lispico,
indexed references in captured outer arguments are resolved when the
argument syntax is cloned into a generated definition; references in its
own template remain lazy. See Lispico’s variadic macro documentation for
shared validation and binding rules.

#### Explicit macro argument splicing

Use `macro-splice EXPR` as a direct argument in an `expand-macro` argument
block to replace it with the immediate children of a structural `seq` AST.
Splicing happens before arity validation and binding, so named parameters,
`argc` and `macro-get-arg` see the resulting arguments.

```confetti
ROWS := seq {
  "first"
  "second"
  "third"
}

macro "print-rows" var-args first {
  macro-assert {argc == 3}
  println first
  println {macro-get-arg 1}
  println {macro-get-arg 2}
}

expand-macro "print-rows" {
  macro-splice ROWS
}
```

A literal `seq` can also be supplied in the operand block:

```confetti
expand-macro "print-rows" {
  macro-splice {
    seq {"first"; "second"; "third"}
  }
}
```

Empty sequences contribute no arguments. Multiple splices and ordinary
arguments can be mixed; ordinary arguments and sequence children remain
lazy. The splice is one level deep, so use `expr-flatten-seq` if nested
sequences must be flattened first. Unlike `expand`, `macro-splice` changes
the actual argument count. It is not a general expression-list splice or a
runtime function. See Lispico’s documentation for shared validation,
caller binding and stored AST rules.

Macro invocations obey the ordinary call and infix rules, including operator
continuations after blocks. `expand-macro "answer" + 1` is an addition whose
left operand is a zero-argument invocation, not an invocation with two
arguments. Macro arity never changes the syntax interpretation.

`operator {+}` is a reserved translation-time helper like `id`. Its block
must contain exactly one unquoted operator token, with no arguments or nested
blocks. It produces the bare Lispico name `+`, not `(+)` or `"+"`.
The supported tokens are `+`, `-`, `*`, `/`, `<`, `<=`, `>`, `>=`, `==`, `!=`,
`%`, `**`, `&&` and `||`; `%` becomes `mod`, `**` becomes `pow`, and the last
two become `and` and `or`. Use an argument block to pass an operator and other
arguments without ambiguity. A bare regular function name remains an ordinary
argument, e.g. `expand-macro "apply" add 41`. The helper name `operator` is
reserved in call position, so prefer a formal parameter such as `operation`
when substituting a function or operator name.

The ordinary declaration-block syntax, `macro "identity" {args "x"; id x}`,
is also supported. Both macro declaration and expansion names can be
computed using parse-time expressions:

```confetti
macro {
  str "foo" "-bar"
  args "a" "b" "c"
  a + b + c
}

expand-macro {str "foo" "-bar"; 10; 20; 12}
```

The parameter declaration remains literal syntax and actual arguments
remain raw syntax, except for explicit `macro-splice` operands inspected
before argument binding. Expansion substitutes complete
syntax trees, including function names; nested expansions preserve the caller’s
binding context. Generated macros, instructions, conditions and includes are
processed at parse time, and recursive macro expansions are diagnosed. A
grouping block requiring exactly one source expression may expand to zero or
multiple siblings at its parent argument-list position. The parser does not
impose a second arity restriction after expansion. Macro expansion traces retain
call and definition locations alongside include traces when source mapping is
enabled.

The extended parser entry points in `src/confetti-translate.h` accept
`ProgramMetadata` and `ParseTimeDefinition` values. The full entry point is
`parse_confetti_source_with_includes_diagnostic_metadata_definitions()`.
Metadata must be initialized and freed by the caller using Lispico’s
`free_program_metadata()`; the caller retains ownership of definitions and the
source registry. Existing parser entry points remain available.

### Parse-time metaprogramming syntax

This section documents Confetti notation for Lispico’s implemented parse-time
extensions. See Lispico’s parse-time extensions for the shared expression-tree
semantics. All transformations happen during parsing, never by evaluating
runtime functions. Structural directives consume parse-time values or AST
fragments directly;
`descend` emits one descended value into ordinary expression syntax.
`expand NAME` inserts stored AST without reduction, splicing sequences in
place. It works inside and outside macros. `expand-from KEY` performs the
same substitution using a string-valued parse-time key.
`macro-get-arg` substitutes argument syntax and also works in parse-time
expressions, like a named macro argument.
`expr-get` substitutes an immediate child of an unreduced expression.
`expr-flatten-seq` substitutes an AST with its nested sequences flattened.
`macro-splice` inserts sequence children into an `expand-macro` argument
list before binding.

#### `expand` — inserting stored AST

`expand NAME` inserts the syntax of a parse-time binding, without reduction
or recursive processing of inserted parse-time calls. Sequences splice their
elements in place, and the short form of `define` expands as `1`.

#### `expand-from` — inserting stored AST by a computed key

`expand-from KEY` evaluates exactly one parse-time expression, which must
produce a nonempty string without embedded NUL bytes. It looks up that
string in the same visible binding namespace as `expand`. A missing
binding or a non-string key fails parsing. String keys are not limited by
runtime symbol name length.

Only the key is reduced. The retrieved AST can have any stored type,
including a scalar, a name or an unreduced runtime expression. Like
`expand`, a surrounding value consumer may reduce the retrieved syntax,
but insertion itself does not recursively process its parse-time calls.

Capturing an expansion in a definition or inspecting it preserves all
structural `seq` markers, including empty and deeply nested sequences.
Emitting either expansion into an expression list recursively splices
nested sequences in place, in source order. A plain expansion supplied as
a macro argument still counts as one argument; explicit `macro-splice`
inserts only the immediate children of the sequence.

```confetti
items := seq {1; seq {2; seq {seq {}; 3; seq 4}}}
direct := expand items
indirect := expand-from {str "it" "ems"}
macro-assert {expr-is-seq direct}
macro-assert {expr-is-seq indirect}
macro-assert {expr-size direct == 2}
macro-assert {show direct == show indirect}
println-poly {expand items} # 1234
println-poly {expand-from "items"} # 1234
```

See `examples/expand-and-expand-from.confetti` for a complete comparison,
including explicit argument splicing and an unreduced runtime expression.

#### `descend` — emitting parse-time literals

`descend` evaluates one parse-time expression and emits its
resulting literal without a runtime wrapper. Numeric types are preserved;
boolean results are `u32` values `0` or `1`. Resolved names (bound macro
arguments or names produced by `type`) become runtime name
expressions. Bare operands without a binding or definition remain invalid — use
`type name "foo"` to explicitly produce a name or `stringify`
for its text.

```confetti
descend {id {kind-of "DEBUG" != empty-kind}}
descend {10 > 2}
# Emits 1 (u32).
descend {type s {10 > 2}}
# Emits "1".
descend {or 1 {id {type-of unknown == u32}}}
# Emits 1 without evaluating the second operand.
```

All internal function names remain ordinary call heads outside parse-time
expressions. A runtime counterpart uses its runtime semantics there. Use
`descend` to emit a parse-time result; nested operands and directives such as
`define`, `instruction`, `error`, and `macro-assert` need no additional bridge.

`str` concatenates zero or more parse-time strings, including strings
produced by other parse-time functions. It inserts no separators, preserves
embedded NUL bytes, and returns `""` with no arguments. Numeric results
require explicit stringification or conversion. Use a single argument block
for multiple nested expressions:

```confetti
macro "describe" args arg1 arg2 {
  descend {
    str {
      stringify arg1
      " is greater than "
      stringify arg2
      ": "
      type s {arg1 > arg2}
    }
  }
}

println {expand-macro "describe" 1_000 20}
# Prints: 1_000 is greater than 20: 1
```

These forms also compose with `error`:

```confetti
error {str {"Comparison: "; type s {10 > 2}}}
# Parsing fails with “Comparison: 1”.
```

#### `macro-if` and branch styles

```confetti
macro-if {
  id {kind-of "DEBUG" != empty-kind}
  && id {kind-of "RELEASE" == empty-kind}
} seq {
  include "debug.confetti"
  println "Debug build"
} else seq {
  include "release.confetti"
  println "Release build"
}
```

`macro-if` works at top level, in included files, inside macros, and inside
other selected parse-time conditions. It uses the same typed parse-time
definitions as `-D`, `define`, `undefine`, `when-defined`, and
`when-not-defined`. Only the selected branch is expanded. Confetti normalizes
branch syntax without evaluating it; semantic lowering diagnostics are deferred
until the branch is selected. Native structural parsing and allocation
failures remain fatal. Existing conditional directives remain available as
shorter alternatives.

| Branch syntax      | Translation and behavior                                          |
| ---                | ---                                                               |
| `then {EXPR}`      | One source expression, without a new scope.                       |
| `{EXPR}`           | Implicit `then` after an inline condition.                        |
| `seq {EXPR…}`      | `(seq EXPR…)`: splice zero or more sibling expressions, no scope. |
| `do {EXPR…}`       | `(do EXPR…)`: emit one explicitly scoped runtime expression.      |
| `else {EXPR}`      | One source expression without a new scope.                        |
| `else seq {EXPR…}` | Splice zero or more expressions, without a scope.                 |
| `else do {EXPR…}`  | One explicit runtime `(do)` expression.                           |
| `else macro-if …`  | Continue with another lazy parse-time conditional.                |

`then { … }` (explicit or implicit), or plain `else { … }`, requires exactly
**one source expression**, whereas `seq { … }` accepts any number. The parser
**must not** impose a second one-expression restriction *after* expansion: that
single expression may itself emit zero, one, or multiple expressions. `seq`
expands inside **any** surrounding argument list, just as `(include)` and
`expand-macro` already do. The generated list is not inspected for runtime
call arity while the parser performs macro expansion.

For example, the following macro may supply **two arguments** to `+`:

```confetti
macro "choose" args value {
  macro-if {id {type-of value == u32}} seq {
    2
    3
  } else {
    4
  }
}

+ 1 {expand-macro "choose" 10}
# Expands to Lispico: (+ 1 2 3)

+ 1 {expand-macro "choose" "text"}
# Expands to Lispico: (+ 1 4)
```

A selected `seq` is not an implicit `do`; `do` is reserved for cases where
the author deliberately wants one scoped runtime expression. An inline
condition may omit `then`, just like runtime `if`: `macro-if true {42}`
is equivalent to `macro-if true then {42}`. This also applies to
`else macro-if` continuations. A grouped condition still requires an
explicit `then`, `seq`, `do`, or `series` marker before the branch block.
A condition must resolve to a number. If false with no `else`,
nothing is emitted. The wrapper itself does not affect `include-once` placement;
only the chosen branch can change it or register `macro-defer` expressions.

#### `macro-repeat` and `macro-while`

Both loop directives accept the same body styles as `macro-if`. An inline
count or condition may omit `then`; a grouped operand requires an explicit
`then`, `seq`, or `do` marker. The implicit or explicit `then` body must
contain one source expression, which may expand into any number of siblings.
Use `seq` for multiple source expressions or an empty body, and `do` only
when an explicit runtime scope is intended.

```confetti
define "i" 0
macro-repeat 5 seq {
  descend i
  define "i" {descend {i + 1}}
}
undefine "i"
# Emits five sibling literals: 0 1 2 3 4.

define "i" 0
macro-while i < 5 seq {
  descend i
  define "i" {descend {i + 1}}
}
undefine "i"
# Emits the same five literals.

macro-repeat {2 + 1} then {println "Hello"}
macro-repeat 3 {println "Hello"}
```

`macro-repeat` resolves a `u32` count once. `macro-while` reevaluates its
numeric condition before each iteration, stopping when it is zero. Bodies
are expanded anew in source order and splice their output directly into the
surrounding expression list, without introducing an implicit scope or
counter. Local definitions and defers belong to the current macro
invocation rather than individual iterations. A zero-iteration loop has no
body effects, including no changes to `include-once` placement. Failures
immediately abort parsing. Existing parser limits apply, but there is no
iteration limit, indefinite one-argument repeat form, or parse-time break
or continue operation. A nonterminating loop can prevent parsing from
finishing.

#### Nested, short-circuit conditions and strict comparisons

Conditions reuse the existing Confetti expression grammar: nested `{ … }`
blocks, ordinary infix handling, and prefix function calls. Mixing different
infix operators in one ungrouped expression remains disallowed. `id` can be
used to make a nested block a single operand; **no Lispico `(id)` function or
AST node remains** after translation. `&&` translates to `(and)` and `||`
translates to `(or)`; prefix `&& a b`, `and a b`, `|| a b`, and `or a b`
remain accepted wherever the normal translator accepts them.

```confetti
macro "select" args arg1 arg2 {
  macro-if {
    id { id {type-of arg1 == u32} || id {type-of arg1 == i32} }
    && id {type-of arg2 == s}
  } seq {
    foo
    bar
  } else macro-if {
    descend {id {type-of arg1 != u32}} && descend {id {type-of arg1 != i32}}
    && id {type-of arg1 != f32}
  } then {
    error "Expected numeric literal, got " { show arg1 }
  } else {
    baz
  }
}
```

The first condition translates **without `id`** to Lispico:

```lisp
(and
  (or
    (descend (== (type-of arg1) u32))
    (descend (== (type-of arg1) i32)))
  (descend (== (type-of arg2) s)))
```

The Lispico parser evaluates **only known parse-time operations**.
Parse-time value functions resolve their operands during parsing and return
values only in parse-time expressions. Use `descend` in ordinary source.

| Internal parse-time function   | Meaning                                       |
| ---                            | ---                                           |
| `get KEY`                      | Look up a name or string key.                 |
| `kind-of KEY`                  | Return the visible parse-time symbol kind.    |
| `type TYPE VALUE`              | Convert a literal to a resolved type.         |
| `bit-cast TYPE VALUE`          | Reinterpret all 32 numeric bits.              |
| `host-endianness`              | Byte order of the parsing host.               |
| `type-of AST`                  | Return the type of an unreduced AST fragment. |
| `expr-size EXPR`               | Count immediate AST children.                 |
| `expr-is-seq EXPR`             | Test whether an AST is a sequence.            |
| `stringify ARG`                | Render literal or expression syntax.          |
| `show ARG`                     | Render typed literal or expression.           |
| `str STRING-EXPR…`             | Concatenate string expressions.               |
| `str-len STRING`               | Byte count before the first NUL.              |
| `str-size STRING`              | Full byte count, including NULs.              |
| `str-char STRING [INDEX]`      | Read a byte as a `u32`.                       |
| `str-from-chars BYTE…`         | Construct a string from u32 bytes.            |
| `str-slice STRING FROM LENGTH` | Select an exact byte range.                   |
| `str-take STRING N`            | Select the first N bytes.                     |
| `str-drop STRING N`            | Skip the first N bytes.                       |
| `has-env-var KEY`              | Test environment variable presence.           |
| `read-env-var KEY [DEFAULT]`   | Read an environment string.                   |

#### AST inspection

`expr-size EXPR` returns the number of immediate children as `u32`.
`expr-is-seq EXPR` returns `1` for a structural `seq` and `0` for an ordinary
list. `expr-get EXPR INDEX` selects one immediate child at a zero-based
`u32` index. All three require `expr` operands and preserve unreduced AST.
Only the index of `expr-get` is reduced. Invalid operand types and
out-of-bounds indices fail parsing.

Inspection operates on the translated Lispico AST, not the original
Confetti directives. Ordinary lists include their head at index zero;
structural sequences exclude their `seq` marker. Nested lists and
sequences are not flattened during inspection. Both stored sequence
notations, including their empty forms, preserve the sequence marker.

```confetti
define "TREE" {1 + {2 * 3}}
macro-assert {expr-size TREE == 3}
macro-assert {expr-is-seq TREE == 0}
macro-assert {type-of {expr-get TREE 0} == name}
macro-assert {stringify {expr-get TREE 0} == "+"}
macro-assert {== {expr-get {expr-get TREE 2; id 1}; id 2}}
define "PART" {expr-get TREE 2}
expand PART # (* 2 3)
descend {expr-get TREE 2} # 6

define "ITEMS" seq {10; seq {20; 30}; 40}
define "ITEMS2" {seq {10; 20; 30}}
macro-assert {expr-is-seq ITEMS}
macro-assert {expr-is-seq ITEMS2}
macro-assert {expr-size ITEMS == 3}
macro-assert {expr-is-seq {expr-get ITEMS 1}}
macro-assert {expr-size {expr-get ITEMS 1} == 2}
+ {expr-get ITEMS 1} # (+ 20 30)
```

In an ordinary call, a bare `seq` immediately before a block groups the
block as one structural argument. This also works after other arguments
and for empty blocks. For example, these two spellings store the same AST.

```confetti
SHORT := seq { song seq { id a-minor; id a-minor } }
LONG := seq { song { seq { id a-minor; id a-minor } } }
macro-assert { show SHORT == { show LONG } }

entry := expr-get SHORT 0
macro-assert { expr-size entry == 2 }
items := expr-get entry 1
macro-assert { expr-is-seq items }
macro-assert { expr-size items == 2 }
```

Here `song` is child 0 and the sequence is child 1. Omitting `seq` in
`song { id a-minor; id a-minor }` gives two separate arguments instead.
Use `song { id seq; id a-minor }` to pass the name `seq` as data.
A bare `seq` without a following block remains an ordinary argument.

Confetti’s `expr` and `id` translation helpers do not appear as ordinary
AST children. A raw `expr` list headed by `seq` is still an ordinary list,
not a structural sequence. Its head is included in indexing and counting.
An empty ordinary list and an empty sequence both have size zero, but
`expr-is-seq` distinguishes them.

`expr-get` is an explicit AST substitution operation like `macro-get-arg`.
It inserts a selected child without recursive substitution or structural
parse-time processing, including when constructing a definition or a
function-name position. A stored selection owns its AST independently.
A surrounding value-consuming function may reduce the selected syntax.
Use `descend` to emit the numeric results of `expr-size` or `expr-is-seq`.
None of the three functions has a runtime counterpart.

#### Sequence flattening

`expr-flatten-seq EXPR` requires an unreduced `expr` operand and returns an
independently owned expression. It recursively removes nested structural
`seq` wrappers, splicing their children in order, even inside ordinary lists.
The root remains an expression of the same kind (ordinary list or sequence),
including empty and singleton sequences. Empty nested sequences disappear.
Raw `expr` lists headed by `seq` remain ordinary lists.

```confetti
define "TREE" seq {10; seq {20; seq {30; 40}}; + {id 1; seq {2; 3}}}
define "FLAT" {expr-flatten-seq TREE}
# FLAT contains (seq 10 20 30 40 (+ 1 2 3)) in the translated AST.
macro-assert {expr-is-seq FLAT}
macro-assert {expr-size FLAT == 5}
println {descend {show TREE}}
println {descend {show FLAT}}
```

Like `expr-get`, this is an explicit AST substitution operation, not a
runtime function. It uses syntax inspection to obtain its operand and does
not reduce or execute stored expressions, mutate the original tree, or
recursively process substitutions in its result. A surrounding value consumer
may subsequently reduce the result. Flattening an already flattened tree
preserves its structure.

#### Operand reduction rules

Reduction is lazy: an expression remains syntax until `descend` explicitly
requests reduction or a value-consuming parse-time function needs its
value. Invoking a function is distinct from inspecting the AST representing
that invocation. For example, inspecting an arithmetic call does not perform
arithmetic, even when all of its operands are literals.

**Value-consuming functions** reduce their operands as needed:

- Arithmetic: `+`, `-`, `*`, `/`, `div`, `mod`, `floor`, `ceiling`, `round`,
  `trunc`, `abs`, `min`, `max`, `clamp`, `pow`, `sqrt`, `log`, `log10`,
  `exp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `hypot`.
- Comparisons: `==`, `!=`, `<`, `<=`, `>`, `>=`.
- Boolean operations: `and`, `or`, `not`, `xor`. `and` and `or` reduce only
  operands reached by short-circuit evaluation.
- Bitwise operations: `bit-and`, `bit-or`, `bit-xor`, `bit-not`, `bit-shl`,
  `bit-shr`, `bit-sar`, `bit-rol`, `bit-ror`, `bit-cast`, `host-endianness`.
- Optional bitwise operations (unless `LISPICO_NO_BITWISE_EXTRAS` is
  defined): `bit-count`, `bit-clz`, `bit-ctz`, `bit-test`, `bit-set`,
  `bit-clear`, `bit-toggle`, `bit-reverse`, `bit-bswap`.
- String operations: `str`, `str-from-chars`, `str-len`, `str-size`,
  `str-char`, `str-slice`, `str-take`, `str-drop`.
- Type conversion: `type` (both the target type and the operand).
- Environment access: `has-env-var`, `read-env-var` (including an optional
  default value).
- Namespace inspection: `kind-of`, `define-ref` (the string key, not the
  bound AST).
- Explicit reduction: `descend`.
- Standalone operations: `define-reduced`, `local-define-reduced` (key and
  initializer), `undefine` (name), `include` (path), `instruction`
  (name and arguments), `macro-assert` (condition and diagnostic string
  fragments, even on success), `error` (string fragments).

**Syntax-consuming functions** do not implicitly reduce the inspected,
stored or substituted AST:

- `type-of`, `stringify`, `show` — inspect AST, regardless of whether it
  could be reduced.
- `error-poly` — stringify unreduced syntax fragments and fail parsing.
- `expr-size`, `expr-is-seq` — inspect the immediate children or sequence
  kind of an unreduced expression.
- `expr-flatten-seq` — flatten nested sequences without reducing their AST.
- `expand` — substitute a bound AST; a surrounding value-consuming
  function may subsequently reduce it.
- `seq` — splice sibling expressions without reducing them to values.
- `macro-defer` — register body syntax for later structural processing.

Explicit reduction and substitution wrappers are still recognized by
syntax inspection. Structural processing of a body can execute authored
parse-time functions; it is not the same as reducing a body to a value.

Confetti’s `id`, `expr` and other translation helpers are not native
parse-time functions. They are processed before AST storage, including
within the initializer of a definition. For example:

```confetti
define "FOO" {expr {id smth; id 1; id 2}}
```

stores the Lispico expression `(smth 1 2)`.

**Mixed-operand functions** reduce particular operands but preserve others:

| Function                           | Reduced operands            | Preserved syntax                        |
| ---                                | ---                         | ---                                     |
| `define`, `local-define`           | Name                        | Initializer                             |
| `macro`                            | Name                        | Parameters and body                     |
| `expand-macro`                     | Name                        | Actual arguments                        |
| `macro-get-arg`                    | Index                       | Selected argument, in syntax contexts   |
| `expr-get`                         | Index                       | Inspected expression and selected child |
| `get`                              | Computed key, if needed     | Name key or retrieved AST               |
| `expand-from`                      | String key                  | Retrieved AST                           |
| `macro-if`                         | Condition                   | Selected branch                         |
| `macro-repeat`                     | Count                       | Body                                    |
| `macro-while`                      | Condition on each iteration | Body                                    |
| `when-defined`, `when-not-defined` | Lookup key                  | Selected body                           |

For `get`, `macro-get-arg`, `expr-get` and `expand-from`, the surrounding
context determines whether retrieved syntax is reduced. An inspection
function preserves a direct ordinary call to `get` as an expression; use
`descend` to invoke it there.
`macro-get-arg` and `expr-get` are explicit substitution wrappers, so their
indices are resolved even in syntax inspection. An authored `expand-macro`
can capture its expanded AST in syntax inspection or pass it to a value
consumer for reduction. Reduction never updates the stored AST of a
definition or argument.

The three string queries share their runtime counterparts’ implementations
and return `u32` values. `str-len` counts bytes before the
first NUL (or all bytes when there is no NUL); `str-size` counts all
bytes, including embedded NULs. `str-char` reads an unsigned byte at a
zero-based `u32` index, including NUL bytes and bytes after them. As with
`str-char`, the index may be omitted only for a one-byte string, in which
case it defaults to zero. An out-of-bounds index fails parsing. These are
byte operations, not Unicode code-point operations. All operands are
resolved dynamically.

`str-from-chars` accepts zero or more `u32` byte values in the inclusive
range `0`–`255`. It constructs a string containing those bytes in order,
including embedded NULs and bytes that are not valid standalone UTF-8.
With no arguments it produces an empty string. Invalid types and values
outside the byte range fail parsing; there is no implicit conversion or
truncation. At runtime the same function allocates a new mutable string.
The usual runtime argument-count limit applies there; at parse-time the
number of bytes is bounded by the parser’s string and storage limits.

`str-slice` selects `LENGTH` bytes starting at the zero-based index `FROM`;
`str-take` selects the first `N` bytes and `str-drop` skips the first `N`
bytes. All indexes and counts must be `u32`. Out-of-bounds ranges fail
parsing rather than being clamped. Empty ranges are valid, including at the
end of a string. Embedded NULs count as ordinary bytes. These functions
share the runtime range validation, but parse-time results are independent
literal strings, not borrowed runtime views. None of these operations
modifies its operands.

```confetti
define "LOWER" {descend {str-char "a"}}
define "UPPER" {descend {LOWER - 32}}
define "LETTER" {descend {str-from-chars UPPER}}
println {descend LETTER} # A
```

Both environment functions resolve their operands during parsing and return
a value. The key must be a nonempty string without `=` or embedded
NUL bytes. `has-env-var` returns a `u32` boolean, including true for an
existing empty value. `read-env-var` returns a string snapshot; its
optional string default is used for absent or empty values. Without a default,
an absent variable fails parsing, whereas an existing empty value returns
`""`. A supplied default is resolved and validated even when it is not used.
Default strings preserve embedded NUL bytes. Neither function changes the
process environment. The emitted values do not read the environment again
at runtime.

```confetti
define "KEY" {descend {str "HO" "ME"}}
descend {has-env-var KEY}
descend {read-env-var KEY "/"}
```

`macro-assert` is a parse-time assertion, not a value-producing function.
Structural directives (`include`, `instruction`, `macro`, `expand-macro`,
`when-defined`, and `when-not-defined`) use parse-time evaluation for their
name, path and value operands. Their argument declarations and bodies retain
their syntax-specific expansion rules.

The following additional internal functions share their spelling with runtime
operations. They also evaluate during parsing only in parse-time contexts:

| Internal parse-time function         | Meaning                                          |
| ---                                  | ---                                              |
| `==`, `!=`                           | Strict literal equality/inequality.              |
| `<`, `<=`, `>`, `>=`                 | Strict literal ordering.                         |
| `and`, `&&`                          | Lazy, left-to-right conjunction.                 |
| `or`, `\|\|`                         | Lazy, left-to-right disjunction.                 |
| `not`                                | Logical negation of one numeric operand.         |
| `xor`                                | True _iff_ an odd number of operands are truthy. |
| `+`, `-`, `*`, `/`, `div`, `mod`     | Basic numeric arithmetic.                        |
| `floor`, `ceiling`, `round`, `trunc` | Numeric rounding.                                |
| `abs`, `min`, `max`, `clamp`         | Numeric magnitude and bounds.                    |
| `pow`, `sqrt`, `log`, `log10`, `exp` | Powers, roots and logarithms.                    |
| `sin`, `cos`, `tan`, `asin`, `acos`  | Trigonometric functions.                         |
| `atan`, `atan2`, `hypot`             | Trigonometry and vector magnitude.               |

`not` and `xor` share their runtime implementations, including numeric
truth conversion and diagnostics. Unlike `and` and `or`, they eagerly
resolve all operands from left to right. Numeric types may be mixed, and
both operations return normalized `u32` booleans. Empty `xor` is false;
`not` requires exactly one operand. The runtime argument capacity does
not apply to parse-time `xor`. A skipped operand of an outer `and` or `or`
is still not evaluated. Ordinary `not` and `xor` calls remain runtime calls.

```confetti
descend {not false} # 1
descend {xor 1 -2 0.5} # 1
macro-assert {not {xor true true}}
```

All 27 mathematical operations share their calculation and validation with
runtime stdlib. Their argument counts, strict numeric types, left-to-right
arithmetic, overflow checks and finite-value behavior are unchanged. In
particular, unsigned basic arithmetic wraps modulo 2³², signed overflow
fails, and operations that permit non-finite `f32` results at runtime also
permit them during parsing. No runtime argument capacity limit applies to
parse-time arithmetic. The arguments are resolved eagerly from left to right.
Generated numeric results have canonical spelling and retain their exact
typed bits; they are not reparsed from decimal text.

The [bitwise operations](#bitwise-operators) also use the shared parse-time
numeric evaluator. `bit-cast` and other bitwise functions remain runtime calls
outside a parse-time expression; use `descend` to emit their values.

```confetti
define "MASK" {descend {1 << 7}}
macro-assert {MASK == 128}
descend {MASK | 15}
descend {bit-cast f32 0x3F800000}
```

```confetti
define "CAPACITY" {descend {80 * 25}}
macro-assert {CAPACITY == 2000}
descend {CAPACITY + 1}
descend {type s {2 ** 10}}
```

The existing `%` and `**` syntax lowers to `mod` and `pow`, respectively.

Unsupported runtime functions are rejected, except for raw call syntax in
type classification. Numeric zero is false and nonzero is true; empty
`and` is true and empty `or` is false. A predicate
or conversion in a skipped operand is not executed. The same applies to
mathematical operations.

`kind-of` accepts one expression resolving to a nonempty string without
embedded NUL bytes. It returns the visible symbol kind, including temporary
macro arguments. It does not accept a name literal; use `stringify` to
convert name syntax to a string. `when-defined` and `when-not-defined`
observe the same namespace. The result is independent of the stored value.
`type-of` returns a `u32` AST type identifier, not a boolean.

```confetti
define "FLAG" {descend false}
2 + descend {id {kind-of {str "FL" "AG"} != empty-kind}} # 3
descend {id {kind-of "FLAG" == empty-kind}} # 0
define "KEY" {descend {type name "FLAG"}}
descend {id {kind-of {stringify KEY} != empty-kind}} # 1
descend {
  id {kind-of {stringify {descend {type name "MISSING"}}} == empty-kind}
} # 1
define "TYPE" {descend i32}
descend {type TYPE 42}
descend {type {get "s"; 42}} # "42"
descend true # 1
descend false # 0
```

The parser initially defines these ordinary parse-time values:

| Name             | `u32` value               |
| ---              | ---:                      |
| `u32`            | 1 (`TYPE_U32`)            |
| `i32`            | 2 (`TYPE_I32`)            |
| `f32`            | 3 (`TYPE_F32`)            |
| `s`              | 4 (`TYPE_STRING`)         |
| `name`           | 100 (parse-time only)     |
| `expr`           | 101 (classification)      |
| `true`           | 1                         |
| `false`          | 0                         |
| `empty-kind`     | 0 (`SYM_EMPTY`)           |
| `var-kind`       | 1 (`SYM_VARIABLE`)        |
| `native-fn-kind` | 4 (`SYM_NATIVE_FUNCTION`) |
| `macro-kind`     | 200 (parse-time only)     |

The following thirteen numeric constants are also initially defined, using
exactly the same typed C values as runtime stdlib registration:

| Name               | Type  | Value          |
| ---                | ---   | ---            |
| `pi`               | `f32` | π              |
| `e`                | `f32` | Euler’s number |
| `byte-order-le`    | `u32` | 1              |
| `byte-order-be`    | `u32` | 2              |
| `u32-min`          | `u32` | 0              |
| `u32-max`          | `u32` | 4_294_967_295  |
| `i32-min`          | `i32` | -2_147_483_648 |
| `i32-max`          | `i32` | 2_147_483_647  |
| `f32-min`          | `f32` | `-FLT_MAX`     |
| `f32-max`          | `f32` | `FLT_MAX`      |
| `f32-min-positive` | `f32` | `FLT_MIN`      |
| `f32-true-min`     | `f32` | `FLT_TRUE_MIN` |
| `f32-epsilon`      | `f32` | `FLT_EPSILON`  |

Macros and global definitions replace one another under the same name.
`undefine` removes the visible local definition first, or otherwise removes
the global binding, including a macro or native parse-time function. An
overridden initial global binding does not reappear. Macro arguments shadow
older global bindings, and newer global bindings shadow arguments until
removed. Local definitions take precedence over both. An active macro
invocation retains its original definition through
its deferred operations, even when replaced or removed during expansion.

All native parse-time functions have kind `native-fn-kind`. A standalone
function such as `when-defined` or `macro` cannot be invoked in a parse-time
value expression. Overriding a native function prevents invoking its
original implementation. Runtime functions are independent of this namespace.

CLI and host definitions override these initial values. Source `define`
and `undefine` can replace or remove them; they are not reserved names.
`type-of` inspects the supplied or stored AST without reducing expression
lists, even when they are valid parse-time expressions. A direct unbound
name, macro or native parse-time function causes a parse-time failure; use
`kind-of` to inspect symbol kinds. A bound AST containing a name remains
`name` regardless of whether that name is defined. Explicit `descend`
requests reduction. `expr` is an AST classification, not a conversion
target or CLI definition type. Initial type identifiers are independent of
their runtime counterparts. The numerical identifiers remain unchanged if
their initial bindings are overridden.

```confetti
define "FOO" 42
macro "inspect" args x {
  macro-assert {id {type-of x == name}}
  macro-assert {stringify x == "FOO"}
  macro-assert {id {type-of {macro-get-arg 0} == name}}
  macro-assert {id {type-of {descend x} == u32}}
}
expand-macro "inspect" FOO
```

The type identifier `expr` is a normal parse-time value, distinct from
Confetti’s `expr { … }` translation helper. In positions that expect a
standalone source expression, use `id expr` to refer to the identifier.

```confetti
define "TYPE" {descend u32}
descend {id {type-of {descend {123 < 321}} == TYPE}} # 1
descend {id {type-of {descend {123 < 321}} != 3}} # 1
arr-new "foo" {descend u32; 16}
define "ARR-TYPE" {descend u32}
arr-new "bar" {descend ARR-TYPE; 16}
```

All six comparison operators are **type-strict**, just like the Lispico
runtime operators. For numeric literals, comparisons require two operands
of the **same** `u32`, `i32`, or `f32` type. Comparing `123` with `123.0`
causes a parse-time failure, not a false result and not an implicit cast.
String literals compare their actual bytes using the evaluator’s
`memcmp()`-then-length logic, including embedded `\0` bytes. A number
versus string, or any other incompatible type combination, also fails during
parsing **if reached**.

Inside parse-time comparisons, bare operands such as `left` and `right`
refer to declared macro parameters or local or global definitions, not
standalone unquoted name literals. Resolved literal values may be compared
when their types match, including names with `==` and `!=`, which compare
their exact spelling. A bare operand without a binding or definition is a
parse-time error; it is not an implicit runtime variable reference.

Ordering a supplied `name` is unsupported. To order names, or compare the
text of a name against a string literal, use `stringify`; diagnostics
for unsupported name ordering should recommend it. For example:

```confetti
macro "check" args left right seq {
  macro-if {
    id {type-of left == name} && id {type-of right == name}
  } then {
    macro-if { left == right } then {
      println "Same name"
    }
  }
}

macro "check-spelling" args value seq {
  macro-if { stringify value == "foo" } then {
    println "Argument spells foo"
  }
}
```

Explicit conversions use `type` within parse-time expressions:

```confetti
macro "compare" args left right seq {
  macro-if { id {type-of left == u32} && id {type-of right == f32} } then {
    macro-if { type f32 left < right } then {
      println "The first value is smaller"
    }
  }
}
```

The conversion has exactly the runtime `(type)` conversion semantics,
including bounds checks and numeric formatting; the comparison is then
strict between two `f32` literal values. Parse-time `type` never invokes
the runtime evaluator.

#### `stringify`, `type`, and `show`

All three functions accept parse-time values, including raw names where
applicable, bound macro arguments and supported internal function results.
They do not execute runtime-only calls or look up runtime variables.

All three syntax inspectors (`type-of`, `stringify` and `show`) resolve a
directly referenced name to its visible binding without further reduction.
Unbound names, macros and native parse-time functions cause parse-time
failures. A stored or supplied name AST remains syntax even if unbound.
Use `{descend {type name "foo"}}` to construct an explicit name literal,
or `kind-of` to inspect namespace bindings.

`stringify ARG` converts a name, existing string, numeric literal or
unreduced expression tree to a string literal. Direct numeric literals
retain the **exact original source spelling**, including underscores,
signs, and exponent notation:

```confetti
macro "freeze-target" args target {
  freeze { descend {stringify target} }
}
str-new "smth" 1
expand-macro "freeze-target" smth
# Expands to: (freeze "smth")

macro "print-number-spelling" args value {
  println { descend {stringify value} }
}
expand-macro "print-number-spelling" 1_000_000
# Expands to: (println "1_000_000")
```

Unreduced expression trees use the native Confetti expression renderer
shared with `--debug-expressions`, without evaluating or emitting their
contents. Nested literals use the renderer’s canonical source spelling,
escaping and reconstruction rules. Directly supplied expressions are
rendered without reduction, just like stored and substituted expressions.
Use `descend` to explicitly reduce an expression before stringifying it.

```confetti
define "FOO" {println "Hello"}
define "ITEMS" seq {1; 2; 3}
define "EMPTY" {seq {}}
descend {stringify FOO} # "println \"Hello\""
descend {stringify ITEMS} # "1\\n2\\n3"
descend {stringify EMPTY} # ""
```

A stored sequence is rendered as separate directives, one per line,
without a `seq` wrapper or trailing newline. Nested sequence wrappers at
the sequence level are flattened; empty sequences contribute no text.
Inside a call, `stringify` and `error-poly` preserve each structural
sequence argument, including `seq {}`. For example, `song seq { id a-minor }`
renders in the nested form `song { seq { id a-minor } }` with line breaks.
Both `define NAME seq {…}` and `define NAME {seq {…}}` store sequences
with the same rendering. A flag definition renders as `"1"`.

`type TYPE VALUE` is a conversion within parse-time expressions.
Use `descend` to emit its resulting typed literal into the Lispico tree.
Its conversions, range checks, numeric truncation, and string formatting
match runtime `(type)` for scalar types. `TYPE` is a parse-time expression
resolving to a supported `u32` type number. Initial type
definitions, macro parameters, and computed type identifiers all work.
The `name` target is parse-time only and converts strings into name
expressions. Unquoted names are not runtime variable references and cannot
be converted to scalar values; use `stringify` for their text. For
example:

```confetti
var "signed" { descend {type i32 123} }
var "text" { descend {type s 1_000_000} }
# The second initializer becomes "1000000", without underscores.

macro-if { 123 == type u32 123.0 } then {
  println "Values match after explicit conversion"
}
```

The `name` target produces an ordinary `EXPR_NAME` from a string, without
looking up the symbol during parsing. For example:

```confetti
var "smth" 42
assert {id {descend {type name "smth"}} == 42}
assert {id {descend {type name {str "sm" "th"}}} == 42}
assert {descend {stringify {descend {type name "smth"}}} == "smth"}
macro "invoke" args op {op 1 2}
assert {expand-macro "invoke" {descend {type name "+"}} == 3}
```

The string must be nonempty, shorter than `SYMBOL_NAME_SIZE` in bytes, and
contain no embedded NUL. It is a symbol key, not source to reparse; keys
such as `"a b"` and `"123"` work if defined through string-based symbol
operations. The ordinary runtime name resolution rules apply, including
undefined variables and reserved names such as `empty`. Generated names
can be forwarded through macros, inspected by `type-of`, compared with
other names, or emitted via `descend`. They are not a new runtime type.
Generating a name does not reparse it as a new parse-time operation.

`show ARG` inspects a literal or unreduced expression tree, like `type-of`
and `stringify`. It returns a type-aware string without the runtime
`SYM_VARIABLE` wrapper. Numbers preserve their original source spelling;
strings use the runtime value formatter’s quoted and escaped representation.
Expression trees use the same Confetti renderer as `stringify`, enclosed
in `TYPE_EXPR(…)`. Unlike `stringify`, `show` preserves structural `seq`
wrappers, including nested and empty sequences. A raw list headed by the
name `seq` instead renders as `expr {id seq; …}` (with the usual multiline
formatting). Capturing an expansion of multiple expressions produces a
new sequence; previously expanded wrappers are not reconstructed.

| Argument                      | Resulting string content  |
| ---                           | ---                       |
| `123_000`                     | `TYPE_U32(123_000)`       |
| `-1_000`                      | `TYPE_I32(-1_000)`        |
| `1.25e+3`                     | `TYPE_F32(1.25e+3)`       |
| `"foo"`                       | `TYPE_STRING("foo")`      |
| `foo` (unbound direct name)   | Parse-time failure        |
| `foo` (supplied name AST)     | `TYPE_NAME(foo)`          |
| `{descend {type name "foo"}}` | `TYPE_NAME(foo)`          |
| `{type i32 123}`              | `TYPE_EXPR(type i32 123)` |
| `{descend {type i32 123}}`    | `TYPE_I32(123)`           |
| `{println "x"}`               | `TYPE_EXPR(println "x")`  |
| `{seq {}}`                    | `TYPE_EXPR(seq {})`       |

Use `descend` to request reduction explicitly. Direct, stored and supplied
expression trees follow the same inspection rules. Nested macro forwarding
preserves numeric literal types and original spellings until an explicit
transformation changes them. After `show` or `stringify`, the receiving
macro sees an `s` literal; after a reduced `type i32` call, it sees an `i32`
literal.

#### Variadic parse-time `error`

`error [STRING-EXPR…]` accepts **zero or more** parse-time string expressions.
Their contents are concatenated **without separators** into one immediate
parsing diagnostic, rather than a runtime `fail`. With no arguments, `error`
reports the default message `Parse-time error`. Literal strings, substituted
string arguments (including nested forwarding), and string-producing
literal transformations are supported.
Non-string results and unsupported runtime-only calls are rejected.
Parse-time `str` and `type` use their parse-time implementations.

```confetti
error "Expected " "a supported configuration" "."
# Parsing fails with: Expected a supported configuration.
```

```confetti
when-defined "UNSUPPORTED" {
  error "This build configuration is unsupported"
}

macro "reject" args message {
  error "Unsupported: " message
}
expand-macro "reject" "configuration"
# Parsing fails with: Unsupported: configuration
```

`error` works at top level, in nested argument blocks, in macros, in included
files, and in selected `when-defined` or `when-not-defined` branches. An
unexpanded macro body or an unselected parse-time branch does not trigger it.
A runtime `if` does not suppress `error` in either branch. No runtime
function is registered for `error`, and no runtime expression is emitted.
The shared Lispico implementation preserves source diagnostics, include
and available expansion traces, and cleans partial program state on failure.
Empty string fragments are permitted, and `error ""` reports an empty message.
The diagnostic is bounded by `ERR_MSG_SIZE`, with an embedded NUL terminating
its visible message, just as in Lispico. All arguments are validated even
when the message has been truncated.

`error` accepts string-valued parse-time expressions directly. As with
ordinary Confetti calls, multiple expression arguments can share one native
argument block. A trailing block ends the directive; do not interleave
separate trailing blocks and inline arguments. For example:

```confetti
error {
  "Expected at least "
  type s 100
  " elements."
}
# Parse-time error: Expected at least 100 elements.
```

#### Polymorphic parse-time `error-poly`

`error-poly [EXPR…]` concatenates the native parse-time `stringify`
representation of every argument without separators, then fails parsing.
Unlike `error`, it inspects unreduced syntax, preserving original numeric
spellings, names and ASTs. Use an explicit `descend` for reduced values.

```confetti
error-poly {"Expected "; id 1_000; ", got "; descend {20 + 22}}
# Parsing fails with: Expected 1_000, got 42
```

All diagnostic rules of `error` apply, including the default message with
no arguments, truncation at the first embedded NUL or `ERR_MSG_SIZE` limit,
and validation of every argument even after truncation. No runtime function
is registered. `error-poly` uses the native stringification implementation,
independently of the visible `stringify` binding.

#### Parse-time `macro-assert`

`macro-assert COND [STRING-EXPR…]` requires a numeric parse-time condition,
followed by zero or more parse-time string expressions. Numeric zero is
false and nonzero is true. Every message fragment is resolved and validated
in encounter order even when the assertion succeeds, like runtime `assert`.
An argument block permits the condition and message to contain nested
parse-time expressions without invoking the runtime evaluator.

```confetti
define "LIMIT" 100
macro-assert {LIMIT > 0}
macro-assert {get "LIMIT" == 100; "Unexpected limit"}
macro-assert {
  LIMIT < 10
  "Expected less than 10, got "
  type s LIMIT
}
# (macro-assert) assertion failed: Expected less than 10, got 100
```

A successful assertion emits no runtime expression or metadata and does
not itself prevent a later `include-once` declaration. A false condition
stops parsing with `(macro-assert) assertion failed`, followed by `: ` and
the concatenated message if any fragment is nonempty. Diagnostics use the
same source locations, expansion traces, NUL handling, truncation, and
failure cleanup as `error`. Unexpanded macros and unselected parse-time
branches do not trigger assertions; a runtime `if` does not suppress them.
`macro-assert` is not a literal-producing expression or a runtime function.

A conditional diagnostic can use `macro-if`:

```confetti
macro "require-u32" args value seq {
  macro-if { id {type-of value != u32} } then {
    error {
      "Expected u32, received "
      show value
      "."
    }
  }
}

expand-macro "require-u32" -1_000
# Parse-time error: Expected u32, received TYPE_I32(-1_000).

error { "Expected at least "; type s 100; " elements." }
# Parse-time error: Expected at least 100 elements.
```

#### Reusable `seq`

A standalone `seq { … }` is a general parse-time splice at its position in
an expression list. `seq` may also explicitly name the already scope-free
body of `when-defined`, `when-not-defined`, and `macro` declarations:

```confetti
when-defined "DEBUG" seq {
  println "One"
  println "Two"
}

macro "log-twice" args value seq {
  println value
  println value
}

macro "scoped-log-twice" args value do {
  println value
  println value
}
```

The first macro emits two sibling expressions; the second emits one
ordinary `(do …)` expression. Existing plain `{ … }` macro and conditional
bodies retain their scope-free behavior, and no new implicit scope is added.

`seq {}` emits no expressions. Nested splices flatten into the surrounding
expression list, retaining each child’s source location. In an ordinary
argument list, write the splice as a child of the argument block:

```confetti
+ 1 {
  seq {2; 3}
  seq {}
}
# Expands to Lispico: (+ 1 2 3)

1 + {seq {2; 3}}
# The grouping block contains one source expression, but emits two operands.
```

The original source-level restrictions on grouping blocks remain: a block
such as `id {1; 2}` is invalid, but `id {seq {1; 2}}` contains one source
expression and emits two siblings. Runtime arity validation applies to the
expanded call. Native Confetti block nesting limits still apply to `seq`.
Like the existing conditions, `seq` does not add a runtime scope or count as
an ordinary source expression for `include-once`; its children are processed
in source order. The keyword is recognized in call position, not when
supplied as a bare literal name in an ordinary argument list.

#### `macro-defer` for deferred macro expansion

`macro-defer { EXPR; EXPR; … }` registers zero or more expressions with the
current macro expansion invocation. Registration emits nothing and does not
resolve or expand its operands. The source must still satisfy the frontend’s
syntax rules. An empty registration is a no-op inside an active expansion.

After the ordinary macro body has expanded, deferred blocks run in reverse
registration order (LIFO), like runtime `defer`. Each block processes its
expressions in their original source order, like `seq`. Any emitted runtime
expressions are appended as siblings to the invocation’s output, even if
the registration appeared inside an ordinary `do` or argument list.

```confetti
macro "calculate" args a b {
  define "temporary" {descend {a + b}}
  macro-defer {undefine "temporary"}
  descend {temporary * 2}
}

expand-macro "calculate" 10 20
macro-assert {id {kind-of "temporary" == empty-kind}}
# Emits the literal 60 and removes the temporary definition.
```

Ordinary `define` remains global: removing a global temporary definition
does not restore an earlier global value. Use `local-define` for automatic
invocation-local cleanup after all user defers. Deferred expressions resolve
parameters and definitions
when they run, including changes made after registration. Each invocation
has its own stack; nested invocations finish their own defers before
returning to their caller. A registration encountered through argument
substitution or an included file belongs to the currently expanding macro.
Deferred syntax retains its source locations and binding environment; any
generated includes use the invocation’s expansion context.

Registration outside an active macro or while its own stack is being drained
is a parse-time error. A deferred expression may expand a nested macro with
its own defers. Unselected branches do not register defers. If the body or a
deferred expression fails, parsing stops immediately, remaining defers are
not expanded, and all owned temporary storage is wiped and freed. No runtime
defer entries or runtime scopes are created by registration.

## Translation rules

Confetti supplies the complete structural AST. Lispico Confetti interprets
directives and their arguments as Lispico expressions:

| Confetti                  | Lispico                | Meaning                                       |
| ---                       | ---                    | ---                                           |
| `message`                 | `(message)`            | Call a function without arguments             |
| `id message`              | `message`              | Use a symbol’s value                          |
| `id 123`                  | `123`                  | Explicitly pass through a literal             |
| `123`                     | `123`                  | Standalone numeric literal                    |
| `"hello"`                 | `"hello"`              | Standalone quoted string literal              |
| `-123.5`                  | `-123.5`               | Standalone signed numeric literal             |
| `println message`         | `(println message)`    | Call a function with an argument              |
| `var "x" {gc}`            | `(var "x" (gc))`       | A block supplies a call argument              |
| `str {"a"; "b"}`          | `(str "a" "b")`        | Standalone literals supply separate arguments |
| `str {id "a"; id "b"}`    | `(str "a" "b")`        | Explicit `id` remains supported               |
| `str "a" {id "b"}`        | `(str "a" "b")`        | Block subdirectives supply separate arguments |
| `str "a" "b"`             | `(str "a" "b")`        | Plain arguments                               |
| `str {}`                  | `(str)`                | Empty block supplies no arguments             |
| `str`                     | `(str)`                | Empty block supplies no arguments             |
| `str do {id "a"; id "b"}` | `(str (do "a" "b"))`   | Explicit sequence is one argument             |
| `id {gc}`                 | `(gc)`                 | Pass the result of a nested call through      |
| `1 + 2`                   | `(+ 1 2)`              | Infix operator directive                      |
| `+ 1 2`                   | `(+ 1 2)`              | Ordinary prefix operator directive            |
| `operator {+}`            | `+`                    | Bare operator name (not a call)               |
| `1 + 2 + 3`               | `(+ 1 2 3)`            | Chain the same arithmetic operator            |
| `100 % 30 % 8`            | `(mod (mod 100 30) 8)` | Binary, left-associative modulo               |
| `% 10 3`                  | `(mod 10 3)`           | Prefix modulo call                            |
| `2 ** 3 ** 2`             | `(pow (pow 2 3) 2)`    | Binary, left-associative exponentiation       |
| `** 2 3`                  | `(pow 2 3)`            | Prefix exponentiation call                    |
| `1 && 0 && 1`             | `(and 1 0 1)`          | Short-circuit logical AND                     |
| `0 \|\| 1 \|\| 0`         | `(or 0 1 0)`           | Short-circuit logical OR                      |
| `do { … }`                | `(do …)`               | Explicit sequence                             |
| `i = 0`                   | `(set "i" 0)`          | Set an existing variable                      |
| `foo[n]`                  | `(arr-get "foo" n)`    | Read an array element                         |
| `foo[n] = x`              | `(arr-set "foo" n x)`  | Write an array element                        |
| `$foo[n]`                 | `(str-get "foo" n)`    | Read a string byte                            |
| `$foo[n] = x`             | `(str-set "foo" n x)`  | Write a string byte/range                     |

Quoted arguments represent string literals, while bare names represent
symbol references. Numeric arguments use Lispico’s existing numeric parser.
For example:

```confetti
var "name" "World"
println name
println "name"
```

```lisp
(var "name" "World")
(println name)
(println "name")
```

### Binary numeric output

The desktop interpreter registers Lispico’s optional `stdlib-print-bytes`
module. Mix `u32`, `i32`, `f32` and numeric arrays in a single call.
Each number contributes four bytes. Arrays contribute their elements in
order, with no length prefix or separators.

```confetti
# Three little-endian floating-point samples (12 bytes).
print-bytes-le 0.0 {arr 0.25 -0.25}
```

`print-bytes` uses native byte order. Add `-le` or `-be` to specify the
byte order of each number. The same suffixes work with `eprint-bytes`
(stderr), `println-bytes` and `eprintln-bytes`. Both newline variants
accept zero arguments and append one `0x0A` byte. For raw audio, use
`print-bytes-le` with an `f32le` consumer and keep diagnostics on stderr.

#### Writing binary files

Use `write-file-bytes` to create or truncate a file and
`append-file-bytes` to append, creating the file if needed. Both take
a filename followed by one or more numbers or numeric arrays. The
unsuffixed functions use native byte order. Add `-le` or `-be` for a
specific byte order, just as with `print-bytes`.

```confetti
write-file-bytes-le "audio.f32le" 0.0 {arr 0.25 -0.25}
append-file-bytes-le "audio.f32le" 0.0
```

The resulting file contains four little-endian 32-bit floating-point
samples (16 bytes). The desktop interpreter registers these functions
through Lispico’s optional `stdlib-file-io-bytes` module.

### Standalone literal directives

A directive consisting of **exactly one** quoted string or numeric literal,
without an attached block, translates directly to that Lispico value. This
works at the root of a source file, inside ordinary argument blocks, inside
function and macro bodies, and inside an explicit `do` scope. The original
`id` form remains valid, but is no longer needed just to emit a literal.

```confetti
fn "add" {
  args {
    "left"
    "right"
  }
  left + right
}

fn "answer" {
  321
}

assert {add 20 22 == 42}
assert {id {answer} == 321}

str {"Hello"; " "; "world"}
123
"test"
123.321
-123
-123.321
```

These forms translate to the corresponding literal expressions, not to
zero-argument calls. Lispico requires an `EXPR_NAME` as a call head, and a
numeric or string literal cannot serve as one. Consequently, a quoted-only
or numeric-only directive cannot be confused with a function call. Ordinary
bare names retain their existing behavior: `foo` calls `(foo)`, while
`id foo` references the variable `foo`. An expression like `123 + 2` remains
an infix call, and `+ 1 2` remains a prefix call, rather than a standalone
literal. Invalid attempts to call literals, such as `"hello" 123` or
`123 {5}`, are still rejected.

This also simplifies argument blocks that previously needed an `id` per
literal, for example:

```confetti
some-fn-call 123 {2 + 3; 5; "foo"; 6}
```

The block supplies four distinct arguments, without introducing a `do` scope.
See `examples/standalone-literals.confetti` for executable examples.

### Reading the previous result with `_`

A bare `_` in a value position translates to the Lispico call
`(last-val)`, just like `id { last-val }`. Use it as a complete expression,
an operand, a function argument, or an index such as `items[_]`.

```confetti
fn "double" immutable-args n { n * 2 }

with-context 123 {
  _ + 10
  double _
  assert { _ == { id { 123 + 10 } * 2 } }
  assert { id { get-context } == 123 }
}
```

The first `_` reads 123. The addition produces 133, so `double _` returns
266. The context itself stays at 123. Each use of `_` reads the result
available at that point. For example, after a standalone `21`, the expression
`_ + _` reads 21 twice.

The same shorthand works outside `with-context`. If no previous value is
available, the usual `(last-val)` error points to the underscore.

Only the exact unquoted token `_` has this meaning. The string `"_"`, names
such as `_count`, and numbers such as `1_000` retain their meaning. To read
a variable named “_”, use `get "_"`. An assignment target still names the
variable, so `_ = _` stores the previous result in that variable.

See [the coordinate example](examples/last-val-placeholder.confetti).

### Function definitions (`fn`)

`fn` has a declaration-specific translation rule. The first argument is the
function name (a string literal, variable, or evaluated expression), and the
**last complete argument or expression is the function body**. If there are
arguments between them, their first name becomes a Lispico declaration call;
its remaining arguments become string literals. The translator does not
special-case `args` or `var-args` as declaration names: Lispico validates the
resulting declaration.

```confetti
fn "identity" args x x
fn "identity-block" args x {id x}
fn "add" args "left" right {left + right}
fn "all" var-args {id argc}
fn "named-varargs" var-args first do {
  id first
}
```

```lisp
(fn "identity" (args "x") x)
(fn "identity-block" (args "x") x)
(fn "add" (args "left" "right") (+ left right))
(fn "all" (var-args) argc)
(fn "named-varargs" (var-args "first") (do first))
```

A bare argument name such as `x` or `first` is converted to a string literal;
a quoted name such as `"left"` stays a string literal. The body is translated
normally. A final bare `x` is a variable reference, while `{id x}` makes that
expression boundary explicit. `{left + right}` groups **one** body expression
without creating an extra scope. Only `do { … }` introduces an explicit
Lispico `(do)` scope; the translator does not add one automatically.

A dynamic function name can also occupy the first native Confetti block.
Confetti then represents the following declaration/body as a neighboring
directive, which `fn` consumes as part of the definition:

```confetti
fn {str "dynamic" "-add"} args a b {a + b}
fn {str "dynamic" "-answer"} do {
  id 42
}
```

These produce `(fn (str "dynamic" "-add") (args "a" "b") (+ a b))`
and `(fn (str "dynamic" "-answer") (do 42))`, respectively.
An arbitrary declaration name also works syntactically:
`fn "example" custom a b {id a}` becomes
`(fn "example" (custom "a" "b") a)`; Lispico decides whether `custom` is a
valid declaration.

The original ordinary argument-block syntax remains supported, including
`fn "name" {args "x"; id x}` and
`fn {str "dynamic" "-name"; args "x"; id x}`. These forms are useful
when explicitly listing Lispico expressions instead of using the shorthand.
A grouped prefix operator body, such as `{+ a b c d e}`, is unambiguous
in the shorthand. For adjacent operator directives in the legacy braced
form, `id { … }` still avoids the existing infix-continuation heuristic.

### Assignment and indexed access

Assignment is translated into Lispico’s existing `(set)`, `(arr-set)`, or
`(str-set)` functions. It does not create new variables; use `(var)` first.
The assignment target becomes a **string name**, not a reference to the
target’s current value:

```confetti
var "i" 0
arr-new "numbers" u32 10
str-new "text" 10

i = 1
numbers[1] = 42
numbers[i] = 42
$text[i] = str-char "A"
```

The following **compound assignment** operators also work with scalar
variables, array elements, and indexed string bytes:

| Confetti | Lispico operation |
| ---      | ---               |
| `+=`     | `+`               |
| `-=`     | `-`               |
| `*=`     | `*`               |
| `/=`     | `/`               |
| `%=`     | `mod`             |
| `**=`    | `pow`             |
| `&&=`    | `and`             |
| `\|\|=`  | `or`              |
| `&=`     | `bit-and`         |
| `\|=`    | `bit-or`          |
| `^=`     | `bit-xor`         |
| `<<=`    | `bit-shl`         |
| `>>=`    | `bit-shr`         |

For example:

```confetti
var "number" 10
number += 2
number *= {1 + 2}
number %= 7

arr-new "numbers" u32 3
numbers[1] = 15
numbers[1] += 5

str-new "text" 3
$text[0] = 65
$text[0] += 1
```

`number += 2` lowers to `(set "number" (+ number 2))`.
`numbers[1] += 5` lowers to:

```lisp
(with-context 1
  (arr-set "numbers" (get-context)
    (+ (arr-get "numbers" (get-context)) 5)))
```

`$text[0] += 1` uses `str-set`/`str-get` in the same pattern. The arithmetic
operation is always binary for `%=` and `**=`, even though the ordinary `+`,
`-`, `*`, and `/` functions can be variadic. `&&=` and `||=` retain Lispico’s
short-circuit `(and)` and `(or)` behavior; their right-hand side is not
evaluated when it is unnecessary.

These forms preserve existing strict numeric types, bounds, mutability, and
assignment rules. In particular, `+=` does **not** concatenate whole strings
or append arrays: it applies numeric `(+)`. Indexed strings operate on `u32`
bytes and must remain in the byte range `0..255` after modification.

An indexed compound assignment is translated into a single
`(with-context INDEX SETTER)` expression. The index is evaluated **exactly
once** and both the indexed getter and setter obtain that same value via
`(get-context)`. For example:

```confetti
var "numbers" {arr 10 20 30}
numbers[] {next-index} += {1 + 2}
```

The second line translates to the equivalent of:

```lisp
(with-context (next-index)
  (arr-set "numbers" (get-context)
    (+ (arr-get "numbers" (get-context)) (+ 1 2))))
```

This works in single-expression argument blocks and within macros; it does
not introduce an implicit `(do)` scope or a temporary variable. The native
context is dynamically scoped and restores any enclosing context after the
update. The same context-based translation is used for bracket indexes such
as `numbers[i]` and for indexed strings. Ordinary indexed reads and plain
`=` assignments do not require a context wrapper. See
[`examples/compound-index-once.confetti`](examples/compound-index-once.confetti)
for side-effecting indexes, macro substitution, nested contexts, and indexed
assignments inside single-expression blocks.

An index written inside brackets is one bare numeric literal or variable
reference. Use **empty brackets and a trailing native Confetti block** for a
computed index. A plain `{ … }` index block must contain exactly one logical
expression. A `do` or `series` index block uses the last result as the index.

```confetti
numbers[] {i * 2}
numbers[] {i * 2} = 42
numbers[] {i * 2} = {i + 1}
numbers[] do {println "Indexing"; id i} += 5

$text[] {i * 2}
$text[] {i * 2} = str-char "A"
$text[] {i * 2} = {str-char "A" + 1}
```

The second line becomes `(arr-set "numbers" (* i 2) 42)`; the last line
becomes `(str-set "text" (* i 2) (+ (str-char "A") 1))`.
The explicit `do` in the fourth line introduces a **real Lispico `(do)` scope**,
not an implicit scope. Its result is the index. Compound assignments bind
that result using `(with-context)`, so even a multi-statement index is evaluated
exactly once. This works for arrays and strings, plain and compound assignment,
reads, and macro-expanded targets, including in single-expression blocks. See
[`examples/indexed-do.confetti`](examples/indexed-do.confetti).
Confetti represents `numbers[] {i * 2} = 42` as **two adjacent directives**:
the first carries the index block, and the second begins with `=` and supplies
the value. The translator combines them, similarly to its existing operator
continuations. No new expression parser is introduced.

Indexed reads are valid wherever a normal value is accepted:

```confetti
assert {numbers[i] == 42}
assert {numbers[] {i * 2} == 42}
assert {$text[i] == str-char "A"}
var "current" {numbers[] do {id i}}
```

`$text[i]` returns a `u32` **byte**, not a one-character string, matching
`(str-get)`. An indexed assignment inherits the destination function’s type
and bounds checks. Quoted names retain their literal meaning: explicit
`arr-get "foo[1]" 0` can still access an array whose name contains brackets.
To compute an assignment’s right-hand side, use `{ … }` grouping, for example
`i = {1 + 2}`. Mixed ungrouped operators have no implicit precedence.

Inside a macro, scalar and indexed targets are substituted as **bare name
expressions** before being converted to string literals. Compound assignments
follow these same rules. This applies equally to reads, writes, numeric
indices, name indices and computed-index blocks:

```confetti
macro "assign" args target value {target = value}
var "number" 0
expand-macro "assign" number 42

macro "update" args a s i {
  a[i] = 42
  a[] {id i} = 43
  $s[i] = str-char "A"
  $s[] {id i} = str-char "B"
  assert {a[i] == 43}
  assert {$s[] {id i} == 66}
}
arr-new "numbers" u32 4
str-new "text" 4
expand-macro "update" numbers text 1
```

`expand-macro "assign" number 42` emits `(set "number" 42)`. Passing
`"number"`, a numeric literal or a list instead of the bare name is a
parse-time error, even if a string contains a valid variable name. Explicit
calls such as `set "number" 42` still accept string arguments, and explicit
string literals in macro templates are never substituted. The private
quotation wrapper does not consume any runtime expression slots. See
[`examples/macro-assignments.confetti`](examples/macro-assignments.confetti)
for all supported target/index combinations and
[`examples/compound-macro-assignments.confetti`](examples/compound-macro-assignments.confetti)
for compound modifications of macro-supplied variables, arrays and strings.
The other operations are exercised in
[`examples/compound-assignments.confetti`](examples/compound-assignments.confetti).

### Native argument blocks and infix operators

An ordinary block supplies **zero or more arguments** to the enclosing
function, one for each logical expression inside it. The block is not
implicitly grouped into a `(do)`. For example:

```confetti
var "joined" {str {str "Hello"; str " world"}}
assert {joined == "Hello world"}

var "shorter" {str "Hello" " world"}
assert {shorter == joined}

var "empty" {str}
assert {empty == ""}
```

```lisp
(var "joined" (str (str "Hello") (str " world")))
(assert (== joined "Hello world"))
(var "shorter" (str "Hello" " world"))
(assert (== shorter joined))
(var "empty" (str))
(assert (== empty ""))
```

Bare variable references inside argument blocks still use `id`, the
identity special form. It passes its operand through without an additional
Lispico call, like an identity function. Quoted strings and numeric literals
can now stand alone as argument-block subdirectives, so both
`str {id "Hello"}` and `str {"Hello"}` translate to `(str "Hello")`.
`id message` passes the variable’s contents, while `message` remains a
zero-argument function call.

The preferred operator syntax is infix:

```confetti
var "answer" {1 + {2 * 3}}
assert {answer == 7}
var "difference" {20 - 5 - 3}
assert {difference == 12}
var "remainder" {100 % 30 % 8}
assert {remainder == 2}
```

```lisp
(var "answer" (+ 1 (* 2 3)))
(assert (== answer 7))
(var "difference" (- 20 5 3))
(assert (== difference 12))
(var "remainder" (mod (mod 100 30) 8))
(assert (== remainder 2))
```

There is **no operator precedence**. Each directive may use only one kind of
infix operator. Parent-child relationships in Confetti’s AST express nesting:

```confetti
# Accepted: explicit grouping
var "number" {1 + {2 * 3}}

# Rejected: mixed operators without grouping
# var "number" {1 + 2 * 3}
```

Arithmetic `+`, `-`, `*`, and `/` and logical `&&` and `||` can be chained
as variadic Lispico calls. `%` and `**` are also chainable, but each operation
lowers to a **binary** Lispico call, nested left-to-right: `a % b % c` becomes
`(mod (mod a b) c)`, while `a ** b ** c` becomes `(pow (pow a b) c)`.
Unlike exponentiation in some other languages, `**` is **left-associative**
here, just like `%`. Use `a ** {b ** c}` for right grouping. Prefix `% a b`
becomes `(mod a b)`, prefix `** a b` becomes `(pow a b)`, and `operator {%}`
and `operator {**}` produce the function names `mod` and `pow` respectively.
Comparisons `<`, `<=`, `>`, `>=`, `==`, and `!=` accept two operands only.
Other long chains are split into left-associated Lispico calls when they
exceed Lispico’s native argument capacity. Modulo and exponentiation use
Lispico’s existing strict operand types and range checks; neither introduces
C-style numeric coercions.

### Bitwise operators

These operators map directly to Lispico’s core bitwise functions:

| Confetti | Lispico         | Meaning                  |
| ---      | ---             | ---                      |
| `a & b`  | `(bit-and a b)` | AND                      |
| `a \| b` | `(bit-or a b)`  | OR                       |
| `a ^ b`  | `(bit-xor a b)` | XOR                      |
| `~ a`    | `(bit-not a)`   | Complement (prefix only) |
| `a << n` | `(bit-shl a n)` | Left shift               |
| `a >> n` | `(bit-shr a n)` | Logical right shift      |

Named calls `bit-sar`, `bit-rol`, `bit-ror`, and `bit-cast` are also
available. There is intentionally no `>>>` operator. AND, OR and XOR
accept homogeneous variadic chains; shift chains are binary and
left-associated. Prefix spellings (`& a b`, `<< a n`, etc.) and
`operator {&}`, `operator {~}`, and other operator references are supported.
There is no implicit precedence. For example, `a & {b << 4}` is valid,
whereas an ungrouped mixed infix chain is not. Complement is never an
infix continuation of the previous directive.

```confetti
var "flags" 0b0000_0011
flags |= 0x80
flags &= {~ 0b0010}
flags <<= 1
assert {flags == 258}
descend {bit-cast f32 0x3F800000}
```

Integer literals accept `0x`, `0b`, and `0o` with lowercase prefixes,
uppercase hexadecimal digits `A`–`F`, and underscores between digits.
Examples include `0xFFFF_FFFF`, `0b1010_1100`, `0o377`, and `-0xFF`.
Without a minus sign the type is `u32`; with a minus sign it is `i32`.
Leading zeros alone do not select octal. `0XFF`, `0xff`, `0B10`, and `0O7`
are invalid. Decimal floating-point syntax is unchanged. The shared
Lispico numeric parser also applies these rules to CLI integer values
and string-to-integer conversions.

The zero-argument call `host-endianness` returns `byte-order-le` (1) or
`byte-order-be` (2) as a `u32`. An ordinary call queries the execution host.
In a parse-time condition or `descend {host-endianness}`, it queries the
parsing host. Shifts and rotations give the same results on both byte orders.

The optional `bit-bswap` reverses the four bytes of one `u32` or `i32` on
either host, preserving the integer type and the bits within each byte.

```confetti
assert {bit-bswap 0x12345678 == 0x78563412}
macro-assert {bit-bswap 1 == 0x01000000}
macro-assert {bit-reverse 1 == 0x80000000}
```

Both desktop interpreters register the optional `stdlib-bitwise-extras`
module (`bit-count`, `bit-clz`, `bit-ctz`, `bit-test`, `bit-set`,
`bit-clear`, `bit-toggle`, `bit-reverse`, and `bit-bswap`). Other hosts can
omit runtime registration, or exclude the module entirely by compiling with
`-DLISPICO_NO_BITWISE_EXTRAS` and omitting its C file. See Lispico’s
bitwise operations documentation for precise operand and result types.

### Logical operators and short-circuiting

`&&` and `||` are translated directly to Lispico’s existing `(and)` and
`(or)` special forms. Unlike ordinary function calls, these forms stop
evaluating arguments when the result is already known:

```confetti
var "enabled" {1 && {0 || 1}}
assert {enabled == 1}

# These undefined calls are never evaluated.
assert {id {0 && {never-called}} == 0}
assert {id {1 || {never-called}} == 1}

# Prefix notation works too.
assert {id {&& 1 1} == 1}
assert {id {|| 0 1} == 1}
```

```lisp
(var "enabled" (and 1 (or 0 1)))
(assert (== enabled 1))
(assert (== (and 0 (never-called)) 0))
(assert (== (or 1 (never-called)) 1))
(assert (== (and 1 1) 1))
(assert (== (or 0 1) 1))
```

As with arithmetic, there is no implicit precedence or mixing of infix
operators. `1 && 0 || 1` is invalid: use `1 && {0 || 1}` or
`id {1 && 0} || 1` inside a block, depending on the intended grouping.
See [the logical example](examples/logical.confetti) for executable tests,
including nested expressions and long chains.

Infix directives work at the top level too, including with Lispico’s
`last-val` function:

```confetti
1 + 2
last-val
```

This returns `TYPE_U32(3)`. The regression examples also cover top-level
`id {1 + 2}`, composed `id` expressions, and long arithmetic chains.

Prefix calls are still supported: they are just ordinary Confetti directives.
The [prefix example](examples/prefix.confetti) demonstrates both forms:

```confetti
var "two" {+ 1 2}
var "six" {+ 1 2 3}
```

```lisp
(var "two" (+ 1 2))
(var "six" (+ 1 2 3))
```

### `id` and neighboring operator directives

Confetti allows a new directive immediately after another directive’s closing
brace. The translator can therefore combine an `id` directive or an ordinary
function call with following operator directives inside the same native
block. The call may use inline arguments or a trailing argument block:

```confetti
var "numbers" {arr 10 20 30}
assert {id {arr-get "numbers" 1} == 20}
assert {type-of {3 - 2} == u32}
assert {id {2 + 3} == id 5}
sin {pi / 2.0} - 1.0
```

```lisp
(var "numbers" (arr 10 20 30))
(assert (== (arr-get "numbers" 1) 20))
(assert (== (type-of (- 3 2)) u32))
(assert (== (+ 2 3) 5))
(- (sin (/ pi 2.0)) 1.0)
```

Confetti provides neighboring subdirectives, not an opaque expression string:

```text
assert
├── id
│   └── arr-get "numbers" 1
└── == 20
```

Here `id {arr-get "numbers" 1}` provides the left operand, and `== 20`
continues the expression. The outer `id` is unnecessary when the left side
is already a function call with inline arguments or an argument block,
and `id` may optionally introduce the right operand as well. Subsequent
operator continuations must use the same operator. This is an interpretation
of Confetti’s native AST; no extra lexical scanning is involved.

Arithmetic continuations work after a plain function call with inline arguments
or a trailing block, not just `id`. For example, `sin {pi / 2.0} - 1.0`
subtracts from the result of `sin`, whereas a complete prefix call such as
`+ 1 2 3` remains a separate directive. The right operand may itself be a call
with a trailing argument block, as in
`str-size {id "Hello"} + str-size {id "world"}`. This translates to
`(+ (str-size "Hello") (str-size "world"))`, with both blocks attached to their
respective function calls. A grouped right operand also works, as in
`str-size {id "Hello"} + {str-size {id "world"}}`. A standalone prefix call such
as `+ {id 1; id 2}` remains separate. The translator distinguishes these cases
using Confetti’s native operator and operand arguments.

A logical chain can likewise continue a plain call with inline arguments
across several native directives. The following `id` block is one expression,
not a sequence. The same grouping works in parse-time expressions such as
`macro-assert` conditions:

```confetti
assert {
  id {
    is-frozen foo
    && is-frozen bar
    && is-frozen baz
  }
  "Not frozen"
}
```

This translates to
`(assert (and (is-frozen foo) (is-frozen bar) (is-frozen baz)) "Not frozen")`.
No extra `id` is required around each individual call.

**Operator continuation uses heuristics, not an explicit statement boundary.**
When neighboring Confetti directives look like an infix expression, the
translator may combine them, even when the original source separates them
with a semicolon. For example, a plain inline call or a directive with a
trailing `{ … }` block can consume a following `+ a b c d e` as an infix
continuation: the `+` is not necessarily treated as a separate prefix
function call. The translator uses the native directive structure and
operator/operand shapes to resolve such ambiguities; some complete prefix calls,
such as `+ 1 2 3`, remain separate.

**To force an operator to be called as a regular prefix function, wrap the
call in `id { … }`.** The wrapper prevents it from being mistaken for an
infix continuation of the preceding directive:

```confetti
# Ambiguous: the + can continue the preceding blocked directive.
args {foo}; + a b c d e

# Explicitly separate expressions: call + as a prefix function.
args {foo}
id {+ a b c d e}
```

For example, a function with five named arguments can use the same pattern
with the concise `fn` declaration syntax:

```confetti
fn "sum-five" args a b c d e {+ a b c d e}
```

The `id` wrapper only makes the operator call unambiguous; it does not
introduce a new Lispico scope or change the call’s arguments or result.

A named function call with inline arguments can also precede a comparison
within one directive:

```confetti
assert {div 7.5 2.0 == 3.0}
assert {div {7.5; 2.0} == 3.0}
```

Both translate to `(assert (== (div 7.5 2.0) 3.0))`. In the second example,
the two standalone numeric directives contribute distinct call arguments.
`id 7.5` and `id 2.0` remain supported, but are no longer necessary here.

The right-hand operand can likewise be a function call with inline arguments,
including calls that take enough arguments to give the operator directive an
odd number of arguments:

```confetti
var "signed" {arr {type i32 0}}
assert {arr-get "signed" 0 == type i32 0}
assert {arr-get "signed" 0 == {type i32 0}}
assert {arr-concat {arr 1 2; arr 3 4} == arr 1 2 3 4}
```

The first two assertions compare `(arr-get "signed" 0)` with `(type i32 0)`.
The third compares two array-valued calls, preserving all arguments of the
right-hand `arr` call instead of interpreting `arr` as a variable.
Between infix operators, one native argument remains an atom, while multiple
arguments form a function call. For example, `1 + type u32 2 + 3` translates
to `(+ 1 (type u32 2) 3)`. Operators still cannot be mixed without braces,
and `id` still introduces exactly one explicit operand. No new lexer or
source-level grouping is needed: these are Confetti’s existing arguments.
The final call may also use a native argument block, as in
`assert {1 == type u32 {id 1}}`; quoted operator spellings remain ordinary
arguments rather than splitting the call.

One logical argument can span multiple directives, while a subsequent
`id` starts a new argument:

```confetti
assert {
  id {str-size "Hello"} == 5
  id "Expected exactly five bytes"
}
```

```lisp
(assert (== (str-size "Hello") 5) "Expected exactly five bytes")
```

Nested calls may also appear as the **last** operand without `id`:

```confetti
assert {32 == {2 + {arr-get "numbers" 2}}}
```

```lisp
(assert (== 32 (+ 2 (arr-get "numbers" 2))))
```

An anonymous `{ … }` cannot appear at the start of a Confetti directive.
Consequently, `assert {{arr-get "numbers" 1} == 20}` is not valid Confetti;
use the explicit `id` form above.

### Sequences and expression values

Both `series` and `do` evaluate expressions from left to right and return
the final result. Each block supplies one argument to a call. A plain
argument block supplies its expressions as separate arguments.

Use `series` to keep the current scope and context. The first `_` can read
the result from before the block. Each later step sees the preceding result.
An empty `series {}` produces an empty result.

```confetti
10 + 5
series {
  _ * 2
  _ + 12
}
assert { _ == 42 }

var "i" 0
repeat series { 1 + 2; _ * 2 } series {
  local "step" 1
  i += step
}
if series { i - 3; _ == 3 } series {
  i = series { id i; _ + 1 }
} else series {
  fail "Unexpected count"
}
assert { i == 7 }
```

Use `series` wherever a runtime `do` block is accepted, including conditions,
function bodies, computed indices, assignments and trailing call arguments.
A function or loop iteration already provides a scope for `local` and `defer`.
A top-level `series` provides neither. A jump can enter a `series` at a
reachable label and skip the preceding steps.

Use `do` for a new scope. When replacing `do` with `series`, check any
`leave N` counts and the lifetime of locals and deferred work. Use `seq`
for parse-time splicing. See `examples/series-blocks.confetti`.

```confetti
var "answer" do {
  var "first" 10
  first + 5
}

do {
  println "Computed a result"
  id answer
}
```

```lisp
(var "answer" (do (var "first" 10) (+ first 5)))
(do (println "Computed a result") answer)
```

`id answer` is important when the final sequence expression should be a
symbol reference rather than a zero-argument function call. An explicit
`id {call}` also works when the expression is a nested call.

An empty ordinary block supplies no arguments; an explicit empty sequence
supplies one argument if passed to another function:

```confetti
str {}    # Equivalent to (str)
str       # Equivalent to (str)
str do {} # Equivalent to (str (do); Lispico will fail to evaluate)
do {}     # Equivalent to (do)
do        # Equivalent to (do)
```

Conditional branches are intentionally different: an `if` branch requires
exactly one source expression, or a `do` or `series` block for an empty or
multi-expression source block. Parse-time splicing can still change the
number of expressions emitted into the surrounding `if` call. Use `do` when
the expanded body must remain one scoped runtime expression.

### Strings, escapes, and NUL bytes

Confetti first processes its own escaping (a backslash escapes the following
character). Lispico Confetti then decodes surviving backslash sequences using
Lispico’s string literal rules. This applies to ordinary and triple-quoted
arguments, including inside native `{ … }` blocks.

For instance, two backslashes in Confetti source preserve one backslash for
the second stage:

```confetti
var "message" "hello\\nworld"
var "binary" "A\\0B"
var "literal" "hello\\\\nworld"
```

```lisp
(var "message" "hello\nworld")
(var "binary" "A\0B")
(var "literal" "hello\\nworld")
```

| Confetti source | Result                            |
| ---             | ---                               |
| `\\n`           | Newline (LF)                      |
| `\\r`           | Carriage return (CR)              |
| `\\t`           | Tab                               |
| `\\0`           | NUL byte                          |
| `\\xNN`         | One hexadecimal byte              |
| `\\\\`          | Literal backslash                 |
| `\\\\n`         | Literal backslash followed by `n` |
| `\\\\0`         | Literal backslash followed by `0` |

Confetti handles ordinary escaped quotes such as `\"`. The second decoder
also recognizes Lispico’s quote escape when it survives Confetti’s first
pass. Unknown or incomplete surviving escapes cause translation errors.
A hexadecimal byte escape consumes exactly two hexadecimal digits, in either
case. The literal length limit applies to decoded bytes, not the intermediate
escaped spelling.

For example, Confetti decodes `"\n"` to just `"n"`, which is **not** a
newline. Conversely, `"\\q"` fails during Lispico decoding, while
`"\\\\q"` represents a literal backslash followed by `q`.

Triple-quoted strings contain real line breaks and undergo the same second
decoding stage. Indentation inside the quotes is part of their value:

```confetti
var "message" """First line
Second line"""
assert {id {str-get "message" 10} == 10}
```

Lispico strings store explicit byte lengths, so an embedded NUL does not
truncate the value. A final terminator is stored separately.

### Conditionals

The translator supports `if`, `else if`, and `else`. Each branch is evaluated
only when selected, preserving Lispico’s ordinary lazy `if` behavior.
Conditions may be single values or infix comparisons:

```confetti
if 5 > 2 {
  println "bigger"
} else if 5 < 2 {
  println "smaller"
} else {
  println "equal"
}
```

Equivalent Lispico:

```lisp
(if (> 5 2)
  (println "bigger")
  (if (< 5 2)
    (println "smaller")
    (println "equal")))
```

`then` is optional when the condition fits in the directive’s argument list:

```confetti
if enabled {
  println "Enabled"
}
if enabled then {
  println "Enabled"
}
```

However, **Confetti permits only one trailing block per directive**.
If the condition itself needs a block, the branch must be an adjacent
`then` or `do` directive:

```confetti
if {5 > 2} then {
  println "bigger"
} else if {5 < 2} then {
  println "smaller"
} else {
  println "equal"
}
```

This is still entirely native Confetti AST: `if {5 > 2}` contains the condition
block, and the next sibling `then { … }` supplies its branch. No embedded
expression strings are re-parsed. Writing `if {condition} {branch}` directly
is invalid because the second block lacks its own directive.

A regular branch block must contain **exactly one source expression**. Use
`do` for zero or multiple source expressions, or to ensure that the expanded
body is a single scoped runtime expression; optionally combine it with `then`:

```confetti
if {enabled} then {
  println "Enabled"
} else do {
  println "Disabled"
  println "Try enabling it"
}

if enabled then do {
  println "First"
  println "Second"
}

if enabled do {}
```

`do` wraps its contents in Lispico `(do …)`. For example, the first conditional
above corresponds to:

```lisp
(if (enabled)
  (println "Enabled")
  (do
    (println "Disabled")
    (println "Try enabling it")))
```

To read the value of the variable `enabled`, use `if enabled` rather than
`if {enabled}`: the braces make `{enabled}` a zero-argument function call,
equivalent to Lispico `(enabled)`. Inside a condition block, use
`{id enabled}` if a variable reference must be explicitly grouped.

An explicit `do` can also precede the **condition**. The first block then
contains an actual Lispico `(do …)` expression whose final result is the
condition, while the subsequent `then` block remains a single expression:

```confetti
if do {
  mod foo 2
  id {last-val} && bar
} then {
  println "yes"
} else do {
  println "no"
  321
}
```

The same syntax works with `else if do { … } then { … }`. `if do { … } do
{ … }` is also valid when both the condition and body explicitly need
sequence scopes. The `then` branch never introduces a `do` scope implicitly.

See `examples/conditionals.confetti`, `examples/conditionals-root.confetti`,
and `examples/control-value-blocks.confetti` for executable examples.

### Blocked values and `then` bodies

`while`, `repeat`, and `with-context` accept a blocked value followed by an
explicit body separator. The first block is the condition, repeat count,
or context value; the second supplies the body.

```confetti
while {i < 10} then {i += 1}
repeat {2 + 1} then {i += 1}
with-context {i * 2} then {println {get-context}}
```

An explicit `do` before the *value* allows several statements to produce one
condition/count/context value. The last expression supplies that value:

```confetti
while do {
  println "Checking"
  i < 10
} then {i += 1}

repeat do {
  println "Count is evaluated once"
  id 3
} do {
  println "Repeating"
  i += 1
}

with-context do {
  foo + 1
  id {last-val} * 2
} then {get-context}
```

`then { … }` requires **exactly one source expression** and does not add a
`(do)`; parse-time expansion may emit any number of siblings.
`do { … }` is always an explicit `(do …)` sequence scope, even when it
contains one expression. Both `then do { … }` and `do { … }` are accepted
as sequence bodies. Use `then series { … }` or `series { … }` to keep the
current scope. For a blocked value, the body separator is a neighboring
Confetti directive because each native directive has at most one trailing
block. `repeat do { … }` **without a following body separator** preserves
its original meaning: one-argument indefinite `(repeat (do …))`.

Normal function-call argument blocks remain unaffected; this only applies
when an explicit control separator is present. `with-context` still evaluates
its value once and supports nested shadowing through `(get-context)`.

A plain argument block after `with-context VALUE` accepts one or more
expressions. They run from left to right at the surrounding depth, and the
last expression supplies the result. The first `last-val` reads the initial
value. Each subsequent expression can read the preceding result, while
`get-context` keeps returning the original value.

```confetti
var "level" {depth}
with-context 123 {
  id {last-val} + 10
  id {last-val} * 2
  assert {id {last-val} == {id {123 + 10} * 2}}
  assert {id {depth} == level}
  assert {id {get-context} == 123}
}
```

Use `with-context VALUE do { … }` when the body needs its own local scope
and deferred cleanup.

### While loops

`while` is a Lispico evaluator special form. Confetti accepts the same
inline single-value and homogeneous infix conditions as `if`. Use `then`
for a single-expression body or `do` for an explicit sequence body:

```confetti
var "counter" 0
while counter < 1_000_000 do {
  counter = {counter + 1}
}
```

This translates into:

```lisp
(while (< counter 1_000_000)
  (do
    (set "counter" (+ counter 1))))
```

A condition requiring a Confetti block can be followed by a separate
`then { … }` or `do { … }` directive, just like the blocked-condition
form of `if`:

```confetti
while {counter < 10} then {counter += 1}
while do {counter < 20} do {
  counter += 1
}
```

**An explicit `do` always translates into a Lispico `(do …)` scope**,
even for a single expression or an empty block. The translator does not
remove or infer scopes based on the number of expressions. Lispico’s loop
implementation additionally provides an implicit scope per iteration.

Without `do`, ordinary Confetti function-call argument rules apply:

```confetti
while {
  counter < 10
  counter = {counter + 1}
}
while false 123
```

These translate into `(while (< counter 10) (set "counter" (+ counter 1)))`
and `(while false 123)` respectively, with **no explicit `(do)`** inserted.
The condition is evaluated before each iteration, and the body is evaluated
only when it is true. A `return` inside a loop exits the current function.

### Returning a value from a loop

`break` exits the nearest loop. With one argument, `break N` exits `N`
enclosing loops. Both forms forward the previous sequence result.

Use `break N VALUE` to supply the result of the outermost loop exited.
Only loops count toward `N`. Deferred expressions run as the scopes unwind.
Read the result in the next sequence step with `_` or `id { last-val }`.

```confetti
repeat { break 1 { 20 + 22 } }
assert { _ == 42 }

repeat 3 do {
  while true do {
    break 2 "found"
  }
}
assert { _ == "found" }
```

An explicit `break 1 empty` clears the result, so a following `_` fails.

See `examples/ported-lispico-examples/loops.confetti` for both forms of
`break` with a loop count. The examples in `examples/while.confetti` and
`examples/control-value-blocks.confetti` also cover loop bodies and conditions.

## Dynamically growing parser storage design

The desktop interpreter uses the shared Lispico parser storage API with
automatic growth enabled by default. The existing host-provided fixed-capacity
storage API is unchanged. Confetti’s intermediate translation storage is
separate from the final expression tables.

| Property                        | Host-owned storage  | Interpreter-owned storage  |
| ---                             | ---                 | ---                        |
| Initial table pointer           | Host-supplied       | `NULL`                     |
| Initial capacity                | Host-supplied       | Configurable               |
| Maximum capacity                | Initial capacity    | Configurable               |
| Automatic growth                | No                  | Up to configured maximum   |
| Automatic shrinking             | No                  | No                         |
| Storage relocation              | No                  | When growing               |
| Wiping during cleanup           | Yes                 | Yes                        |
| Freeing table buffers           | Host responsibility | Interpreter responsibility |
| Capacity retained after cleanup | Yes                 | Yes                        |

Expression storage and optional source locations share an ownership mode and
capacity; expression allocation storage may independently be fixed or dynamic.
A borrowed buffer cannot simultaneously be marked interpreter-owned. Macro
provenance remains lazily allocated and grows with the expression capacity
as needed when associating a generated node with its expansion trace. An
untraced expression can grow the expression table without extending the
provenance table. The first mapped macro invocation creates the pointer table
at the current expression capacity, even if it emits no runtime expressions.
Later, a traced expression beyond that table’s capacity extends it to the
current expression capacity. Each invocation has a registry-owned trace
object, shared by its emitted expressions and linked to its enclosing trace.
Resetting macro provenance frees the trace objects and clears the pointer
table, retaining its capacity until registry destruction. Without source
mapping, neither retained trace objects nor the pointer table are allocated.
Growth is limited to parsing; evaluation uses stationary tables.

Desktop defaults:

| Resource                    | Initial capacity    | Maximum capacity   |
| ---                         | ---:                | ---:               |
| Expressions                 | 4096                | 1048576            |
| Expression allocations      | 512                 | 131072             |
| Source locations (optional) | Expression capacity | Expression maximum |
| Macro provenance (optional) | Lazy                | Expression maximum |

Double capacities when necessary, clamping the last step to the configured
maximum. Check integer and allocation-size overflow before allocating. Growth
allocates replacement buffers, copies live contents, wipes the entire previous
allocations and frees them; related tables must be allocated transactionally.
Peak memory usage may exceed the final table size during relocation.

Desktop parser storage options:

* `--expression-initial-capacity N` — Initially allocate N expression slots.
* `--expression-max-capacity N` — Maximum number of expression slots.
* `--expression-allocation-initial-capacity N` — Initially allocate N
  expression allocation descriptors.
* `--expression-allocation-max-capacity N` — Maximum number of expression
  allocation descriptors.
* `--fixed-expression-storage` — Disable growth of both parser tables; use
  the initial capacities as hard limits, ignoring the maximum options.

Capacity options accept positive decimal `u32` values, either as a separate
argument or with `=N`. Repeated options use the last value. In growing mode,
each maximum must be at least its corresponding initial capacity. To lower a
maximum below the default initial capacity, also lower the initial capacity.

Both desktop modes use interpreter-owned parser buffers and release them at
final destruction. Fixed mode sets each effective maximum to its initial
capacity, preventing relocation without requiring another ownership mode.
`--no-source-map` disables retained source locations and macro provenance
independently of growth. Symbols, runtime allocations and deferred expression
indices retain their existing fixed-capacity configuration.

For example, start with small tables and let them grow up to custom limits:

```sh
lispico-confetti --expression-initial-capacity 128 \
  --expression-max-capacity 65536 \
  --expression-allocation-initial-capacity 32 \
  --expression-allocation-max-capacity 8192 program.confetti
```

To retain the previous fixed default limits:

```sh
lispico-confetti --fixed-expression-storage program.confetti
```

Finite maximum capacities limit runaway expression-producing macros, but do
not constitute a general parse-time execution or memory budget. Parser
capacities are host-controlled, not source instructions. The growth policy
is fixed; custom growth policies and general allocator callbacks are not
supported. Symbol and runtime allocation tables do not grow automatically.

### Interpreter-owned parser storage API

`configure_interpreter_storage_with_growth()` accepts the same initial
`InterpreterStorage` description and a separate `InterpreterStorageGrowth`
configuration. Passing `NULL` for the growth configuration is equivalent to
`configure_interpreter_storage()`.

For example, to request both interpreter-owned parser tables with source
mapping enabled (runtime and deferred storage remain host-owned):

```c
Interpreter interpreter = {0};
EvalRuntimeAllocation runtime[512];
uint32_t deferred[256];

InterpreterStorage storage = {
  .expressions = NULL,
  .expression_capacity = 4096,
  .expression_source_locations = NULL,
  .expression_source_location_capacity = 4096,
  .expression_allocations = NULL,
  .expression_allocation_capacity = 512,

  .runtime_allocations = runtime,
  .runtime_allocation_capacity = 512,
  .deferred_expression_indices = deferred,
  .deferred_expression_capacity = 256,
};

InterpreterStorageGrowth growth = {
  .expressions_owned = true,
  // 2^20 expressions (256 times the initial capacity of 4096).
  .expression_max_capacity = 1048576,

  .expression_allocations_owned = true,
  // 2^17 allocation entries (256 times the initial capacity of 512).
  .expression_allocation_max_capacity = 131072,
};

if (!configure_interpreter_storage_with_growth(
  &interpreter,
  &storage,
  &growth
)) return false;

// Parse, attach symbol storage, and evaluate as appropriate.
// The host remains responsible for source registries and program metadata.
destroy_interpreter_storage(&interpreter);
```

The shared Lispico `InterpreterStorage` and `InterpreterStorageGrowth`
descriptions are copied; the allocated table pointers are available in
`interpreter.storage`, not in the original host description. The initial
capacities must be nonzero and no larger than their corresponding maxima. An
owned table must have a `NULL` input pointer. A fixed table must have a borrowed
buffer and a zero maximum in `InterpreterStorageGrowth`; its effective maximum
is its initial capacity. Both ownership flags can be selected independently.

For interpreter-owned expressions, the source-location pointer must also be
`NULL`. Set its capacity to the initial expression capacity to enable source
mapping, or to zero to disable it. With borrowed expressions, the existing
source-location rules are unchanged. Symbol, runtime allocation and deferred
expression storage remain host-owned. A symbol table can still be attached
after parsing.

All requested owned buffers are allocated before committing configuration.
If configuration fails, temporary allocations are wiped and freed, and the
interpreter and borrowed buffers remain unchanged. The caller can retry.
Ordinary cleanup retains the configured backing buffers and capacities.

`destroy_interpreter_storage()` performs evaluation, symbol and expression
cleanup, releases the interpreter-owned tables, and resets the interpreter
for fresh configuration. It never frees borrowed table buffers (but wipes
those buffers during cleanup). Call it only after parsing or evaluation has
returned and no borrowed values or table pointers are in use. It is safe to
call on a zero-initialized or already destroyed interpreter, and with `NULL`.
External source registries, metadata, source buffers and host-owned table
allocations must still be released by their respective owners.

During parsing, retain expression and allocation indices rather than pointers
into growable tables. The current pointers and capacities are available in
`interpreter.storage`; the original host configuration is not updated.
Relocating the allocation descriptors does not move their payloads. A failed
parse clears the expression program and its data allocations but may retain
successfully increased table capacities for reuse.

## Testing

You can run all the ordinary (non-instrumented) tests:

```console
# Enter nix-shell first (to supply dependencies)
$ nix-shell

# Build the interpreter first
$ ./build.sh

# Run all test suites sequentially
$ tests/run.sh
```

Or you can run them individually:

```console
# Enter nix-shell first (to supply dependencies)
$ nix-shell

# Build the interpreter first
$ ./build.sh

$ tests/run-examples.sh
$ tests/run-c.sh
$ tests/run-cli.sh
$ tests/run-source-highlight.sh
```

The standalone CLI parser tests are in `tests/c/parse-cli-args.c` and run with
`tests/run-c.sh`. The executable integration tests in `tests/run-cli.sh` check
argument parsing, typed scalars and arrays, interpolation, freezing, and
CLI error behavior. `tests/run-source-highlight.sh` tests the `bat` preset
with a fake executable, including tab conversion and silent fallback, as well
as shell execution, context variables, environment overrides, and warnings.
When the Nix-provided `bat-with-confetti` is available, the suite also
compares the real highlighted excerpt with the output from `bat` using its
Confetti syntax. CI requires the real highlighter
(`LISPICO_CONFETTI_TEST_REQUIRE_BAT=1`);
local runs without `bat` still exercise the deterministic fake.
All are run in CI.

The CLI suite exercises all 18 binary output functions. It sends a
513-element `f32` array through stdout, stderr and a file, crossing two
conversion-buffer boundaries. It compares both byte orders against
independent reference bytes, including negative zero, a NaN payload and
the smallest positive subnormal.

The `tests/c/storage-ownership.c` and `tests/c/parser-storage-growth.c`
suites exercise fixed and owned tables, capacity boundaries, relocation,
source mapping, macro provenance and parser reuse. The growth suite compares
a large expanded program against a fixed-capacity reference, including its
expressions, allocations, locations and expansion traces. The CLI tests
also check default growth, custom and fixed capacities, and termination of
expression-producing macro loops at the configured maximum, with and without
source mapping.

The `tests/c/storage-usage.c` suite checks exact storage accounting, shared
literal and array references, source buffer capacities, macro provenance,
metadata, runtime allocations, binary units and rendering-only reports.
The CLI suite also verifies instruction handling, option precedence, output
streams, reporting after evaluation failure, and grown capacities.

The `tests/c/memory-wiping.c` suite verifies `wipe_memory()` directly and
uses GNU-compatible linker wrappers (configured in `memory-wiping.env`)
to inspect the full requested allocation size immediately before `free()`.
It checks runtime buffers, expression allocations, metadata, temporary parser
allocations and recursive local snapshots on success and failure, including
injected parser allocation failures. The wrappers are test-only, require a
linker supporting `--wrap`, and do not alter the interpreter’s allocator API.
Confetti’s raw parser allocations are wiped through its allocator callback.
The growable translation descriptor arrays, including unused capacity, are
also subject to the full-allocation wiping requirement. The paired expression
and source-site arrays relocate transactionally; tests reject tracked
`realloc()` calls. The suite also checks the shared `resize_memory()` helper,
source registry growth and mapped and unmapped include buffers. The tests
inject failure at every allocation request in a representative
parse with macros and metadata. This is not a general heap leak check;
sanitizer and leak-checking builds are separate.

The Confetti-specific parser limits and include robustness suites check the
actual frontend’s resource limits, failure atomicity, source-map handling,
include chains and recovery. The macro, control-flow, evaluation reuse,
returned-value lifetime and storage-boundary suites use Confetti source directly.
The multithreaded suite concurrently parses and evaluates independent programs
using independent interpreter storage.

### Sanitizers and leak checking

On Linux, the nix-shell supplies GCC and Valgrind (`pkgs.valgrind`). Run the
memory checks in separate configurations:

```sh
nix-shell --pure --run './tests/run-memory-checks.sh address'
nix-shell --pure --run './tests/run-memory-checks.sh thread'
nix-shell --pure --run './tests/run-memory-checks.sh valgrind'
```

* `address`: AddressSanitizer, UndefinedBehaviorSanitizer and LeakSanitizer.
  Builds the interpreter and all C tests with `-O1 -g`, frame pointers and
  `-fsanitize=address,undefined`. Leak detection is enabled, recovery is
  disabled and diagnostics cause a nonzero exit status. Runs all C tests,
  example regressions, CLI and source highlighting tests against
  the instrumented builds.
* `thread`: ThreadSanitizer instruments all interpreter objects and the
  multithreaded test, independently of the address sanitizer build. Data
  race reports cause a nonzero exit status.
* `valgrind`: builds unsanitized test executables with debug information and
  runs Memcheck on eight representative C suites covering parser failures,
  macros, control-flow unwinding, evaluation reuse, ownership, storage
  boundaries and memory wiping. Invalid accesses and definite, indirect
  or possible leaks fail the run (`--error-exitcode=99`). Still-reachable
  allocations are reported but do not by themselves constitute a failure.
  Valgrind is required for this mode, not silently skipped when missing.

The configurations build in temporary output directories, leave the ordinary
executables untouched, and run sequentially with longer per-test timeouts.
The ordinary regression tests and their exact-output fixtures are unchanged.
The CI workflow runs all three configurations in separate Nix-shell jobs;
no sanitizer or Valgrind packages are installed via the host package manager.
On the isolated Linux CI runners only, the sanitizer jobs attempt to reduce
`vm.mmap_rnd_bits` to 28 if necessary to avoid shadow-memory mapping failures.
If the runner denies this change, the job reports a warning and continues
with the existing kernel setting.

The C runner can also build a selected set of suites from shared interpreter
objects, e.g.:

```sh
tests/run-c.sh tests/c/parser-limits.c tests/c/memory-wiping.c
```

The runner accepts `C_TEST_TIMEOUT` (default `30s`), `C_TEST_OUTPUT_DIR`
(default `.`), and `C_TEST_VALGRIND=1` to run selected unsanitized tests under
Memcheck. Do not mix Valgrind with sanitizer compiler flags.

Measure time and memory usage for all examples individually:

```sh
nix-shell --run './build.sh && tests/measure-examples.sh'
```

## Development environment

### Editor support (Confetti syntax highlighting)

- [Confetti Vim syntax plugin](https://github.com/unclechu/confetti-vim-syntax)
- [Tree-sitter Confetti grammar](https://github.com/unclechu/tree-sitter-confetti)
- [Confetti syntax for bat and Sublime Text](https://github.com/unclechu/sublime-text-confetti)

### [direnv](https://direnv.net) example

Create `.envrc`:

```sh
use nix --arg useLocalSubmodules true
```

### Local Vim configuration example

```vim
se cc=81,101 tw=100

" Prevent *.h files from being detected as C++
augroup force_c_headers
  autocmd!
  autocmd BufReadPost,BufNewFile *.h setlocal filetype=c
augroup END

" Use Nginx syntax highlighting for Confetti files
augroup force_confetti_syntax_hl
  autocmd!
  autocmd BufReadPost,BufNewFile *.confetti setlocal filetype=nginx
augroup END

let g:ale_linters_explicit = 1
let g:ale_linters = {'c': ['cc'], 'sh': ['shellcheck']}
let g:ale_c_cc_executable = 'gcc'
let g:ale_c_cc_options = '-std=c23 -Wall -Wextra -Wpedantic -Wno-pragma-once-outside-header'

" GCC checker that uses the source file’s directory as its working directory.
" For correct resolution of included headers with relative paths.
call ale#linter#Define('c', {
\ 'name': 'lispico_confetti_cc',
\ 'output_stream': 'stderr',
\ 'executable': function('ale_linters#c#cc#GetExecutable'),
\ 'command': {b -> ale#c#RunMakeCommand(b, function('ale_linters#c#cc#GetCommand'))},
\ 'cwd': {b -> fnamemodify(bufname(b), ':p:h')},
\ 'callback': 'ale#handlers#gcc#HandleGCCFormatWithIncludes',
\})

" Use this checker only for Lispico Confetti’s own C sources.
augroup lispico_confetti_ale
  autocmd!
  autocmd BufReadPost,BufNewFile */lispico-confetti/src/*.c
    \ let b:ale_linters = ['lispico_confetti_cc']
augroup END
```

## License

SPDX: MIT

All files in this repository (apart from third-party dependencies) are
licensed under [MIT](LICENSE).
