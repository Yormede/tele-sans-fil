# Valeurs de reference calculees avec androidtvremote2, avec des certificats jetables.
import base64, hashlib
from androidtvremote2 import polo_pb2, remotemessage_pb2 as r
from androidtvremote2.pairing import _int_to_bytes,_get_modulus_and_exponent,_create_message
from androidtvremote2.certificate_generator import generate_selfsigned_cert
from cryptography import x509
from cryptography.hazmat.primitives.serialization import Encoding
def cert(): return x509.load_pem_x509_certificate(generate_selfsigned_cert("test")[0])
c,s=cert(),cert()
h=hashlib.sha256()
for k in (c,s):
    n,e=_get_modulus_and_exponent(k); h.update(_int_to_bytes(n)); h.update(_int_to_bytes(e))
h.update(bytes.fromhex("a1b2")); d=h.digest()
print("client="+base64.b64encode(c.public_bytes(Encoding.DER)).decode()); print("server="+base64.b64encode(s.public_bytes(Encoding.DER)).decode())
print("code="+("%02x"%d[0]+"a1b2").upper()); print("hash="+d.hex())
def o(name,m): print(name+"="+m.SerializeToString().hex())
m=_create_message(); m.pairing_request.client_name="Zappette é"; m.pairing_request.service_name="atvremote"; o("request",m)
m=_create_message(); m.options.preferred_role=1; e=m.options.input_encodings.add(); e.type=3; e.symbol_length=6; o("options",m)
m=_create_message(); m.configuration.client_role=1; m.configuration.encoding.type=3; m.configuration.encoding.symbol_length=6; o("configuration",m)
m=_create_message(); m.secret.secret=d; o("secret",m)
m=r.RemoteMessage(); x=m.remote_configure; x.code1=615; x.device_info.unknown1=1; x.device_info.unknown2="1"; x.device_info.package_name="atvremote"; x.device_info.app_version="1.0.0"; o("configure",m)
m=r.RemoteMessage(); m.remote_set_active.active=615; o("active",m)
m=r.RemoteMessage(); m.remote_ping_response.val1=300; o("pong",m)
m=r.RemoteMessage(); m.remote_key_inject.key_code=164; m.remote_key_inject.direction=3; o("key",m)
m=r.RemoteMessage(); m.remote_app_link_launch_request.app_link="https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=42s"; o("link",m)
