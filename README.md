This project implements the ELTN spec located at
<https://frank-mitchell.com/projects/eltn/> or
<https://github.com/frank-mitchell-com/eltn-c/blob/main/doc/eltn.md>
according to the (probably out of date) design at
<https://frank-mitchell.com/projects/eltn-c/>

## Building ELTN-C

The Makefile requires no configuration step (as yet), but I have only tested
it on Linux and under UCRT64/MSYS2 on Windows.  It requires no other libaries
besides `libc` and maybe the math library.

If you have GNU Make, GCC, and the usual suite of Posix tools, simply type:

```sh
$ make
```

This makes the static library and runs all unit tests.

### Linux

To make a shared library and install in the default (Linux) directories of
`/usr/local`, type:

```sh
$ sudo make install
```

If you just want to create the shared library, use the `posix` target.


### Windows (UCRT64/MSYS2)

To make a DLL and bundle it and the header file in a zipped directory, type

```sh
$ make dist
```

You should have a file named `eltnc-$(VERSION).zip` in the project's main
directory.

To simply make the DLL, use the `mingw` target.


### Other Build Systems

I have not tried other build systems, particularly the Microsoft compiler.
I tried to stick to the C'11/C'17 standard, but there must be special cases
I have not considered, or platforms that excludes.  Patches would be welcome.


## Using ELTN-C

### `ELTN_Parser`

ELTN-C uses a pull parser; you point it at some text using 
`ELTN_Parser_parse()`, `ELTN_Parser_read_file()`, or `ELTN_Parser_read()`
then turn the crank, so to speak, with
`ELTN_Parser_has_next()`, `ELTN_Parser_next()`, and `ELTN_Parser_event()` 
until the document is done.

[A sample parser program](examples/eventlog.c) reads a document
and prints out all the events it finds.

### `ELTN_Emitter`

The emitter is the parser in reverse: the caller issues events to the emitter,
which then builds an internal representation of a document, assuming the
caller has not violated any constraints.  They can then write the document
as a string (`ELTN_Emitter_write_string()`), file (`ELTN_Emitter_write_file()`),
or any other method somebody can code (`ELTN_Emitter_write()`).

- A [sample program](examples/eltn2eltn.c) translates ELTN to ELTN for
  demonstration purposes.

- [A more useful program](examples/json2eltn.c) parses a JSON document
  using an included [JSON parser](https://github.com/DaveGamble/cJSON)
  and emits the equivalent in ELTN.

- [Another emitter program](examples/toml2eltn.c) translates a TOML document
  using a [TOML parser](https://github.com/cktan/tomlc17).

## Releases

For a roadmap of current and future development, see [ROADMAP.md](./ROADMAP.md).
