#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# The end of a certificate as ddnsd reads it, against openssl's: of this
# century and past 2050, which is written another way, and of another name.
set -eu
B=$1
for days in 1 90 12000; do
	openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days $days \
		-subj /CN=x -addext subjectAltName=DNS:other.example.com,DNS:home.example.com \
		-keyout "$B/until.key" -out "$B/until.pem" 2>/dev/null
	want=$(date -u -d "$(openssl x509 -in "$B/until.pem" -noout -enddate | cut -d= -f2)" +%s)
	got=$("$B/test_ddnsd" until "$B/until.pem" home.example.com)
	[ "$got" = "$want" ] || {
		echo "until: $days days: $got, not $want" >&2
		exit 1
	}
	[ "$("$B/test_ddnsd" until "$B/until.pem" example.com)" = 0 ] || {
		echo "until: a certificate of another name is taken" >&2
		exit 1
	}
done
echo "the end of a certificate is openssl's"
