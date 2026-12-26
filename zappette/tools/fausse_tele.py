"""Fausse télé Android TV Remote v2, sur 127.0.0.1:16467 (association) et 16466 (commandes).
Décode avec les classes protobuf d'androidtvremote2 : pip install androidtvremote2==0.3.3 pyopenssl
Usage : python fausse_tele.py DOSSIER   (y écrit code.txt et recu.txt)"""
import hashlib, pathlib, secrets, socket, sys, threading
from androidtvremote2 import polo_pb2 as polo, remotemessage_pb2 as rm
from androidtvremote2.certificate_generator import generate_selfsigned_cert
from androidtvremote2.pairing import _get_modulus_and_exponent, _int_to_bytes, _create_message
from cryptography import x509
from OpenSSL import SSL, crypto

out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
for n in ("code.txt", "recu.txt"): (out / n).unlink(missing_ok=True)
(out / "recu.txt").write_text("")
cert, key = generate_selfsigned_cert("atvremote/faux/faux/Fausse tele/00")

def read(s):
    n = shift = 0
    while True:
        b = s.recv(1)
        if not b: raise EOFError
        n |= (b[0] & 127) << shift; shift += 7
        if b[0] < 128: break
    d = b""
    while len(d) < n:
        c = s.recv(n - len(d))
        if not c: raise EOFError
        d += c
    return d

def send(s, m):
    d = m.SerializeToString(); n = len(d); h = b""
    while n > 127: h += bytes([n & 127 | 128]); n >>= 7
    s.sendall(h + bytes([n]) + d)

def polo_read(s):
    m = polo.OuterMessage(); m.ParseFromString(read(s)); assert m.status == 200 and m.protocol_version == 2; return m

def pair(s):
    client = s.get_peer_certificate().to_cryptography()
    assert polo_read(s).pairing_request.service_name == "atvremote"
    m = _create_message(); m.pairing_request_ack.server_name = "faux"; send(s, m)
    assert polo_read(s).options.input_encodings[0].symbol_length == 6
    m = _create_message(); m.options.preferred_role = 2; send(s, m)
    assert polo_read(s).configuration.encoding.type == 3
    m = _create_message(); m.configuration_ack.SetInParent(); send(s, m)
    nonce = secrets.token_bytes(2); h = hashlib.sha256()
    for c in (client, x509.load_pem_x509_certificate(cert)):
        for v in _get_modulus_and_exponent(c): h.update(_int_to_bytes(v))
    h.update(nonce)
    (out / "code.txt").write_text("%02X" % h.digest()[0] + nonce.hex().upper())
    assert polo_read(s).secret.secret == h.digest()
    m = _create_message(); m.secret_ack.secret = h.digest(); send(s, m)

def remote(s):
    m = rm.RemoteMessage(); m.remote_configure.code1 = 639; m.remote_configure.device_info.model = "faux"; send(s, m)
    while True:
        r = rm.RemoteMessage(); r.ParseFromString(read(s))
        m = rm.RemoteMessage()
        if r.HasField("remote_configure"): m.remote_set_active.SetInParent(); send(s, m)
        elif r.HasField("remote_set_active"): m.remote_start.started = True; send(s, m)
        elif r.HasField("remote_app_link_launch_request"):
            m.remote_ime_key_inject.app_info.app_package = "com.google.android.youtube.tv"; send(s, m)
        with (out / "recu.txt").open("a", encoding="utf-8") as f: f.write(str(r) + "\n")

def serve(port, handler):
    ctx = SSL.Context(SSL.TLS_SERVER_METHOD)
    ctx.use_certificate(crypto.load_certificate(crypto.FILETYPE_PEM, cert))
    ctx.use_privatekey(crypto.load_privatekey(crypto.FILETYPE_PEM, key))
    # Comme la vraie télé, on demande un certificat client et on accepte les auto-signés.
    ctx.set_verify(SSL.VERIFY_PEER | SSL.VERIFY_FAIL_IF_NO_PEER_CERT, lambda *a: True)
    listener = socket.create_server(("127.0.0.1", port))
    def run(raw):
        try:
            s = SSL.Connection(ctx, raw); s.set_accept_state(); s.do_handshake(); handler(s)
        except (EOFError, SSL.Error): pass
    while True:
        threading.Thread(target=run, args=(listener.accept()[0],), daemon=True).start()

threading.Thread(target=serve, args=(16467, pair), daemon=True).start()
print("prete", flush=True)
serve(16466, remote)
