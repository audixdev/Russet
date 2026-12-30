#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Serves one file with byte ranges, as Apple's server does; prints its port. A file `<file>.mode` changes how:
drop N   ends each answer after N bytes, as a bad connection does
whole    ignores ranges
slow     sends 64 KB pieces with pauses"""
import http.server, os, re, sys, time

path = sys.argv[1]

class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_HEAD(self):
        self.send_response(200)
        self.send_header("Content-Length", str(os.path.getsize(path)))
        self.end_headers()
    def do_GET(self):
        try: mode = open(path + ".mode").read().split()
        except FileNotFoundError: mode = []
        size = os.path.getsize(path)
        m = re.fullmatch(r"bytes=(\d+)-(\d+)", self.headers.get("Range", ""))
        a, b = (int(m[1]), min(int(m[2]), size - 1)) if m and mode != ["whole"] else (0, size - 1)
        self.send_response(206 if m and mode != ["whole"] else 200)
        self.send_header("Content-Length", str(b - a + 1))
        self.end_headers()
        with open(path, "rb") as f:
            f.seek(a)
            data = f.read(b - a + 1)
        self.close_connection = True
        try:
            if mode[:1] == ["drop"]: self.wfile.write(data[: int(mode[1])])
            elif mode == ["slow"]:
                for i in range(0, len(data), 65536):
                    self.wfile.write(data[i : i + 65536]); time.sleep(0.05)
            else: self.wfile.write(data)
        except (BrokenPipeError, ConnectionResetError): pass

server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
print(server.server_port, flush=True)
server.serve_forever()
