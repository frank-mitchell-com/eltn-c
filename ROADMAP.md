# Version Roadmap

This lays out the roadmap for future development.

## Current Status

The parser is feature-complete, but likely has significant bugs that emerge
parsing real-world texts.  It can parse most LuaRocks rockspec files.
Certain features do not work at this time, such as:

- Enabling COMMENT events does not work.

- Comments between two or more linked tokens, such as a key and its "=" or
  a value and its ",", will confuse the parser and generate an error.

- While the Parser handles some errors gracefully, it may under-report,
  over-report, or core dump on certain errors.  We are trying to identify
  and fix these cases.

The emitter is feature complete, with a few flaws:

- When pretty-printing is disabled, the generated text is not as compact
  as it should be.  Some white space *is* necessary, however, in the
  cases where a Long String is used as a Table key.

- Certain illegal combinations of events are still permitted.  We are trying
  to identify and fix these errors.

Source compiles using `gcc` or `clang`, GNUMake, and the usual suite of tools
under Linux and Windows (using a MINGW environment).  Other compilers,
environments, and platforms are currently unsupported.

- `tcc` cannot parse strings prefixed by "U" or "u", and sometimes core-dumps
  when compiling other tests.  Mixing object files made with `gcc` and `tcc`
  also core-dumps.  `gdb` refuses to run anything compiled or linked with
  `tcc`.
  
  - The Unicode strings and characters are only in tests
    Since these are only in test code, I will have to rewrite the tests to
    specify Unicode bytes directly if we want to support `tcc`.

  - The core-dumps are still unresolved.

  - It's not certain that we *need* to support `tcc`.

- We haven't tried Microsoft Visual C, which we should support going forward.


## 0.1.0 final

### Priorities

1. ~~Testing on Win11, to verify the DLL works and everything still compiles
   under UCRT64/MinGW.~~ DONE

1. Improve error handling in the parser. Errors in the Buffer or Lexer stages
   don't propagate up directly.

1. I/O errors do not propagate from the `ELTN_File_Reader` function to the
   rest of the code.  We need to insure the parser flags I/O errors,
   and any other `errno` conditions, as quickly and clearly as possible.

1. An Out of Memory error could cause weird behavior or even crash the
   program.  This issue needs to be explored more thoroughly, ideally
   using unit tests and a "faulty" `ELTN_Pool`.


## 0.2.0

The parser and emitter are feature-complete.  A suite of system tests for
the parser and emitter exist, which they all pass (almost always ...).
Nevertheless, ELTN-C lacks real-world experience.  Error handling in particular
needs more improvement, as it wasn't fully thought through during design.

### Priorities

1. Structure for integration ("system") tests
   - Contenders:
     - (a) directories + gold files compared to output
     - (b) table-driven MinC tests (in code)
     - (c) read event tables and ELTN from files, compare to ELTN events
     - (d) GitHub CI/CD tools?
   - run on GCC/Posix/Linux (w/ SO) and GCC/Mingw/Win11 (w/ DLL)
   - should accomodate future compilers/platforms
     - Clang/Posix/Linux
     - TCC/Posix/Linux (possibly)
     - MSVC/NT/Win11

1. Automated self-test for Posix Shared Lib and Mingw DLL (and others)
   1. Compile an example program, e.g. event log, w/ dynamic library
   1. Set up the environment
      - Posix: set LD_LIBRARY_PATH to local lib directory
      - Mingw:
        1. `make mingw`
        1. `strip --strip-unneeded lib/eltn*.dll` # optional
        1. `cp lib/*.dll bin/`
        1. `gcc -o bin/self-test.exe -s -I ./src bin/self-test.c bin/*.dll -lm`
   1. Run the program with "easy" test output
   1. Compare output to "gold file" *or* make it a MinC test.

1. Emitter should flag more illegal combinations of events.

1. Comments as Parser Events
   - Comments *during* any point in a key event: "[" value "]" "="
   - Comments between a value and a comma   

1. TCC still a problem. Solutions:
   - (a) drop support for TCC
   - (b) rewrite unicode test strings through hand-coding bytes
   - (c) make all code backwards compatible (C99? C89?)


## 0.4.0

At this point I would also like to have a [LuaRock](https://luarocks.org)
for ELTN-C with Lua bindings, possibly provided by [SWIG](https://swig.org).
The binding will be fully documented as a Lua module.

The libary compiles under other environments to be decided, but certainly
Microsoft Visual C and the LuaRocks "builtin" compile system.


## 0.8.0

By this release any major issues with the parser, emitter, and Lua bindings
to both have been resolved.  Remaining issues will be either "heisenbugs"
or gaps in the original specification, which I will attempt to address.

Python and Ruby bindings will follow the same patterns as the Lua binding.
They may not be idiomatic at this stage, but they will be usable.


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


## 1.1.0 and beyond

Unless I (or others?) change the specification, the ELTN-C API will not change.
Improvements will hopefully make it faster and/or less memory intensive.

Another set of improvements would make `ELTN_Buffer` functions thread-safe.
This would allow asyncronous I/O to feed text to a parser
while the (single) parser thread waits for input,
in the classic producer/consumer pattern.

As the current API stands, the parser and emitter cannot be used meaninfully
in multithreaded programs.  Maybe in 2.0 ...

