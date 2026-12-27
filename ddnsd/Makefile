# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# ddnsd: names at Dynamic DNS providers, and the panel's certificate.
#
#   make          build/ddnsd
#   make check    the tests, on any host with openssl
#   make pebble   a certificate from Pebble, the test authority of Let's
#                 Encrypt, whose programs are in the directory PEBBLE
#
# CC, CFLAGS and LDFLAGS come from the caller for a build for the board.
# BearSSL (third_party/bearssl) is the TLS and the cryptography: the files of
# release 0.6 the program needs and no other, as they come, without this
# tree's warnings, each function in a section of its own.

CC      ?= cc
CFLAGS  ?= -O2 -g
BUILD   ?= build

BEAR    := third_party/bearssl
# The portable code on every host, as on the board: a host's test tests that.
PORTABLE := -DBR_64=0 -DBR_LOMUL=0 -DBR_SSE2=0 -DBR_AES_X86NI=0 -DBR_RDRAND=0 -DBR_INT128=0 \
            -DBR_UMUL128=0 -DBR_POWER8=0
override CPPFLAGS += -Isrc -I$(BEAR)/inc -D_GNU_SOURCE
override WARN := -std=gnu11 -Wall -Wextra -Wmissing-prototypes -Wstrict-prototypes \
                 -Wshadow -Wpointer-arith -Wwrite-strings
SECTIONS := -ffunction-sections -fdata-sections

BEARSSL := $(patsubst %.c,$(BUILD)/%.o,$(sort $(wildcard $(BEAR)/src/*/*.c)))
PARTS   := $(addprefix $(BUILD)/src/,acme.o anchors.o conf.o http.o net.o provider.o providers.o \
	    text.o) $(BEARSSL)

.PHONY: all check pebble clean

all: $(BUILD)/ddnsd

$(BUILD)/$(BEAR)/%.o: $(BEAR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(PORTABLE) -I$(BEAR)/src $(CFLAGS) $(SECTIONS) -w -c -o $@ $<

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SECTIONS) $(WARN) -c -o $@ $<

$(BUILD)/ddnsd: $(BUILD)/src/main.o $(PARTS)
	$(CC) $(LDFLAGS) -Wl,--gc-sections -o $@ $^ $(LDLIBS)

$(BUILD)/test_ddnsd: $(BUILD)/tests/test_ddnsd.o $(PARTS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/pebble_client: $(BUILD)/tests/pebble_client.o $(PARTS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

check: $(BUILD)/ddnsd $(BUILD)/test_ddnsd
	$(BUILD)/test_ddnsd $(BUILD)
	openssl req -inform DER -in $(BUILD)/csr.der -noout -verify -text >$(BUILD)/csr.txt
	grep -q 'DNS:home.example.com' $(BUILD)/csr.txt
	sh tests/until.sh $(BUILD)

pebble: $(BUILD)/pebble_client
	sh tests/pebble.sh $(BUILD) $(PEBBLE)

clean:
	rm -rf $(BUILD)

# An authority of the test's own for Pebble's HTTPS, and it as an anchor.
$(BUILD)/pebble/pebble_anchor.h: tests/anchor.py
	@mkdir -p $(dir $@)
	openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj /CN=test-ca \
		-addext basicConstraints=critical,CA:TRUE -keyout $(BUILD)/pebble/ca.key \
		-out $(BUILD)/pebble/ca.pem
	openssl req -x509 -newkey rsa:2048 -nodes -days 20 -subj /CN=localhost \
		-CA $(BUILD)/pebble/ca.pem -CAkey $(BUILD)/pebble/ca.key \
		-addext basicConstraints=critical,CA:FALSE \
		-addext subjectAltName=DNS:localhost -keyout $(BUILD)/pebble/server.key \
		-out $(BUILD)/pebble/server.pem
	openssl x509 -in $(BUILD)/pebble/ca.pem -outform DER -out $(BUILD)/pebble/ca.der
	python3 -I tests/anchor.py $(BUILD)/pebble/ca.der >$@

$(BUILD)/tests/pebble_client.o: override CPPFLAGS += -I$(BUILD)/pebble
$(BUILD)/tests/pebble_client.o: $(BUILD)/pebble/pebble_anchor.h
