# Version Roadmap

This lays out the roadmap for future development.

## Current Status

### ELTN_Parser

The parser is feature-complete, but likely has significant bugs that emerge
parsing real-world texts.  It can parse most LuaRocks rockspec files.
Certain features do not work at this time, such as:

- Enabling COMMENT events does not work.

- Comments between two or more linked tokens, such as a key and its "=" or
  a value and its ",", will confuse the parser and generate an error.

- While the Parser handles some errors gracefully, it may under-report,
  over-report, or core dump on certain errors.  We are trying to identify
  and fix these cases.

### ELTN_Emitter

The emitter is feature complete, with a few flaws:

- When pretty-printing is disabled, the generated text is not as compact
  as it should be.  Some white space *is* necessary, however, in the
  cases where a Long String is used as a Table key.

- Certain illegal combinations of events are still permitted.  We are trying
  to identify and fix these errors.

### Build Environment

Source compiles using `gcc` or `clang`, GNUMake, and the usual suite of tools
under Linux and Windows (using a MINGW environment).  Other compilers,
environments, and platforms are currently unsupported.

- The UCRT64/MSYS2/MinGW environment builds a working DLL that functions in a
  Console Window.

- We haven't tried Microsoft Visual C, which we should support going forward.

- `tcc` cannot parse strings prefixed by "U" or "u", and sometimes core-dumps
  when compiling other tests.  Mixing object files made with `gcc` and `tcc`
  also core-dumps.  `gdb` refuses to run anything compiled or linked with
  `tcc`.
  
  - The Unicode strings and characters are only in tests
    Since these are only in test code, I will have to rewrite the tests to
    specify Unicode bytes directly if we want to support `tcc`.

  - The core-dumps are still unresolved.

  - It's not certain that we *need* to support `tcc`.

### Testing Environment

In addition to unit tests created during development, the project has added
a framework for "system tests" in the `systest` directory.  See
`doc/testrunner.md` for a long explanation of how it works.

Short explanation:
- Small programs use the ELTN_Parser to parse ELTN and emit a ponderous
  JSON document, and ELTN_Emitter parses the JSON documents to emit ELTN.
- Directories and files in `systest` represent documents for the ELTN
  parser to (attempt to) parse, and JSON files representing their correctly
  parsed forms.
- A Python script `testrunner.py` runs the ELTN Decoder and/or ELTN Encoder
  over each of these files to verify that the parser is correct and the
  emitter only produces valid ELTN.

As yet there are few system tests, but we will be adding many soon.
We will add to the Unit Tests as well, to drill down in fine detail on
the bugs we discover in the System Tests.


## 0.1.0

### (BETA) Priority: Write Integration Tests

- Write integration tests, highlighting:
  - Unusual input to Parser
  - Erroneous input to Emitter
  - Error conditions
- Fix as many issues arising from tests as possible.

### (FINAL) Priority: All Integration Tests Pass

- All tests either Pass or Skipped (due to time constraints/extent of work).
- Release TAGGED "0.1.0" in GitHub

* * *

## 0.1.x

Further "bug fix" releases will address error handling and incomplete
functionality.

### Priorities

#### Error Handling

1. Improve error handling in the parser. Errors in the Buffer or Lexer stages
   don't propagate up directly.

1. I/O errors do not propagate from the `ELTN_File_Reader` function to the
   rest of the code.  We need to insure the parser flags I/O errors,
   and any other `errno` conditions, as quickly and clearly as possible.

1. An Out of Memory error could cause weird behavior or even crash the
   program.  This issue needs to be explored more thoroughly, ideally
   using unit tests and a "faulty" `ELTN_Pool`.

#### Feature Completeness

1. Emitter should flag more illegal combinations of events.

1. Comments as Parser Events
   - Comments *during* any point in a key event: "[" value "]" "="
   - Comments between a value and a comma

* * *

## 0.2.x

The parser and emitter are feature-complete.  A suite of system tests for
the parser and emitter exist, which they all pass (almost always ...).
Nevertheless, ELTN-C lacks real-world experience.  Error handling in particular
needs more improvement, as it wasn't fully thought through during design.

### Priorities

#### Integration Tests

1. Requirements for integration ("system") tests
   - run on GCC/Posix/Linux (w/ SO) and GCC/Mingw/Win11 (w/ DLL)
   - should accomodate future compilers/platforms
     - Clang/Posix/Linux
     - TCC/Posix/Linux (possibly)
     - MSVC/NT/Win11
   - Contenders:
     1. Existing framework
     1. GitHub CI/CD tools?

1. Automated self-test for Posix Shared Lib and Mingw DLL (and others)
   1. Compile an example program, e.g. event log, w/ dynamic library
   1. Set up the environment
      - Posix: set `LD_LIBRARY_PATH` to local lib directory
      - Mingw:
        1. `make mingw`
        1. `strip --strip-unneeded lib/eltn*.dll` # optional
        1. `cp lib/*.dll bin/`
        1. `gcc -o bin/selftest.exe -s -I ./src bin/selftest.c bin/*.dll -lm`
   1. Run the program with "easy" test output
   1. Compare output to "gold file" *or* make it a MinC test.

