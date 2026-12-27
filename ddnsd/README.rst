.. SPDX-License-Identifier: GPL-2.0-only
.. SPDX-FileCopyrightText: 2026 misal1337

ddnsd
=====

``ddnsd`` keeps names at Dynamic DNS providers pointed at the stick's address
on the internet, and gets the panel a certificate for one of them from Let's
Encrypt or ZeroSSL.

* **IPv4 and IPv6 are told apart.** Each has its own record and its own state.
  IPv6 is the connection's own address, or that of a local network of it.
* **A private address is told to no one**: one of a private network, or behind
  the operator's NAT (``100.64.0.0/10``). The name waits, and goes on by
  itself once the connection has a public address.
* **The providers** are those of OpenWrt's ddns-scripts that take an update by
  an address (``src/providers.c``), with Cloudflare, Hetzner, Gandi and Porkbun
  by their own interfaces, and an address of one's own, in which
  ``[DOMAIN]``, ``[IP]``, ``[USERNAME]`` and ``[PASSWORD]`` are filled in.
* **The certificate** is got by ACME, the name proven by a TXT record at its
  provider (Cloudflare, Duck DNS or dynv6), so no port is opened. It is asked
  for again 20 days before its end.

It runs as the account ``ddns``, without a power of root's, and only while a
name is set up. ``onu-config ddns`` keeps the settings and starts it;
``onu-apply`` tells it the connections in ``/run/onu-conns``; its state is in
``/run/ddnsd/state``. The certificate goes to ``onu-config tls own`` through
``onu-act``, which is all ubusd lets it ask for.

The TLS is BearSSL's, ``third_party/bearssl``: the files of release 0.6 the
program needs, as they came. A server is taken only with TLS 1.2 and a
certificate of one of the authorities of ``src/anchors.c``. Where the stick's
clock is not set, the time to judge it by is asked of a public NTP server.

Tests
-----

``make check`` runs the tests that need no network, and ``make pebble`` gets a
certificate from Pebble, the test authority of Let's Encrypt.
``onu-utils/tests/kernel/router-ns.sh`` runs the program in network namespaces,
with a provider of its own and addresses that turn private and public.
