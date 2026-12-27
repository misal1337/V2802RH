#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
"""anchor.py: a self-signed RSA certificate in DER, as a trust anchor of BearSSL."""

import sys


def element(data, at):
    """The tag, the start of the value and the end of the element at @at."""
    tag, length, start = data[at], data[at + 1], at + 2
    if length & 0x80:
        count = length & 0x7F
        length = int.from_bytes(data[start:start + count], "big")
        start += count
    return tag, start, start + length


def children(data, start, end):
    """The elements of a constructed value: (tag, first byte, value, end)."""
    found = []
    while start < end:
        tag, value, stop = element(data, start)
        found.append((tag, start, value, stop))
        start = stop
    return found


def main():
    data = open(sys.argv[1], "rb").read()
    _, start, end = element(data, 0)
    tbs = children(data, start, end)[0]
    parts = [p for p in children(data, tbs[2], tbs[3]) if p[0] != 0xA0]
    subject, spki = parts[4], parts[5]
    bits = children(data, spki[2], spki[3])[1]
    _, start, end = element(data, bits[2] + 1)
    modulus, exponent = (data[p[2]:p[3]].lstrip(b"\0") for p in children(data, start, end))
    for name, value in (("dn", data[subject[1]:subject[3]]), ("n", modulus), ("e", exponent)):
        print("static unsigned char pebble_%s[] = { %s };" % (name, ", ".join(map(str, value))))
    print("static const br_x509_trust_anchor pebble_anchors[] = { {")
    print("\t{ pebble_dn, sizeof(pebble_dn) }, BR_X509_TA_CA, { BR_KEYTYPE_RSA, { .rsa = {")
    print("\t\tpebble_n, sizeof(pebble_n), pebble_e, sizeof(pebble_e) } } } } };")


if __name__ == "__main__":
    main()
