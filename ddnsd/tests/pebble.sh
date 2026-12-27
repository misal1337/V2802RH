#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# pebble.sh BUILD DIR: a certificate from Pebble, whose programs pebble and
# pebble-challtestsrv are in DIR, asked for as from Let's Encrypt; then what
# came is held against openssl: the name, the key and the chain.
set -eu
B=$1 P=$2
W=$B/pebble
mkdir -p "$W"
[ -s "$W/ca.der" ] || {
	echo "make pebble makes the test authority first" >&2
	exit 2
}
cat >"$W/config.json" <<EOF
{ "pebble": { "listenAddress": "127.0.0.1:14000", "managementListenAddress": "127.0.0.1:15000",
  "certificate": "$W/server.pem", "privateKey": "$W/server.key", "httpPort": 5002, "tlsPort": 5001 } }
EOF
"$P/pebble-challtestsrv" -http01 "" -https01 "" -tlsalpn01 "" -doh "" >"$W/dns.log" 2>&1 &
dns=$!
PEBBLE_WFE_NONCEREJECT=30 PEBBLE_VA_NOSLEEP=1 "$P/pebble" -config "$W/config.json" \
	-dnsserver 127.0.0.1:8053 >"$W/pebble.log" 2>&1 &
ca=$!
trap 'kill $dns $ca 2>/dev/null || :' EXIT
sleep 2
"$B/pebble_client" https://localhost:14000/dir >"$W/out" || {
	tail -n 30 "$W/pebble.log" >&2
	exit 1
}
head -n 1 "$W/out"
sed -n 's/^CHAIN=//p' "$W/out" | base64 -d >"$W/chain.der"
openssl x509 -inform DER -in "$W/chain.der" -out "$W/leaf.pem"
openssl x509 -in "$W/leaf.pem" -noout -ext subjectAltName | grep -q DNS:home.example.com
# The key that came is the certificate's: the same public point.
key=$(sed -n 's/^KEY=//p' "$W/out")
{
	printf '30310201010420%sa00a06082a8648ce3d030107' "$key"
} | xxd -r -p | openssl pkey -inform DER -pubout >"$W/a.pub"
openssl x509 -in "$W/leaf.pem" -noout -pubkey >"$W/b.pub"
cmp "$W/a.pub" "$W/b.pub"
echo "a certificate from Pebble, for its name and with its key"
