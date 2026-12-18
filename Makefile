# Makefile for ELTN parser and emitter in C 

CC=gcc
# CC=clang
# CC=tcc

LIBVERSION := $(file <VERSION.txt)
DLLVERSION := $(subst .,,$(LIBVERSION))

LIBNAME=eltn
HEADERNAME=eltn.h

SRCDIR=./src
OBJDIR=./obj
LIBDIR=./lib
DLLDIR=./obj-dll
TESTDIR=./test
SYSTDIR=./systest
SYSLBDR=./systest/lib

INSTALL_DIR=/usr/local
INSTALL_INC=$(INSTALL_DIR)/include/$(LIBNAME)-$(LIBVERSION)
INSTALL_LIB=$(INSTALL_DIR)/lib

DIST_NAME=$(LIBNAME)-$(LIBVERSION)

LIB=$(LIBDIR)/lib$(LIBNAME)-$(LIBVERSION).a
SHLIB=$(LIBDIR)/lib$(LIBNAME).so.$(LIBVERSION)
SHLIB_ALIAS=$(LIBDIR)/lib$(LIBNAME).so
SONAME=lib$(LIBNAME).so.$(LIBVERSION)
DLL=$(LIBDIR)/$(LIBNAME)$(DLLVERSION).dll
SYSTLIB=$(SYSLBDR)/libsystests.a

CFLAGS=-g -Wall -Wextra -fPIC -std=c17
IFLAGS= -I $(SRCDIR)
LFLAGS=-L$(LIBDIR) -l$(LIBNAME)-$(LIBVERSION) -lm

HEADERS=$(wildcard $(SRCDIR)/*.h)
SOURCES=$(wildcard $(SRCDIR)/*.c)
TESTSRCS=$(wildcard $(TESTDIR)/*.c)
TESTINCS=$(wildcard $(TESTDIR)/*.h)
SYSTSRCS=$(wildcard $(SYSTDIR)/*.c)
SYSLBRCS=$(wildcard $(SYSLBDR)/*.c)
SYSTHDRS=$(wildcard $(SYSLBDR)/*.h)
OBJECTS=$(patsubst $(SRCDIR)/%.c,$(OBJDIR)/%.o,$(SOURCES))
DLLOBJS=$(patsubst $(SRCDIR)/%.c,$(DLLDIR)/%.o,$(SOURCES))
TESTS=$(patsubst $(TESTDIR)/%.c,$(TESTDIR)/test-%,$(TESTSRCS))
SYSTESTS=$(patsubst $(SYSTDIR)/%.c,$(SYSTDIR)/%,$(SYSTSRCS))
SYSTOBJS=$(patsubst $(SYSLBDR)/%.c,$(SYSLBDR)/%.o,$(SYSLBRCS))

.PHONY: core posix mingw clean test install dist

core: $(LIB) test

posix: core $(SHLIB)

mingw: core $(DLL)

test: $(TESTS) $(SYSTESTS)

$(OBJDIR):
	mkdir -p $(OBJDIR)

$(LIBDIR):
	mkdir -p $(LIBDIR)

$(DLLDIR):
	mkdir -p $(DLLDIR)

$(OBJDIR)/%.o: $(SRCDIR)/%.c $(HEADERS) | $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(DLLDIR)/%.o: $(SRCDIR)/%.c $(HEADERS) | $(DLLDIR)
	$(CC) $(CFLAGS) -DELTN_BUILD_AS_DLL -c $< -o $@

$(LIB): $(OBJECTS) | $(LIBDIR)
	ar rcs $(LIB) $^ 

$(TESTDIR)/test-%: $(TESTDIR)/%.c $(LIB) $(HEADERS) $(TESTINCS)
	$(CC) -static $(CFLAGS) -O0 -I$(TESTDIR) $(IFLAGS) -o $@ $< $(LFLAGS)
	./$@

$(SYSLBDR)/%.o: $(SYSLBDR)/%.c | $(SYSTHDRS)
	$(CC) $(CFLAGS) -c $< -I $(SYSLBDR) -o $@

$(SYSTLIB): $(SYSTOBJS)
	ar rcs $(SYSTLIB) $^

$(SYSTDIR)/%: $(SYSTDIR)/%.c $(LIB) $(SYSTLIB) $(SYSTHDRS) $(HEADERS)
	$(CC) -static $(CFLAGS) -O0 $(IFLAGS) -I$(SYSLBDR) -o $@ $< -L$(SYSLBDR) -lsystests $(LFLAGS)

$(SHLIB): $(OBJECTS)
	$(CC) -shared -Wl,-soname,$(SONAME) -o $(SHLIB) $^
	ln -s -r $(SHLIB) $(SHLIB_ALIAS)

$(DLL): $(DLLOBJS)
	$(CC) -shared -o $(DLL) $^

install: $(LIB) $(SHLIB)
	mkdir -p $(INSTALL_LIB)
	mkdir -p $(INSTALL_INC)
	install -p -t $(INSTALL_LIB) $(LIB) $(SHLIB)
	install -p -t $(INSTALL_INC) $(SRCDIR)/$(HEADERNAME)

dist: $(LIB) $(DLL)
	mkdir -p $(DIST_NAME)/include
	mkdir -p $(DIST_NAME)/lib
	install -p -t $(DIST_NAME)/lib $(LIB) $(DLL)
	install -p -t $(DIST_NAME)/include $(SRCDIR)/$(HEADERNAME)
	zip -r $(DIST_NAME).zip $(DIST_NAME)
	rm -rf $(DIST_NAME)

clean:
	rm -rf $(OBJDIR) $(LIBDIR) $(DLLDIR)
	rm -f $(TESTS)
	rm -f $(SYSTESTS) $(SYSTOBJS) $(SYSTLIB)
