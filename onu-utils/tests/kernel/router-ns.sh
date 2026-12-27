#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# The router's side end to end, in three network namespaces with the kernel's
# own nf_tables: the internet, the ONU and a device of its network. A port
# forwarded reaches the device and no other port does; the panel answers by
# the connection's address from the network and never from the internet; and
# ddnsd, without a power, tells a provider the address, holds its tongue while
# the address is a private one, and tells again once it is public. It needs
# root, nft-capable kernel, python3 and curl.
#
#   onu-utils/tests/kernel/router-ns.sh PATH-OF-onu-fw PATH-OF-ddnsd

set -u
FW=$(realpath "$1")
DDNSD=$(realpath "$2")
HERE=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
chmod 755 "$T"
checks=0
failures=0

check() { # text, command...
	local what=$1
	shift
	checks=$((checks + 1))
	if "$@" >"$T/out" 2>&1; then
		echo "  ok    $what"
	else
		failures=$((failures + 1))
		echo "  FAIL  $what"
		tail -n 5 "$T/out" | sed 's/^/        /'
	fi
}
not() { ! "$@"; }
in_ns() { ip netns exec "$@"; }
says() { # namespace, address, text
	in_ns "$1" curl -s -m 3 "http://$2" | grep -qx "$3"
}
waits() { # seconds, command...
	local n=$1
	shift
	while [ "$n" -gt 0 ]; do
		"$@" && return 0
		sleep 1
		n=$((n - 1))
	done
	return 1
}
# shellcheck disable=SC2329 # called by the trap
clean() {
	# shellcheck disable=SC2046 # the processes, one word each
	kill $(jobs -p) 2>/dev/null
	for ns in net onu dev; do ip netns pids $ns 2>/dev/null | xargs -r kill 2>/dev/null; done
	for ns in net onu dev; do ip netns del $ns 2>/dev/null; done
	rm -rf "$T" /run/onu-ddns /run/onu-conns /run/ddnsd
}
trap clean EXIT

for ns in net onu dev; do ip netns add $ns && ip -n $ns link set lo up; done
ip link add wan100 netns onu type veth peer name up0 netns net
ip link add net1 netns onu type veth peer name eth0 netns dev
ip -n net addr add 203.0.113.1/24 dev up0
ip -n net addr add 198.51.100.53/32 dev lo
ip -n onu addr add 203.0.113.7/24 dev wan100
ip -n onu addr add 192.168.1.1/24 dev net1
ip -n dev addr add 192.168.1.10/24 dev eth0
for l in "net up0" "onu wan100" "onu net1" "dev eth0"; do
	# shellcheck disable=SC2086 # two words
	set -- $l
	ip -n "$1" link set "$2" up
done
ip -n onu route add default via 203.0.113.1
ip -n dev route add default via 192.168.1.1
in_ns onu sysctl -qw net.ipv4.ip_forward=1

in_ns dev python3 -I "$HERE/say.py" 192.168.1.10 80 device &
in_ns onu python3 -I "$HERE/say.py" 192.168.1.1 80 panel &
in_ns net python3 -I "$HERE/say.py" 203.0.113.1 80 internet "$T/asked" 198.51.100.53 &

table() { # further lines
	printf '%s\n' "lan net1 192.168.1.0/24" "wan wan100" "out wan100" "offload off" \
		"default out allow" "default between block" \
		"fwd wan100 $ADDR tcp 8080 192.168.1.10 80" "$@" >"$T/fw.conf"
	in_ns onu "$FW" apply "$T/fw.conf"
}

echo "== a port forwarded"
ADDR=203.0.113.7
printf '%s\n' "mgmt mgmt*" "ipoe wan100" "lan net1 dhcp mgmt" >"$T/guard.conf"
check "the guard is taken" in_ns onu "$FW" guard "$T/guard.conf"
check "the table is taken" table
check "the device goes out by the ONU" waits 10 says dev 203.0.113.1 internet
check "its port is reached from the internet" says net 203.0.113.7:8080 device
check "another port is not" not says net 203.0.113.7:80 panel
check "the panel does not answer the network by the address of the connection" \
	not says dev 203.0.113.7 panel

echo "== the panel by its name"
check "the table with the panel is taken" \
	table "fwd net1 203.0.113.7 tcp 443 192.168.1.1 443" "fwd net1 203.0.113.7 tcp 80 192.168.1.1 80"
check "the panel answers the network there" says dev 203.0.113.7 panel
check "and never the internet" not says net 203.0.113.7:80 panel
check "the forward is still the device's" says net 203.0.113.7:8080 device

echo "== ddnsd"
mkdir -p /run/ddnsd
chown nobody /run/ddnsd
cat >/run/onu-ddns <<EOF
DDNS1_SERVICE=custom
DDNS1_HOST=home.example.com
DDNS1_USER=me
DDNS1_PASS=se cret
DDNS1_URL=http://[USERNAME]:[PASSWORD]@provider.example/update?h=[DOMAIN]&a=[IP]
DDNS1_FAMILY=both
DDNS1_ON=on
EOF
state() { grep -q "$1" /run/ddnsd/state; }
conns() { echo "ipoe:1 wan100 $1 198.51.100.53 net1" >/run/onu-conns; }
told() { [ "$(grep -c "$1" "$T/asked" 2>/dev/null)" = "$2" ]; }
ip -n onu addr add 100.64.0.7/24 dev wan100
: >"$T/asked"
conns 100.64.0.7
in_ns onu setpriv --reuid nobody --regid nogroup --clear-groups --no-new-privs \
	--bounding-set -all "$DDNSD" >"$T/ddnsd.log" 2>&1 &
check "a private address waits" waits 15 state '^1 v4 private [0-9]* 100.64.0.7 '
check "IPv6 waits without a public address" state '^1 v6 waiting '
check "and the provider hears nothing" told . 0
conns 203.0.113.7
check "a public one is told" waits 25 state '^1 v4 ok [0-9]* 203.0.113.7$'
check "once, with the account" told '^/update?h=home.example.com&a=203.0.113.7 me:se cret$' 1
ip -n onu addr add 2001:db8:1::7/64 dev net1 nodad
check "IPv6 is told by itself, of the network's address" waits 25 state '^1 v6 ok [0-9]* 2001:db8:1::7$'
check "and told with it" told '&a=2001:db8:1::7 me:se cret$' 1
conns 192.168.9.2
check "an address that turns private is told no more" waits 15 state '^1 v4 private [0-9]* 192.168.9.2 '
check "nor is it sent" told 192.168.9.2 0
conns 203.0.113.7
check "and back to public it goes on" waits 25 state '^1 v4 ok [0-9]* 203.0.113.7$'
rm /run/onu-conns
check "without a connection it waits" waits 15 state '^1 v4 waiting [0-9]* - the connection is down'
check "no secret is in its words" not grep -q "se cret" "$T/ddnsd.log" /run/ddnsd/state
[ "$failures" -eq 0 ] || cat "$T/ddnsd.log" /run/ddnsd/state "$T/asked"

echo "router-ns: $checks checks, $failures failed"
[ "$failures" -eq 0 ]
