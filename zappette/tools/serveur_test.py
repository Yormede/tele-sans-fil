"""Sert UN fichier vidéo sur 127.0.0.1 avec requêtes Range : python serveur_test.py FICHIER [PORT]
À utiliser avec « adb reverse tcp:PORT tcp:PORT » pour essayer le lecteur de la télé depuis le PC."""
import http.server, os, re, sys
path, port = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 18080
size = os.path.getsize(path)

class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        m = re.fullmatch(r"bytes=(\d+)-(\d*)", self.headers.get("Range", ""))
        a, b = (int(m[1]), int(m[2] or size - 1)) if m else (0, size - 1)
        self.send_response(206 if m else 200)
        self.send_header("Content-Type", "video/mp4"); self.send_header("Content-Length", str(b - a + 1))
        self.send_header("Accept-Ranges", "bytes")
        if m: self.send_header("Content-Range", f"bytes {a}-{b}/{size}")
        self.end_headers()
        with open(path, "rb") as f:
            f.seek(a); left = b - a + 1
            while left > 0 and (d := f.read(min(left, 1 << 18))): self.wfile.write(d); left -= len(d)

    def handle(self):
        try: super().handle()
        except ConnectionError: pass  # la télé coupe à chaque déplacement

http.server.ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
