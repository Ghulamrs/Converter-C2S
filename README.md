# Converter-C2S

A source-to-source converter between **C89** and **Shalimar**, in both
directions, built to the rules that the C compiler (`c90`) and the Shalimar
compiler (`shalimar`, NewShalimar 2.0) define.

```
c2s prime.c            # C89 -> Shalimar, to standard output
c2s prime.shm -o p.c   # Shalimar -> C89
```

ISO C++14, built at `-Wall -Wextra -Werror -pedantic`, the same discipline the
two compilers are built under.

---

## What it does not do

**Headers are not converted.** A C source is preprocessed so that its
declarations resolve — `cc1` refuses an undeclared name, so `sqrt` will not
parse without `<math.h>` — but nothing that came from a header is translated.
The one thing a header leaves behind is the borrow: a converted program that
calls `sqrt` is emitted with `uses sqrt` at the top, because Shalimar has no
library function until a file asks for one.
Only what the named file itself contributed reaches the output.

**A preprocessor construct that decides *which program this is* is reported,
not translated.** `#include` is accepted and dropped. `#if`, `#ifdef`,
`#ifndef`, `#elif`, `#else`, `#endif` — and any `#define` one of those tests —
are each reported with a file and a line, and the run stops. `#undef`,
`#pragma`, `#error` and `#line` likewise. They are answered by hand before
conversion starts, because until they are, what the parser saw is not what the
author wrote:

```c
#define TEST_VERSION
#ifdef TEST_VERSION
float  test = 0.0f;
#else
double test = 0.0;
#endif
```

There are two programs there and nothing in the file says which is wanted.

**One conditional decides nothing, and is dropped rather than asked about.**

```c
#ifndef M_PI
#define M_PI 3.14
#endif
```

An `#ifndef NAME` holding nothing but the `#define NAME` it guards is not a
question: a file being converted has no other translation unit to have defined
the name first, so the definition always stood. The two lines go, the middle
one is the substitution it always was, and the Shalimar says in a comment that
they were dropped. Narrow on purpose — `#ifdef` means the opposite, an `#else`
is a choice between programs, a name that does not match the one being defined
is not a guard around it, and anything else at all inside the block makes it a
question again. Every one of those is in `tests/cases/defines/guardlike.c`.

Refusing this shape stopped conversions over a header idiom that appears in
almost every file wanting a constant — `M_PI` most of all, which MSVC hides
behind `_USE_MATH_DEFINES` and everybody therefore defines by hand.

**A `#define` that only names a value is expanded, not reported.** `#define PI
3.14159` does not branch anything — it names a number, and substituting it is
what the author meant. Object-like and function-like macros alike are
substituted into the token stream after lexing, so a diagnostic still quotes
the line as it was written rather than as it expanded. Only a replacement
using `#` or `##` goes back to the author, having no token-level equivalent.

**`printf` becomes a print list, and `%.Nf` becomes `prec(N)`.** They are the
same thing said in two languages — a fixed number of decimal places — so
`printf("five %.5f\n", v)` is `? "five" prec(5) v`, and `%f` alone is
`prec(6)`, C's default. A precision on anything else is refused: `%.3d` is
zero-padding and `%.3s` is a truncation, and neither is what `prec` means.

**And `?` writes a space after every item, which is the one difference this
converter makes.** Texts and chars that stand together with no space between are
joined first — `printf("Hello, %s!\n", who)` is `? "Hello," who + "!"` — and come
out exactly. A number cannot be joined to a text, so `printf("value %d.\n", n)`
can only become `? "value" n "."`, which writes `value 5 .` where the C wrote
`value 5.`. It converts and warns, naming the line: a program that prints a space
too many is still the program, and what must not happen is the difference going
unsaid. `tests/cases/spacing/` compares such programs with every space removed.

A space in the format pays for the one `?` adds, so `"max %d min %d"` comes out
exactly, and only a number with something straight beside it gains one.

**A construct with no expression in the target language is a conversion
error**, with the line, the column, the source quoted back and what to write
instead. It is never guessed at, and no output file is written when one is
outstanding. `docs/ANALYSIS.md` §6.3 is the catalogue.

**A round trip is not the identity.** C → Shalimar → C does not return the
original file: declarations move to the top of their function, `switch` is
gone, the type set narrows to Shalimar's three scalars, and the layout is the
converter's. What is preserved is what the program *does*, and the test suite
checks exactly that by compiling and running both sides.

---

## The two directions are not mirror images

C89 is a general systems language; Shalimar is a small whole-program language
with three scalar types, no pointers, no aggregate but the array, no preprocessor,
and library functions that a file borrows with `uses` before it calls them.

- **C89 → Shalimar is mostly a rejection problem.** Pointers, structures and `goto`
  have no target, and are refused where they stand. What does have one:
  `switch`, `do`-`while` and `?:` become branches and loops; an `enum` and a
  constant `const` become `::` constants; a static local becomes a global; a
  `char *` that only names a text is that text, and a list of them a table;
  `strcpy` and `strcat` become `:` and `+:`; the values a C list leaves out are
  written as the blanks Shalimar wants; `return 3` from `main` is `exit(3)`.
- **Shalimar → C89 is mostly a runtime problem.** Arrays know their own sizes, a
  text joins and compares, `?` prints and an int that overflows stops the program,
  and C89 has none of it. Sizes travel as extra parameters, and the rest is a few
  small functions written into the C when it needs them — the same message, exit
  status and line as Shalimar's own.

**What stays beyond, Shalimar → C89**: an array sized as the program runs, a row of
numbers known by two names where the program could tell, rows as long as the lines
read into them where that length is used, and functions written in C++. **What the C
does not check**: an index outside its array, the depth of a recursion, and a global
used before it is made. Shalimar stops the program at each; C does not say.

---

## Layout

```
src/            the converter
  Source        one file, held whole, with the line index a diagnostic needs
  Diagnostics   every message a run produced; nothing here stops a run
  Options       the command line
  c/            the C89 front end: lexer, AST, parser, printer
  s/            the Shalimar side: Tree and SPrinter write it, SCanon reprints it
  s/vendor/     the Shalimar compiler's own front end, copied - `make vendor`
  convert/      the two mappings, each lowering as it walks
tests/          the differential suite
docs/           ANALYSIS.md - why this is built the way it is
```

The two compilers are used as **oracles**: the test suite
compiles every input with its owning compiler and every output with the other,
runs both, and compares what they printed.

---

## Building

```
make              build ./c2s.exe
make test         build, then run the differential suite
make clean
```

`make test` looks for a C compiler and a Shalimar compiler beside this tree;
name them with `CC1=` and `SHC=`.
