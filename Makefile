C_COMPILER     ?= gcc
BUILD_TYPE     ?= Release
INSTALL_PREFIX ?= /usr/local
CFLAGS         ?= '-Wextra -Wall -Wpedantic'

default: all

.PHONY: ark-test baptize-test all unit-test jit-unit-test cdiff-test interop-test corpus-test libs-test check machine-test lsp-test

# To add sqlite3 support add -DHCC_LINK_SQLITE3=1 to the below like so:
#```
#all:
#	cmake -S ./src -B ./build -G 'Unix Makefiles' \
#		-DCMAKE_C_COMPILER=$(_C_COMPILER) \
#		-DCMAKE_BUILD_TYPE=$(_BUILD_TYPE) \
#		-DHCC_LINK_SQLITE3=1 \
#		&& $(MAKE) -C ./build -j2
#```

all:
	cmake -S ./src \
		-B ./build \
		-G 'Unix Makefiles' \
		-DCMAKE_C_COMPILER=$(C_COMPILER) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(INSTALL_PREFIX) \
		-DCMAKE_C_FLAGS=$(CFLAGS) \
		-DCMAKE_EXPORT_COMPILE_COMMANDS=on \
		-DHCC_ENABLE_JIT=on \
		&& $(MAKE) -C ./build -j2

install:
	$(MAKE) -C ./build install

release-unit-test:
	$(MAKE) -C ./build unit-test

# Hermetic, and exits non-zero on a failure. Builds libtos from the tree
# into ./build/test-prefix, so nothing needs installing first.
unit-test:
	./src/tests/run.sh

jit-unit-test:
	./src/tests/run.sh --jit

# Differential: each src/tests/cdiff/*.c is built by cc and by hcc
# (AOT, -jit, -O) and must print the same and exit the same.
cdiff-test:
	./src/tests/cdiff/run.sh

# C ABI: hcc and cc objects linked both ways (structs by value, structs
# through `...`, callbacks), and HolyC calling C through a header.
interop-test:
	./src/tests/interop/run.sh

# c-testsuite at a pinned commit (fetched into ./build/corpus), every
# test in -jit, AOT and -O. Fails on a regression against
# src/tests/corpus/known-failures.txt.
corpus-test:
	./src/tests/corpus/run.sh

# The Covenants in ./covenants (cJSON, jsmn, tinyexpr at pinned commits,
# fetched once into ./build/ark-home): `ark judge` compares each test
# program's output under hcc with the C compiler's build.
libs-test:
	./src/tests/libs/run.sh

# Baptize, C to HolyC: each cdiff test and passing corpus test is
# converted, and the HolyC must behave as the C does (-jit, AOT, -O).
# Fails on a regression against src/tests/baptize/known-failures.txt.
baptize-test:
	./src/tests/baptize/run.sh

# Ark, the package tool, on local fixtures: new, build, run, uses,
# judge, baptize, and judge failing when hcc and cc disagree.
ark-test:
	./src/tests/ark/run.sh

# Everything hermetic. corpus-test and libs-test fetch once over the
# network, then reuse ./build.
check: unit-test jit-unit-test cdiff-test interop-test corpus-test libs-test baptize-test ark-test
	./src/tests/run.sh --cflags=-O

# The assembler, encoders and machine IR, tested on their own.
machine-test:
	$(MAKE) -C ./src/machine CC=cc
	cd ./src/machine && ./test_aarch64 && ./test_x86_64 && ./test_jit \
		&& ./test_mir_arm64 && ./test_mir_x86_64

# Hermetic: builds libtos from the tree into a local prefix and
# compiles the (HolyC) harness against it, so the suite tests in-tree
# sources - never whatever happens to be installed in /usr/local.
lsp-test:
	mkdir -p ./build/test-prefix/include ./build/test-prefix/lib
	cp ./src/holyc-lib/tos.HH ./build/test-prefix/include/tos.HH
	cd ./src/holyc-lib && ../../hcc -fPIC -lib tos --install-dir=$(CURDIR)/build/test-prefix ./all.HC
	cd ./src/tests/lsp && ../../../hcc --install-dir=$(CURDIR)/build/test-prefix ./run_lsp_tests.HC -o lsp-test-runner && ./lsp-test-runner

lib-tos:
	cd ./src/holyc-lib \
		&& ../../hcc -lib tos ./all.HC \
		&& cd ../../

clean:
	rm -rf ./build ./hcc
