CC      ?= cc
CFLAGS  ?= -std=c11 -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE -Wall -Wextra -Wpedantic -O2
TARGET   = sparhttp
SRC      = main.c server.c http.c router.c
HDR      = server.h http.h router.h

all: $(TARGET)

$(TARGET): $(SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ $(SRC)

test: $(TARGET)
	bash tests/run.sh

clean:
	rm -f $(TARGET)

.PHONY: all test clean