#### ELTN-C API

1. ELTN_Pools?
   - Is this what we need?  Or direct parameters on each Parser and
     Emitter to set up alternate alloc/realloc/free functions?
     See `cJSON` and `tomlc17` for examples.

1. ELTN_Strings?
   - Do we introduce `ELTN_String`s that encapsulate string data and allow
     for multiple ways to get at the underlying bytes and/or Unicode code
     points?
     - **PRO:**
       - more convenient for human users of the API
       - potentially fewer allocations as strings get passed throughout the
         system.
       - strings track their own pools; no `ELTN_`Xyz`_free_string()` calls.
     - **CON:**
       - more implementation and reimplementation time
       - more functions in `eltn.h` (or do we finally split the thing up?) 
       - more complex for machine users of the API to convert ELTN strings
         to native scripting language strings.
       - ELTN_Strings occupy more memory: extra block of memory, pointer to
         allocation/deallocation pool, string size, string bytes,
         potentially skip list for UTF-8 code points.

1. ELTN_Emitter event functions?
   - Do they need to return a boolean?  Would it not be better to check the
     `ELTN_Emitter_error_code` explicitly when in doubt?
   - Is there a better way to define the interface (in a C context)?

* * *

## 0.3.x

The C API should be locked down at this point.  Further changes will mean
revising the growing suite of ELTN conformance and system tests, although
this can be mitigated by using a common table-driven "engine" for all tests.

In this phase, we concentrate on building ELTN-C in other environments and
making it as robust as possible.

### Priorities

#### Correctness

1. Run through `valgrind` to find memory leaks and uninitialized variables

1. Tests to enforce Pool boundaries.

1. Introduce multithreading support?
   - Buffer has one or more task threads adding text,
     Parser has exactly one worker thread parsing text and processing events.
     - Two mutexes, one for Buffer, one for Parser, with condition variables
       on Buffer Full and Buffer Empty.
   - Emitter has only one writer thread at a time.
   - May deferred to much later.

#### Robustness

1. More integration tests

1. More efficient/exact error handling

1. Run through `gcov` to find untested or little-tested code

#### Performance

1. Run through `gprof` to find bottlenecks and other inefficiencies

1. See if we can't cut down on memory allocation

#### Portability

1. Adapt to other Posix environments: FreeBSD, NetBSD, other Unixes, Mac OS X

1. Adapt to other compilers: MS Visual C, ...?
   - Introduce `./configure` script? `<stdbool.h>`, `<stdint.h>`, etc.

1. TCC still a problem. Solutions:
   1. drop support for TCC
   1. rewrite Unicode test strings through hand-coding bytes
   1. make all code backwards compatible (C99? C89?)

* * *

## 0.4.x

At this point I would also like to have a [LuaRock](https://luarocks.org)
for ELTN-C with Lua bindings, possibly provided by [SWIG](https://swig.org).
The binding will be fully documented as a Lua module.

The libary compiles under other environments to be decided, but certainly
Microsoft Visual C and the LuaRocks "builtin" compile system.

* * *

## 0.5.x - 0.7.x

Any issues deferred in a previous phase will be addressed here.

* * *

## 0.8.x

By this release any major issues with the parser, emitter, and Lua bindings
to both have been resolved.  Remaining issues will be either "heisenbugs"
or gaps in the original specification, which I will attempt to address.

Python and Ruby bindings will follow the same patterns as the Lua binding.
They may not be idiomatic at this stage, but they will be usable.

* * *

## 0.9.x

Any holes or inaccuracies in the [Specification](doc/eltn.md) will be fixed,
so that others can implement ELTN parsers of their own.

We will do our level best to flush out "heisenbugs", and at the very least
constrain the boundaries within which they occur.

Python and Ruby bindings will improve and support idiomatic Python or Ruby.

* * *

## 1.0.0

The parser and emitter have been used by others in a real-world application.
This will require a sponsor of sorts who is willing to try out something that
may be buggy.

All the major, obvious bugs have been flushed out, By version 1.0.0, the
ELTN-C source has been compiled on more platforms than I have accessible
to me, and any issues have been resolved.  It's possible that the library
uses some sort of `configure` script at this point, perhaps to compile using
C99 (which lacks `bool` and some other types) or some odd C compiler of which
I'm not aware.

* * *

## 1.0.x

These releases will patch bugs that slipped through our net, including
regressions and variances with the spec.

* * *

## 1.1.x and beyond

[beyond]:   #1-1-x-and-beyond

Unless I (or others?) change the specification, the ELTN-C API will not change.
Improvements will hopefully make it faster and/or less memory intensive.

Another set of improvements would make `ELTN_Buffer` functions thread-safe.
This would allow asyncronous I/O to feed text to a parser
while the (single) parser thread waits for input,
in the classic producer/consumer pattern.

As the current API stands, the parser and emitter cannot be used meaninfully
in multithreaded programs.  Maybe in 2.0 ...

