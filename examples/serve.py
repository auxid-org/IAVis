#!/usr/bin/env python3
"""Serve a folder of WebGPU samples with the headers a pthreads WASM build needs.

IAVis builds for WASM with threads unless AUXID_WASM_THREADS=OFF, and a threaded build needs
SharedArrayBuffer, which browsers only allow on cross-origin isolated pages (COOP + COEP).

    python3 examples/serve.py out/build/IAVis-wasm32-emscripten/bin/Debug [port]

then open http://localhost:8000/iavis-webgpu-canvas2d.html (or the cube sample).
"""

import functools
import http.server
import sys


class IsolatedHandler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".mjs": "text/javascript",
                      ".wasm": "application/wasm"}

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8000
    handler = functools.partial(IsolatedHandler, directory=sys.argv[1])
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), handler) as httpd:
        print(f"Serving {sys.argv[1]} on http://localhost:{port}/")
        httpd.serve_forever()


if __name__ == "__main__":
    main()
