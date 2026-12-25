Test Runner
===========

Frank Mitchell <me@frank-mitchell.com>, 2026-12-15

[toml-test]: https://github.com/toml-lang/toml-test/

[PyPI]: https://pypi.org/

[virtual environment]:  https://docs.python.org/3/library/venv.html

Introduction
------------

While many `testrunner`s may one day exist, they would all do the same job.
An ELTN parser implementation provides an `eltn-decoder` to translate ELTN
to a JSON schema (detailed below), and an `eltn-encoder` to translate the
JSON schema to ELTN.

The TestRunner draws its basic design from the [toml-test][] framework.
Its main difference is that I wrote the test runner in Python, not Go,
because I don't really know Go.  Luckily the Python standard library
included most of the packages I needed, with two third-party imports
available on [PyPI][].

Running the Test Runner
-----------------------

### Installing Dependencies

The Test Runner requires a Python interpreter, version 3.13 or newer.

The Python Test Runner requires two packages not in the standard library:
`deepdiff` and `tabulate`.  `deepdiff` calculates differences between two
deeply nested object graphs; `tabulate` formats tabular data such as a
detailed list of which tests passed, which failed, and which were skipped.
Users can choose which of the two methods below include these packages.

1. Using your Python 3 installation or a [virtual environment][] from which you
   run the Test Runner, install the two packages:

   ```
    $ pip install deepdiff
    (...messages from pip snipped)

    $ pip install tabulate
    (...messages from pip snipped)
   ```

