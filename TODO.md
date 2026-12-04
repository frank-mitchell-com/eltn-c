TODO
====

PRIORITIES
----------

## 0.1.0

1. Testing on Windows (11), esp. linking to DLL.
1. Error handling throughout the Buffer/Lexer/Parser (and Emitter)
1. *Graceful* behavior when Out Of Memory.

## 0.2.0

1. Structure for integration ("system") tests
   - directories + gold files w/ eventlog output?
1. Emitter should flag illegal events.
1. Comments as Parser Events
   - Comments *during* any point in a key event: "[" value "]" "="
1. TCC still a problem:
   1. drop support for TCC
   1. derive unicode test strings through hand-coding
   1. make all code backwards compatible (C99? C89?)


Coding
------

### Parser

- Comments as Events
  - enable comments as events, verify they come through

- Transmit Errors to Parser's error fields
  - Pass I/O errors from Buffer to Parser
  - Pass Out-Of-Memory errors from Buffer or Lexer to Parser
  - Pass Out-Of-Memory errors from String Routines to Parser
  - Look for leaks in String Routines under error conditions

### Emitter

- Emitter error detection
  - Unique codes for all syntax errors
  - Pass on I/O errors when writing a file


Testing
-------

### Parser

- Test `ELTN_Buffer`
  - reader returns an error condition
  - forcing a read without a reader function
  - attempting to write to a closed Buffer
  - forcing a read of an empty Buffer
  - allocator failure?
  - test for byte order mark with swapped bytes

- Test `ELTN_Lexer`
  - long comments (more)
  - long strings (more)
  - force token buffer to resize
  - EOF conditions

- Test `Key_Set`
  - performance when fully loaded
  - abnormal input, e.g. long strings

- Test `ELTN_Parser`
  - non-symbols as keys
  - no comments if flag is not set
  - unquoted comments if flag is set
  - unquoted long comments if flag is set

- Test `ELTN_Parser_read_file`
  - error in file read

### Emitter

- Variants of basic data types:
  - escape codes in quoted strings
  - long strings become Long Strings
  - DEF_NAMEs screened for non-identifier chars

- Test error detection (`ELTN_Emitter_error_code`)
  - unclosed table (error or auto-fix?)
  - key / def-name without value

- Test `ELTN_Emitter_write_file`
  - error in file write

- Test constraints at top level:
  - Two top-level productions
    1. EITHER a definition table
       - No DEF_NAMEs after the top level
    2. OR a series ("stream") of tables
       - No DEF_NAMEs
   - Every TABLE_END must match a TABLE_START
   - Every KEY must have a VALUE, although the reverse is not true

### Other Concerns

- Test `ELTN_Pool` and  `ELTN_alloc`
  - reference counting
  - allocation of memory
  - strings!

- System tests in `eltn-test`
  - parse event file, compare values
  - replicate simple unit tests
  - progressively harder docs


Documentation
-------------

- Better in-code documentation (i.e. comments)


Packaging
---------

- Verify that SHLIB *works*
- Verify that DLL *works*
  - Replicate how Lua, cJSON, and tomlc17 do it.


Launch
------

- Announce on Lua-L list
- Monitor and answer any questions
- Respond to Pull Requests


Post-Launch
-----------

### Documentation

- User documentation, specifically:
  - using a pull parser vs. a push parser (e.g. SAX)
  - the emitter and the Builder Pattern
  - string handling conventions
- Specification and design documents for:
  - the parser
  - the emitter
  - the string class, if any
- Maybe some fancy diagrams for the perplexed.

### Functionality

- Deduce character byte width and endianness by assuming the first lines
  will be the comment "-- ELTN", etc., as suggested in Appendix B of the
  specification.

- Add API to specify the input and/or output encoding of strings.
  In particular, users of ELTN_Parser may want to see strings in Latin-1,
  and users of ELTN_Emitter may wish to submit string data as Latin-1.
  - Depends on availability/portability of `iconv`, in the general case.

- Add API to emit numbers in hexadecimal, decimal, or octal format.

- Add API to force ELTN_Emitter to emit specific strings as long strings.

- Add API to force ELTN_Emitter to emit or not to emit long comments.

- Revise decision on returning strings -- provide a new chunk of memory
  that must be freed -- to allow:
  1. Copying the string into client-side memory.
  1. Copying the string directly from library-side memory.
  1. Querying the length of a string separately.
  1. Allocate all/some strings from a custom memory pool.
  1. An ELTN_String object that does all of the above.

- Other design or implementation defects as needed.

### Performance

- Profile with `gcov` for testing and `gprof` for performance.
  - Repeatable gcov coverage
    - Apparently it wants all its files in a single directory.
      Use a distinct Makefile or shell script to compile, e.g.
      ```
      gcc -Wall -fprofile-arcs -ftest-coverage -o test-parser *.c test/parser.c
      ```
  - gprof may be similar, e.g. `-pg` flag.  See
    <https://ftp.gnu.org/old-gnu/Manuals/gprof-2.9.1/html_mono/gprof.html>

- Memory usage
  - Use Valgrind to profile heap memory.
  - Simulate if malloc() just stopped working.
  - Performance tuning ideas:
    - Reuse token strings from `ELTN_Lexer_token_string()` in parser
    - Derive said strings from old token buffers.
    - Refuse any string that exceeds a maximum capacity.

- Improve memory usage.

- Improve performance.

### Portability

- Compile and test using native Windows compiler (*not* MINGW).

- Adapt source and tests for a pre-2011 compiler, e.g. `tcc` or GCC '99.
  - Biggest obstacle is the lack of unicode strings for testing purposes.
    Maybe do conversions by hand in code?
  - C99 lacks a boolean type; roll our own or just use ints?

- Maybe smush whole thing into one file like the other guys?

- Multithreding library: pthreads? Microsoft? [OpenMP](https://www.openmp.org/)?
  One of the "portable" libraries?
  Note that current design presumes one (or many writers?), one reader.
  - mutex (one for buffer, one for parser/lexer, one per emitter)
  - condition variable (is buffer empty? is buffer full?)

### Robustness

- Improve error handling.

- Verify / enforce strict Pool boundaries:
  - All internal code allocates objects (e.g. strings) from their assigned pool,
    and frees them the same way.
  - All C strings released to the caller are assumed to be cleaned up by
    the caller using `ELTN_Parser_free_string()` or `ELTN_Emitter_free_string()`
    using the object from which it was allocated.  (This obviates the need
    to remember which string came from which pool: the issuing object cleans
    them up.)
  - If using `ELTN_String`, the string has a link back to the pool that created
    it.

### Multithreading

- Multithreaded Mode
  - Instead of expanding capacity in `ELTN_Buffer`,
    block until parser catches up.
    - May need to carve incoming text into smaller chunks.
  - Non-blocking `ELTN_Buffer_write_nb` that simply gives up or times out
    if the source is at maximum capacity.

### Scriptability

- Package entire C API as a Lua module using SWIG.

- Package entire C API as a Python module using SWIG.

- Package entire C API as a Ruby module using SWIG.
