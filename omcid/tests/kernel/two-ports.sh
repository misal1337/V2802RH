#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# An ONU of two LAN ports end to end, in four network namespaces: an operator
# with a PPPoE server, the ONU, bridged by the daemon's own backend
# (two_ports.c), and a router behind each port, which dials a session of its
# own. Both sessions run at the same time over the one fibre: one for IPv4
# alone and one for IPv6 alone, then the other way round, untagged, tagged by
# the router and in a VLAN for each port. It needs root, tc, pppd and rp-pppoe.
#
#   omcid/tests/kernel/two-ports.sh PATH-OF-two_ports

set -u
TWO=$(realpath "$1")
T=$(mktemp -d)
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

clean() {
	pkill -f "$T" 2>/dev/null
	pkill pppoe-server 2>/dev/null
	pkill pppd 2>/dev/null
	sleep 1
	for ns in olt onu blue yellow; do ip netns del $ns 2>/dev/null; done
	return 0
}
trap 'clean; rm -rf "$T" /run/onu-routed-port' EXIT
rm -f /run/onu-routed-port

# net [VLAN:GEM...]: the wires, with the operator's side in each VLAN
net() {
	clean
	for ns in olt onu blue yellow; do
		ip netns add $ns && ip -n $ns link set lo up
	done
	ip link add wan0 netns blue type veth peer name eth0 netns onu
	ip link add wan0 netns yellow type veth peer name eth1 netns onu
	ip -n onu link add pon type dummy
	for ns in blue yellow; do ip -n $ns link set wan0 up; done
	for d in eth0 eth1 pon; do ip -n onu link set $d up; done
	for pair in "$@"; do
		vid=${pair%%:*} gem=${pair#*:}
		ip link add "fib$gem" netns olt type veth peer name "gem$gem" netns onu
		ip -n olt link set "fib$gem" up
		ip -n onu link set "gem$gem" up
		ip -n olt link add link "fib$gem" name "v$vid" type vlan id "$vid"
		ip -n olt link set "v$vid" up
		printf 'noauth\nmtu 1492\nmru 1492\nipv6 ,\nlcp-echo-interval 5\n' >"$T/server"
		in_ns olt pppoe-server -I "v$vid" -L 10.$((vid / 10)).0.1 \
			-R 10.$((vid / 10)).0.10 -N 20 -O "$T/server"
	done
}

# dial ROUTER INTERFACE v4|v6
dial() {
	local only='noipv6 ipcp-accept-local ipcp-accept-remote'
	[ "$3" = v4 ] || only='noip ipv6 ,'
	# shellcheck disable=SC2086
	in_ns "$1" pppd plugin pppoe.so "$2" noauth user "$1" nodetach \
		ifname ppp0 mtu 1492 mru 1492 noipdefault $only \
		>"$T/$1.log" 2>&1 &
}

session_v4() {
	local peer
	for _ in $(seq 20); do
		peer=$(ip -n "$1" -4 -o addr show dev ppp0 2>/dev/null | sed -n 's/.* peer \([0-9.]*\).*/\1/p')
		[ -z "$peer" ] || break
		sleep 1
	done
	[ -n "$peer" ] || { tail -n 4 "$T/$1.log"; return 1; }
	in_ns "$1" ping -q -c 20 -i 0.05 -s 1400 -W 2 "$peer" | grep ' 0% packet loss'
}
session_v6() {
	for _ in $(seq 20); do
		ip -n "$1" -6 -o addr show dev ppp0 2>/dev/null | grep -q fe80 && break
		sleep 1
	done
	sleep 2
	in_ns "$1" ping -6 -c 20 -i 0.05 -s 1400 -W 2 ff02::1%ppp0 >"$T/$1.p6" 2>&1
	# Another address than the router's own answers: the operator's end.
	own=$(ip -n "$1" -6 -o addr show dev ppp0 | sed -n 's/.*inet6 \(fe80[^ /]*\).*/\1/p' | head -n 1)
	grep 'bytes from fe80' "$T/$1.p6" | grep -v "$own%" | grep -q . ||
		{ tail -n 4 "$T/$1.log" "$T/$1.p6"; return 1; }
}
only_v4() { ! ip -n "$1" -6 -o addr show dev ppp0 | grep -q inet6; }
only_v6() { ! ip -n "$1" -4 -o addr show dev ppp0 | grep -q inet; }

both() { # title, blue's interface, yellow's
	for way in "v4 v6" "v6 v4"; do
		# shellcheck disable=SC2086
		set -- "$1" "$2" "$3" $way
		echo "$1: blue port IP$4 only, yellow port IP$5 only"
		dial blue "$2" "$4"
		dial yellow "$3" "$5"
		check "the blue port's session carries IP$4" "session_$4" blue
		check "the yellow port's session carries IP$5" "session_$5" yellow
		check "the blue port still has it with both up" "session_$4" blue
		check "the blue port has IP$4 alone" "only_$4" blue
		check "the yellow port has IP$5 alone" "only_$5" yellow
		pkill pppd
		sleep 2
		set -- "$1" "$2" "$3"
		# pkill took the server's sessions too; the server itself stays.
	done
}

for m in 8021q pppoe ppp_async cls_flower act_vlan act_gact sch_ingress; do modprobe $m 2>/dev/null; done
mkdir -p /run/omcid

echo "== before the ONU is set up"
net 100:7
dial yellow wan0 v4
sleep 6
check "no session without the bridge" not ip -n yellow link show ppp0
pkill pppd

echo "== the ONU tags the untagged frames"
net 100:7
in_ns onu "$TWO" 100:7 untagged=100
check "both ports are in the bridge" test "$(ip -n onu -o link show master omcibr0 | grep -c ' eth[01]@')" = 2
both "untagged" wan0 wan0
in_ns blue ip address add 192.0.2.1/24 dev wan0
in_ns yellow ip address add 192.0.2.2/24 dev wan0
check "the two ports do not reach each other" not in_ns blue ping -c 3 -W 1 192.0.2.2

echo "== the router tags its frames"
net 100:7
in_ns onu "$TWO" 100:7
for ns in blue yellow; do
	ip -n $ns link add link wan0 name wan0.100 type vlan id 100
	ip -n $ns link set wan0.100 up
done
both "tagged" wan0.100 wan0.100

echo "== a VLAN for each port"
net 100:7 200:8
in_ns onu "$TWO" 100:7 200:8
ip -n blue link add link wan0 name wan0.100 type vlan id 100
ip -n blue link set wan0.100 up
ip -n yellow link add link wan0 name wan0.200 type vlan id 200
ip -n yellow link set wan0.200 up
both "a VLAN each" wan0.100 wan0.200

echo "== the blue port in the bridge, the yellow one the ONU's own, one VLAN for both"
# With a channel of another VLAN beside it, as an operator's line has.
net 100:7 660:8
printf 'eth1\n100\n' >/run/onu-routed-port
in_ns onu "$TWO" 100:7 660:8 untagged=100
check "the blue port alone is in the bridge" \
	test "$(ip -n onu -o link show master omcibr0 | grep -o ' eth[01]@' | tr -d ' @\n')" = eth0
check "the yellow port has none of the bridge's filters" \
	test -z "$(in_ns onu tc filter show dev eth1 ingress 2>/dev/null)"
ip -n onu link add link omcibr0 name wan100 type vlan id 100
ip -n onu link set wan100 address 00:00:5e:00:53:64
ip -n onu link set wan100 up
dial blue wan0 v4
dial onu wan100 v4
check "the blue port's router has a session through the bridge" session_v4 blue
check "the ONU has one of its own in the same VLAN" session_v4 onu
check "the blue port still has it with both up" session_v4 blue
# A static address beside the ONU's session, on the same interface.
vid=$(ip -n olt -o link show type vlan | sed -n 's/^[0-9]*: \(v100\)@.*/\1/p')
ip -n olt address add 203.0.113.1/24 dev "$vid"
ip -n onu address add 203.0.113.20/24 dev wan100
check "a static address in that VLAN reaches the operator" in_ns onu ping -c 3 -W 2 203.0.113.1
pkill pppd

# page PORT-IN-BRIDGE PORT-OF-THE-ONU: the page's interfaces, routes and rules as
# onu-mgmt, onu-apply and onu-pvid put them, and a page at one address.
page() {
	ip -n onu link add link eth0 name mgmt type vlan id 4094
	ip -n onu link add link eth1 name mgmtb type vlan id 4094
	ip -n onu link set mgmt up
	ip -n onu link set mgmtb up
	in_ns onu sysctl -qw net.ipv4.tcp_fwmark_accept=1 net.ipv4.fwmark_reflect=1 \
		net.ipv4.conf.all.rp_filter=0 net.ipv4.conf.mgmt.rp_filter=0 \
		net.ipv4.conf.mgmtb.rp_filter=0 "net.ipv4.conf.$2.rp_filter=1"
	ip -n onu address add 198.51.100.1/24 dev mgmt
	ip -n onu address add 198.51.100.1/32 dev mgmtb
	ip -n onu address add 198.51.100.1/24 dev "$2"
	ip -n onu route add 198.51.100.0/24 dev mgmt table 130
	ip -n onu route add 198.51.100.0/24 dev mgmtb table 131
	ip -n onu route add 198.51.100.0/24 dev "$2" table 132
	ip -n onu rule add fwmark 0x4d priority 90 lookup 130
	ip -n onu rule add fwmark 0x4e priority 90 lookup 131
	ip -n onu rule add to 198.51.100.0/24 priority 91 lookup 132
	in_ns onu nft -f - <<'NFT'
table inet marks {
	chain marks {
		type filter hook prerouting priority mangle; policy accept;
		iifname "mgmt" meta mark set 0x4d
		iifname "mgmtb" meta mark set 0x4e
	}
}
NFT
	in_ns onu tc qdisc add dev "$1" clsact 2>/dev/null
	in_ns onu tc filter add dev "$1" ingress pref 4 protocol ip flower \
		dst_ip 198.51.100.1 action vlan push id 4094
	in_ns onu tc filter add dev "$1" ingress pref 5 protocol arp flower \
		arp_tip 198.51.100.1 action vlan push id 4094
	in_ns onu tc filter add dev "$1" egress pref 3 protocol 802.1Q flower \
		vlan_id 4094 action vlan pop
	echo page >"$T/index.html"
	in_ns onu python3 -m http.server -d "$T" -b 198.51.100.1 80 >/dev/null 2>&1 &
	sleep 2
	# The same address behind both ports is the hardest there is.
	for ns in blue yellow; do ip -n $ns address add 198.51.100.50/24 dev wan0; done
	for ns in blue yellow blue yellow; do
		check "the page answers on the $ns port" \
			in_ns "$ns" curl -sf -m 5 -o /dev/null http://198.51.100.1/index.html
		check "and a ping there" in_ns "$ns" ping -c 2 -W 2 198.51.100.1
	done
	pkill -f "http.server -d $T"
}

echo "== the page at one address from both ports, the blue one in the bridge"
page eth0 eth1

echo "== the yellow port in the bridge, the blue one the ONU's own"
net 100:7
printf 'eth0\n100\n' >/run/onu-routed-port
in_ns onu "$TWO" 100:7 untagged=100
check "the yellow port alone is in the bridge" \
	test "$(ip -n onu -o link show master omcibr0 | grep -o ' eth[01]@' | tr -d ' @\n')" = eth1
ip -n onu link add link omcibr0 name wan100 type vlan id 100
ip -n onu link set wan100 address 00:00:5e:00:53:64
ip -n onu link set wan100 up
dial yellow wan0 v4
dial onu wan100 v4
check "the yellow port's router has a session through the bridge" session_v4 yellow
check "the ONU has one of its own in the same VLAN" session_v4 onu
pkill pppd

echo "== the page at one address from both ports, the yellow one in the bridge"
page eth1 eth0
rm -f /run/onu-routed-port

echo "two-ports: $checks checks, $failures failed"
[ "$failures" -eq 0 ]
