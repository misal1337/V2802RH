#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
"""say.py ADDRESS PORT WORD [LOG DNS]: answers each request over HTTP with WORD.

With LOG it writes the path and the account of each one there that is an
update, and is a name server at the address DNS too: every name but
home.example.com, which has no address yet, is of ADDRESS.
"""

import base64
import http.server
import socket
import sys
import threading

ADDRESS, PORT, WORD = sys.argv[1], int(sys.argv[2]), sys.argv[3]
LOG = sys.argv[4] if len(sys.argv) > 4 else None


class Say(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if LOG and self.path.startswith("/update"):
            account = base64.b64decode(self.headers.get("Authorization", "Basic ")[6:]).decode()
            with open(LOG, "a") as log:
                log.write("%s %s\n" % (self.path, account))
        body = (WORD + "\n").encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


def names(address):
    server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    server.bind((address, 53))
    while True:
        asked, who = server.recvfrom(512)
        known = b"\x04home\x07example" not in asked and asked[-4:-2] == b"\0\x01"
        head = asked[:2] + b"\x81\x80\0\x01" + (b"\0\x01" if known else b"\0\0") + b"\0\0\0\0"
        record = b"\xc0\x0c\0\x01\0\x01\0\0\0\x1e\0\x04" + socket.inet_aton(ADDRESS)
        server.sendto(head + asked[12:] + (record if known else b""), who)


if LOG:
    threading.Thread(target=names, args=(sys.argv[5],), daemon=True).start()
http.server.HTTPServer((ADDRESS, PORT), Say).serve_forever()
