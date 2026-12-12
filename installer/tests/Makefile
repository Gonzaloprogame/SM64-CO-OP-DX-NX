# Host (PC) unit tests for the installer core. Usage: make -C installer/tests
CC      ?= cc
CFLAGS  ?= -O1 -g -Wall -Wextra -Werror -std=gnu11 -fsanitize=address,undefined
CORE    := ../source/core
SOURCES := test_core.c $(CORE)/hash.c $(CORE)/fsutil.c $(CORE)/manifest.c $(CORE)/rom.c $(CORE)/installer.c \
           $(CORE)/crypto.c $(CORE)/nca.c $(CORE)/forwarder.c

.PHONY: test clean
test: test_core
	./test_core

test_core: $(SOURCES) $(wildcard $(CORE)/*.h)
	$(CC) $(CFLAGS) -o $@ $(SOURCES)

clean:
	rm -f test_core make_forwarder_nsp
