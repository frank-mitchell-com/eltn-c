# Makefile for ELTN parser and emitter in C 

CC=gcc
# CC=clang
# CC=tcc

EXMPDIR=.

ELTNDIR=..
ELTNINCDIR=$(ELTNDIR)/src
ELTNLIBDIR=$(ELTNDIR)/lib
ELTNVERSION := $(file <$(ELTNDIR)/VERSION.txt)
ELTNNAME=eltn
ELTNLIB=$(ELTNNAME)-$(ELTNVERSION)

JSONDIR=$(EXMPDIR)/json
JSONNAME=cjson
JSONLIB=$(JSONDIR)/lib$(JSONNAME).a

TOMLDIR=$(EXMPDIR)/toml
TOMLNAME=tomlc17
TOMLLIB=$(TOMLDIR)/lib$(TOMLNAME).a

CFLAGS=-g -Wall -Wextra -fPIC -std=c17
IFLAGS=-I$(ELTNINCDIR) -I$(JSONDIR) -I$(TOMLDIR)
LFLAGS=-L$(ELTNLIBDIR) -L$(JSONDIR) -L$(TOMLDIR) -l$(ELTNLIB) -l$(JSONNAME) -l$(TOMLNAME) -lm

EXMPSRCS=$(wildcard $(EXMPDIR)/*.c)
EXAMPLES=$(patsubst $(EXMPDIR)/%.c,$(EXMPDIR)/%.run,$(EXMPSRCS))
JSONSRCS=$(wildcard $(JSONDIR)/*.c)
JSONHDRS=$(wildcard $(JSONDIR)/*.h)
JSONOBJS=$(patsubst $(JSONDIR)/%.c,$(JSONDIR)/%.o,$(JSONSRCS))
TOMLSRCS=$(wildcard $(TOMLDIR)/*.c)
TOMLHDRS=$(wildcard $(TOMLDIR)/*.h)
TOMLOBJS=$(patsubst $(TOMLDIR)/%.c,$(TOMLDIR)/%.o,$(TOMLSRCS))

.PHONY: all clean

all: $(EXAMPLES) $(TOMLDIR)/lib$(TOMLNAME).a $(JSONDIR)/lib$(JSONNAME).a

$(JSONDIR)/%.o: $(JSONDIR)/%.c $(JSONHDRS)
	$(CC) $(CFLAGS) -c $< -o $@

$(TOMLDIR)/%.o: $(TOMLDIR)/%.c $(TOMLHDRS)
	$(CC) $(CFLAGS) -c $< -o $@

$(JSONLIB): $(JSONOBJS)
	ar rcs $(JSONLIB) $^ 

$(TOMLLIB): $(TOMLOBJS) | $(LIBDIR)
	ar rcs $(TOMLLIB) $^ 

$(EXMPDIR)/%.run: $(EXMPDIR)/%.c $(JSONLIB) $(TOMLLIB)
	$(CC) -static $(CFLAGS) -O0 $(IFLAGS) -o $@ $< $(LFLAGS)

clean:
	rm -f $(EXAMPLES) $(JSONOBJS) $(TOMLOBJS) $(JSONLIB) $(TOMLLIB)