2. Install the third party tool [`uv`](https://docs.astral.sh/uv/):


   ```
    $ pip install uv
   ```

   or

   ```
   $ curl -LsSf https://astral.sh/uv/install.sh | sh
   ```

   or

   ```
   $ brew install uv
   ```

   (`uv` is a generally useful tool for creating and maintaining Python
   projects.)

   THEN, whenever you invoke the Test Runner, do it like this:

   ```
   $ uv run systests/testrunner.py
   ```

   `uv` automatically installs the missing packages and runs the Test Runner
   in a virtual environment.


### Using Test Runner

The default configuration of Test Runner *should* run all tests in
`./systest/tests`.  However, you can override the standard behavior by editing
the `systests.toml` file in the `./systest` directory, pointing the tool
at an alternate `systests.toml` (which doesn't have to be named that),
or override specific options on the command line.  Below is a table
of configuration parameters and command-line options that customize the
behavior of the Test Runner.

| Configuration Key | Command-Line Option   | Meaning
|-------------------|-----------------------|----------------------------
|                   | --help                | explanation of all command-line options
|                   | --config FILENAME     | path to an alternate config file
| path.root_dir     | --root DIRNAME        | root directory of all resources
| path.test_dir     | --tests DIRNAME       | root directory of the test files
| path.decoder      | --decoder FILENAME    | path to the ELTN decoder executable
| path.encoder      | --encoder FILENAME    | path to the ELTN encoder executable
| tests.skipped     |                       | a list of tests or directories to be skipped
|                   | --exclude PATHNAME    | test file or directory to be skipped
| logs.log_level    | --log-level           | the severity of log messages to the console for this run
| logs.log_config   | --log-config          | a more detailed configuration file for the logging system
| flags.test_table  | --test-table          | print a table of tests and their status (PASSED, FAILED, or SKIPPED)
| flags.no_decoder  | --no-decoder          | do not perform decoder (ELTN to JSON) tests
| flags.no_encoder  | --no-encoder          | do not perform encoder (JSON to ELTN) tests


### What the Test Runner Does

The Test Runner looks through the root directory for test files ending in
`.eltn` (for decoder tests) or `.json` (for encoder tests).  For each such
file it sends the file's contents to the decoder/encoder, and receives back
a file in the opposite format.


The Encoder and Decoder Protocol
--------------------------------

### Implementing a Decoder or Encoder

A Decoder or Encoder is an executable program which reads a document from
standard input (ELTN or JSON) and writes a document to standard output
(JSON or ELTN), assuming the input document is syntactically correct.
If the document *isn't* syntactically correct, or a parser bug prevents it
from being recognized as correct, the Decoder/Encoder may write an error
message to standard error but may *not* write partial or malformed data
to standard output.  Many tests for malformed documents have only an ELTN
document; the JSON translation does not and cannot exist.

A Decoder or Encoder that successfully parses its input should exit with
a 0 value.  One which cannot parse its input should exit with a nonzero
value.

A Decoder or Encoder must be a single file which requires no arguments
or options.  It may be a shell script or batch file that invokes other
programs, such as a Java virtual machine that runs an executable JAR file.
The executable has only three open file descriptors -- standard input,
standard output, and standard error -- and cannot depend on environment
variables (such as Java classpaths or the PATH variable) that it does not
set itself.  Ideally a Decoder should only run its input through an ELTN
parser and a JSON emitter, or vice versa for an Encoder.


### The JSON Format

(Note: maybe explain this using JSON Schema?)

The translation of ELTN to JSON is verbose, but hopefully implementers of other
ELTN parsers have more freedom to decide implementation details.

ELTN scalar data values observe the following format.

```
    { "type": "$(TYPENAME)", "value": $(JSON_VALUE) }
```

where `$(TYPENAME)` is one of "string", "number", "integer", "boolean", or
"nil", and $(JSON_VALUE) is a JSON value of the corresponding type.

Since ELTN tables can take numbers *or* strings as keys, we could not rely
on the JSON Object type directly.  Instead, an ELTN Table is represented by
an Array of "Pair" objects, like this:

```
    {"key": $(ELTN_DATA), "value": $(ELTN_DATA)}
```

where each `$(ELTN_DATA)` is a scalar data value mentioned above.
Some Pairs may lack a "key" attribute, which indicates that the key is
implicit, i.e. a cardinal number denoting its position among the keyless
Array members, starting at 1.  (If this proves problematic, we can amend
the Decoder and Encoder to provide this implicit key explicitly.)

Tables themselves have the form:

```
    {"type": "$(TABLE_TYPE)", "value": [ $(SEQUENCE_OF_PAIRS) ]}
```

The `$(TABLE_TYPE)` is either "table" or "def-table"; the latter appears only
at the top level to distinguish a Definition Table with an ordinary Table,
which may also appear as the root object of an ELTN document.


Implementing Another Test Runner
--------------------------------

The Python Test Runner is one file, not including dependencies, and its
operation is fairly simple:

1. Parse a configuration file and/or command-line options for atypical
   paths or flags.
2. Validate its configuration to make sure all directories and files
   exist.
3. Search through the root directory for `.eltn` files (for the Decoder)
   or `.json` files (for the Encoder), then find the correspondingly named
   file that the Decoder/Encoder should match.
4. For each test file that isn't "skipped":
   1. Invoke the Decoder/Encoder to convert ELTN/JSON to JSON/ELTN.
   2. If the operation succeeds, it produces parseable output.
   3. The Test Runner then parses the expected JSON output of a Decoder
      and compares the two internal object graphs.  If they match,
      the Decoder passes the test.  Otherwise, it fails.
      - In the case of an Encoder, the Test Runner must use a default Decoder
        to parse the ELTN back to JSON, since there's no Python ELTN
        parser (yet).  The generated JSON is compared to the original
        to determine if the test passes or fails.
5. The application totals the number of tests that Pass, Fail, or are Skipped
   and prints these totals at the terminal.  With command line options the
   Test Runner can drill down to which specific tests failed and were skipped.
   The Test Runner also notes the time required to execute each test, and
   the aggregate time taken by the Decoders and Encoders.  (Despite Python
   reputation, the Python script is comparatively fast, on the order of
   milliseconds.)

Any program in Go, Rust, C, etc., must perform all these steps, although
the configuration files and command-line options aren't part of the
specification.

