"""TLS 1.3 client handshake against a local OpenSSL server."""

import os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import ssl
import subprocess
import threading
import unittest

from decomp.mods.lib.mbedtls.tests import host_objects as tls
from decomp.mods.lib.mbedtls.tests.certificates import openssl
from tools.ctest.ninja import HostBuilder, HostBuildFailure, HostLink


COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[3]

BUILD = COMPONENT / "out" / "tests" / "handshake"


class _TlsHttpServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, certificate, key):
        self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.context.minimum_version = ssl.TLSVersion.TLSv1_3
        self.context.maximum_version = ssl.TLSVersion.TLSv1_3
        self.context.load_cert_chain(certificate, key)
        super().__init__(address, _TlsHandler)

    def get_request(self):
        connection, address = super().get_request()
        return self.context.wrap_socket(connection, server_side=True), address


class _TlsHandler(BaseHTTPRequestHandler):
    def log_message(self, format, *arguments):
        pass

    def do_GET(self):
        body = b"ok"
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def build_programs() -> tuple[Path, Path]:
    common = (*tls.library(), tls.ROOTS)
    requests = tuple(HostLink(f"mbedtls-{name}",
                              (*common, tls.object_for(COMPONENT / "tests" / f"{name}.c"), tls.HOST_PLATFORM))
                     for name in ("client", "roots"))
    builder = HostBuilder(ROOT, cc=os.environ.get("CC", "cc"))
    client, roots = builder.build_checks(requests)
    if isinstance(client, HostBuildFailure):
        raise client
    if isinstance(roots, HostBuildFailure):
        raise roots
    return client, roots


class HandshakeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.openssl = openssl()
        BUILD.mkdir(parents=True, exist_ok=True)
        cls.server = None
        cls.rsa_server = None
        cls.make_chain()
        cls.make_rsa_chain()
        cls.executable, cls.roots_executable = build_programs()
        cls.server = cls.start_server(cls.server_certificate, cls.server_key)
        cls.port = cls.server.server_address[1]
        cls.server_thread = threading.Thread(target=cls.server.serve_forever,
                                             daemon=True)
        cls.server_thread.start()
        cls.rsa_server = cls.start_server(cls.rsa_server_certificate,
                                          cls.rsa_server_key)
        cls.rsa_port = cls.rsa_server.server_address[1]
        cls.rsa_server_thread = threading.Thread(target=cls.rsa_server.serve_forever,
                                                 daemon=True)
        cls.rsa_server_thread.start()

    @classmethod
    def tearDownClass(cls):
        if getattr(cls, "server", None) is not None:
            cls.server.shutdown()
            cls.server.server_close()
            cls.server_thread.join(timeout=5)
        if getattr(cls, "rsa_server", None) is not None:
            cls.rsa_server.shutdown()
            cls.rsa_server.server_close()
            cls.rsa_server_thread.join(timeout=5)

    @classmethod
    def make_chain(cls):
        ca_key = BUILD / "ca.key"
        ca = BUILD / "ca.pem"
        server_key = BUILD / "server.key"
        request = BUILD / "server.csr"
        server = BUILD / "server.pem"
        extensions = BUILD / "server.ext"
        extensions.write_text("subjectAltName=DNS:localhost\n")
        subprocess.run([cls.openssl, "req", "-x509", "-newkey", "ec",
                        "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes",
                        "-pkeyopt", "ec_param_enc:named_curve",
                        "-keyout", str(ca_key), "-out", str(ca), "-days", "1",
                        "-subj", "/CN=FM TLS Test CA"], check=True,
                       capture_output=True)
        subprocess.run([cls.openssl, "req", "-newkey", "ec",
                        "-pkeyopt", "ec_paramgen_curve:P-256",
                        "-pkeyopt", "ec_param_enc:named_curve", "-nodes",
                        "-keyout", str(server_key), "-out", str(request),
                        "-subj", "/CN=localhost"], check=True, capture_output=True)
        subprocess.run([cls.openssl, "x509", "-req", "-sha256", "-in", str(request),
                        "-CA", str(ca), "-CAkey", str(ca_key),
                        "-CAcreateserial", "-out", str(server), "-days", "1",
                        "-extfile", str(extensions)], check=True,
                       capture_output=True)
        cls.ca = ca
        cls.server_certificate = server
        cls.server_key = server_key

    @classmethod
    def make_rsa_chain(cls):
        ca_key = BUILD / "rsa_ca.key"
        ca = BUILD / "rsa_ca.pem"
        server_key = BUILD / "rsa_server.key"
        request = BUILD / "rsa_server.csr"
        server = BUILD / "rsa_server.pem"
        extensions = BUILD / "rsa_server.ext"
        extensions.write_text("subjectAltName=DNS:localhost\n")
        subprocess.run([cls.openssl, "req", "-x509", "-newkey", "rsa:2048",
                        "-nodes", "-keyout", str(ca_key), "-out", str(ca),
                        "-days", "1", "-subj", "/CN=FM TLS RSA Test CA"],
                       check=True, capture_output=True)
        subprocess.run([cls.openssl, "req", "-newkey", "rsa:2048", "-nodes",
                        "-keyout", str(server_key), "-out", str(request),
                        "-subj", "/CN=localhost"], check=True, capture_output=True)
        subprocess.run([cls.openssl, "x509", "-req", "-sha256", "-in", str(request),
                        "-CA", str(ca), "-CAkey", str(ca_key),
                        "-CAcreateserial", "-out", str(server), "-days", "1",
                        "-extfile", str(extensions)], check=True,
                       capture_output=True)
        cls.rsa_ca = ca
        cls.rsa_server_certificate = server
        cls.rsa_server_key = server_key

    @classmethod
    def start_server(cls, certificate, key):
        return _TlsHttpServer(("127.0.0.1", 0), certificate, key)

    def test_tls13_chacha20_handshake_and_request(self):
        result = subprocess.run([str(self.executable), "localhost", str(self.port),
                                 str(self.ca)], text=True, capture_output=True,
                                timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("version=TLSv1.3", result.stdout)
        self.assertIn("ciphersuite=TLS1-3-CHACHA20-POLY1305-SHA256", result.stdout)
        self.assertIn("response=ok", result.stdout)

    def test_rsa_certificate_and_pss_handshake(self):
        result = subprocess.run([str(self.executable), "localhost", str(self.rsa_port),
                                 str(self.rsa_ca)], text=True, capture_output=True,
                                timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("version=TLSv1.3", result.stdout)
        self.assertIn("ciphersuite=TLS1-3-CHACHA20-POLY1305-SHA256", result.stdout)
        self.assertIn("response=ok", result.stdout)

    def test_profile_is_tls13_client_only(self):
        compiler = os.environ.get("CC", "cc")
        flags = [compiler, "-dM", "-E", "-x", "c", "-", tls.CONFIG_FLAG]
        flags.extend(f"-I{path}" for path in tls.INCLUDES)
        result = subprocess.run(flags, input="#include \"mbedtls/build_info.h\"\n",
                                text=True, capture_output=True, check=True)
        macros = {line.split()[1] for line in result.stdout.splitlines()
                  if line.startswith("#define ") and len(line.split()) > 1}
        for macro in ("MBEDTLS_SSL_PROTO_TLS1_3", "MBEDTLS_SSL_CLI_C",
                      "MBEDTLS_NET_C", "MBEDTLS_PEM_PARSE_C", "MBEDTLS_BASE64_C",
                      "MBEDTLS_PSA_CRYPTO_C", "PSA_WANT_ALG_CHACHA20_POLY1305",
                      "PSA_WANT_ECC_MONTGOMERY_255", "PSA_WANT_ECC_SECP_R1_256",
                      "PSA_WANT_ECC_SECP_R1_384", "PSA_WANT_ALG_RSA_PKCS1V15_SIGN",
                      "PSA_WANT_ALG_RSA_PSS", "PSA_WANT_ALG_ECDH",
                      "PSA_WANT_ALG_ECDSA", "MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK",
                      "MBEDTLS_MD_CAN_SHA1",
                      "MBEDTLS_ENTROPY_HARDWARE_ALT", "MBEDTLS_NO_PLATFORM_ENTROPY",
                      "MBEDTLS_AES_C",
                      "MBEDTLS_AES_ROM_TABLES", "MBEDTLS_CIPHER_MODE_CTR",
                      "MBEDTLS_MD_C", "MBEDTLS_HKDF_C", "MBEDTLS_BIGNUM_C",
                      "MBEDTLS_RSA_C", "MBEDTLS_PKCS1_V15", "MBEDTLS_PKCS1_V21",
                      "MBEDTLS_ECDH_C", "MBEDTLS_ECDSA_C"):
            self.assertIn(macro, macros)
        for macro in ("MBEDTLS_SSL_PROTO_TLS1_2", "MBEDTLS_SSL_PROTO_DTLS",
                      "MBEDTLS_SSL_SRV_C", "MBEDTLS_DEBUG_C", "MBEDTLS_ERROR_C",
                      "MBEDTLS_FS_IO", "MBEDTLS_KEY_EXCHANGE_PSK_ENABLED",
                      "MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK_ENABLED",
                      "MBEDTLS_PSA_CRYPTO_CONFIG", "MBEDTLS_PLATFORM_ENTROPY",
                      "MBEDTLS_SHA1_C"):
            self.assertNotIn(macro, macros)

    def make_bundle_roots(self):
        for name, arguments in (
                ("sha1", ["-newkey", "rsa:2048", "-sha1"]),
                ("p521", ["-newkey", "ec", "-pkeyopt",
                          "ec_paramgen_curve:P-521", "-pkeyopt",
                          "ec_param_enc:named_curve", "-sha256"])):
            certificate = BUILD / f"{name}_root.pem"
            subprocess.run([self.openssl, "req", "-x509", *arguments,
                            "-nodes", "-keyout", str(BUILD / f"{name}_root.key"),
                            "-out", str(certificate), "-days", "1",
                            "-subj", f"/CN=FM {name} root"],
                           check=True, capture_output=True)
        return (BUILD / "sha1_root.pem", BUILD / "p521_root.pem")

    def run_roots(self, bundle, child):
        return subprocess.run([str(self.roots_executable), str(bundle),
                               str(child)], text=True, capture_output=True,
                              timeout=60)

    def test_root_bundle_loads_supported_roots_and_resolves_its_issuer(self):
        sha1_root, p521_root = self.make_bundle_roots()
        bundle = BUILD / "mixed_bundle.pem"
        bundle.write_bytes(self.ca.read_bytes() + b"\n" +
                           sha1_root.read_bytes() + b"\n" +
                           p521_root.read_bytes())
        result = self.run_roots(bundle, self.server_certificate)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        # The SHA-1 root parses through its signature OID; the P-521 root
        # needs the curve, which this configuration does not compile.
        self.assertIn("open=0 certificates=3 anchors=2 skipped=1", result.stdout)
        self.assertIn("callback=0 candidates=1", result.stdout)

    def test_root_bundle_without_the_issuer_returns_no_candidates(self):
        sha1_root, p521_root = self.make_bundle_roots()
        bundle = BUILD / "other_bundle.pem"
        bundle.write_bytes(sha1_root.read_bytes() + b"\n" +
                           p521_root.read_bytes())
        result = self.run_roots(bundle, self.server_certificate)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("open=0 certificates=2 anchors=1 skipped=1", result.stdout)
        self.assertIn("callback=0 candidates=0", result.stdout)

    def test_root_bundle_without_a_usable_root_is_refused(self):
        _, p521_root = self.make_bundle_roots()
        bundle = BUILD / "p521_bundle.pem"
        bundle.write_bytes(p521_root.read_bytes())
        result = self.run_roots(bundle, self.server_certificate)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("open=-1 certificates=1 anchors=0 skipped=1", result.stdout)


if __name__ == "__main__":
    unittest.main()
