"""HTTPS client checks against a local TLS 1.3 server."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import re
import ssl
import subprocess
import threading
import unittest

from decomp.mods.lib.corehttp.tests import host_objects as http
from decomp.mods.lib.mbedtls.tests import host_objects as tls
from decomp.mods.lib.mbedtls.tests.certificates import openssl_command
from tools.ctest.ninja import HostBuilder, HostLink, HostObject


COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[3]
BUILD = COMPONENT / "out" / "tests" / "host"
FULL = bytes(ord("0123456789abcdef"[index % 16]) for index in range(1024))
CHUNKED = bytes(ord("A") + index % 26 for index in range(701))
LARGE = bytes(ord("a") + index % 26 for index in range(40000))
RANGE_OFFSET = 137


def build_client():
    client = HostObject(COMPONENT / "tests/client.c", http.FLAGS, (*http.HEADERS, *http.DEPENDENCIES),
                        optional_warnings=False)
    objects = (*http.library(), *tls.library(), tls.ROOTS, client, tls.HOST_PLATFORM)
    return HostBuilder(ROOT).build_check(HostLink("corehttp-client", objects))


def make_chain():
    root_key = BUILD / "root.key"
    root = BUILD / "root.pem"
    untrusted_key = BUILD / "untrusted.key"
    untrusted = BUILD / "untrusted.pem"
    intermediate_key = BUILD / "intermediate.key"
    intermediate_request = BUILD / "intermediate.csr"
    intermediate = BUILD / "intermediate.pem"
    server_key = BUILD / "server.key"
    server_request = BUILD / "server.csr"
    server = BUILD / "server.pem"
    server_chain = BUILD / "server-chain.pem"
    intermediate_extensions = BUILD / "intermediate.ext"
    server_extensions = BUILD / "server.ext"

    for certificate, key, common_name, extension in (
            (root, root_key, "FM HTTP Test Root", "critical,CA:TRUE"),
            (untrusted, untrusted_key, "FM HTTP Untrusted Root", "critical,CA:TRUE")):
        openssl_command("req", "-x509", "-newkey", "ec",
                        "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes",
                        "-keyout", str(key), "-out", str(certificate), "-days", "2",
                        "-subj", f"/CN={common_name}",
                        "-addext", f"basicConstraints={extension}",
                        "-addext", "keyUsage=critical,keyCertSign,cRLSign")
    intermediate_extensions.write_text(
        "basicConstraints=critical,CA:TRUE,pathlen:0\n"
        "keyUsage=critical,keyCertSign,cRLSign\n")
    server_extensions.write_text(
        "basicConstraints=critical,CA:FALSE\n"
        "keyUsage=critical,digitalSignature\n"
        "extendedKeyUsage=serverAuth\n"
        "subjectAltName=DNS:localhost,IP:127.0.0.1\n")
    openssl_command("req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
                    "-nodes", "-keyout", str(intermediate_key),
                    "-out", str(intermediate_request), "-subj", "/CN=FM HTTP Test Intermediate")
    openssl_command("x509", "-req", "-in", str(intermediate_request),
                    "-CA", str(root), "-CAkey", str(root_key), "-CAcreateserial",
                    "-out", str(intermediate), "-days", "2",
                    "-extfile", str(intermediate_extensions))
    openssl_command("req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
                    "-nodes", "-keyout", str(server_key),
                    "-out", str(server_request), "-subj", "/CN=localhost")
    openssl_command("x509", "-req", "-in", str(server_request),
                    "-CA", str(intermediate), "-CAkey", str(intermediate_key),
                    "-CAcreateserial", "-out", str(server), "-days", "2",
                    "-extfile", str(server_extensions))
    server_chain.write_bytes(server.read_bytes() + intermediate.read_bytes())
    return root, server_chain, server_key, untrusted


def make_root(name, curve="P-256"):
    key = BUILD / f"{name}.key"
    certificate = BUILD / f"{name}.pem"
    openssl_command("req", "-x509", "-newkey", "ec",
                    "-pkeyopt", f"ec_paramgen_curve:{curve}", "-nodes",
                    "-keyout", str(key), "-out", str(certificate), "-days", "2",
                    "-subj", f"/CN=FM Bundle Root {name}",
                    "-addext", "basicConstraints=critical,CA:TRUE",
                    "-addext", "keyUsage=critical,keyCertSign,cRLSign")
    return certificate


class HTTPSFixture(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, handler):
        super().__init__(address, handler)
        self.connection_count = 0
        self.count_lock = threading.Lock()
        self.last_post = None

    def note_connection(self):
        with self.count_lock:
            self.connection_count += 1

    def connections(self):
        with self.count_lock:
            return self.connection_count

    def get_request(self):
        connection, address = super().get_request()
        return self.ssl_context.wrap_socket(connection, server_side=True), address


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        super().setup()
        self.server.note_connection()

    def log_message(self, format, *arguments):
        pass

    def start_body(self, status, content_length=None):
        self.send_response(status)
        self.send_header("Connection", "keep-alive")
        if content_length is None:
            self.send_header("Transfer-Encoding", "chunked")
        else:
            self.send_header("Content-Length", str(content_length))
        self.end_headers()

    def do_GET(self):
        if self.headers.get("Range"):
            body = LARGE if self.path == "/large" else FULL
            header = self.headers.get("Range", "")
            match = re.fullmatch(r"bytes=(\d+)-(\d+)?", header)
            if match is None:
                self.start_body(416, 0)
                return
            start = int(match.group(1))
            requested_end = int(match.group(2)) if match.group(2) else len(body) - 1
            if start >= len(body):
                self.start_body(416, 0)
                return
            end = min(requested_end, len(body) - 1)
            if end < start:
                self.start_body(416, 0)
                return
            piece = body[start:end + 1]
            self.send_response(206)
            self.send_header("Connection", "keep-alive")
            self.send_header("Content-Length", str(len(piece)))
            self.send_header("Content-Range", f"bytes {start}-{end}/{len(body)}")
            self.end_headers()
            self.wfile.write(piece)
        elif self.path == "/full":
            self.start_body(200, len(FULL))
            self.wfile.write(FULL)
        elif self.path == "/large":
            self.start_body(200, len(LARGE))
            self.wfile.write(LARGE)
        elif self.path == "/chunked":
            self.start_body(200)
            for start, end in ((0, 113), (113, 397), (397, len(CHUNKED))):
                piece = CHUNKED[start:end]
                self.wfile.write(f"{len(piece):x}\r\n".encode("ascii"))
                self.wfile.write(piece + b"\r\n")
                self.wfile.flush()
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.start_body(404, 0)
        self.wfile.flush()

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length)
        self.server.last_post = {
            "path": self.path,
            "content_type": self.headers.get("Content-Type"),
            "body": body,
        }
        self.start_body(200, len(body))
        self.wfile.write(body)
        self.wfile.flush()


class HTTPSClientTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        BUILD.mkdir(parents=True, exist_ok=True)
        cls.root, server_chain, server_key, cls.untrusted = make_chain()
        unrelated = [make_root(f"bundle_{index}") for index in range(8)]
        cls.bundle = BUILD / "roots.pem"
        cls.bundle.write_bytes(b"".join(path.read_bytes()
                                        for path in unrelated) +
                               cls.root.read_bytes())
        cls.p521_root = make_root("p521_root", "P-521")
        cls.executable = build_client()
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = ssl.TLSVersion.TLSv1_3
        context.maximum_version = ssl.TLSVersion.TLSv1_3
        context.load_cert_chain(server_chain, server_key)
        cls.server = HTTPSFixture(("127.0.0.1", 0), Handler)
        cls.server.ssl_context = context
        cls.port = cls.server.server_address[1]
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        if getattr(cls, "server", None) is not None:
            cls.server.shutdown()
            cls.server.server_close()
            cls.thread.join(timeout=5)

    def url(self, path):
        return f"https://localhost:{self.port}{path}"

    def run_client(self, mode, *paths, root=None):
        arguments = [str(self.executable), mode, "localhost", str(self.port),
                     str(root or self.root)]
        arguments.extend(self.url(path) for path in paths)
        return subprocess.run(arguments, text=True, capture_output=True, timeout=30)

    def test_full_body(self):
        result = self.run_client("full", "/full")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("status=200", result.stdout)
        self.assertIn("body=1024", result.stdout)

    def test_chunked_body(self):
        result = self.run_client("chunk", "/chunked")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("status=200", result.stdout)
        self.assertIn("body=701", result.stdout)

    def test_ranged_resume(self):
        result = self.run_client("range", "/range")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("status=206", result.stdout)
        self.assertIn(f"body={len(FULL) - RANGE_OFFSET}", result.stdout)

    def test_two_requests_reuse_one_connection(self):
        before = self.server.connections()
        result = self.run_client("reuse", "/full", "/chunked")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("connections=1", result.stdout)
        self.assertEqual(self.server.connections() - before, 1)

    def test_large_body_streams_through_bounded_ranges(self):
        result = self.run_client("large", "/large")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("status=206", result.stdout)
        self.assertIn("body=40000", result.stdout)

    def test_post_sends_the_body_and_content_type(self):
        result = self.run_client("post", "/echo")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("status=200", result.stdout)
        request = self.server.last_post
        self.assertEqual(request["path"], "/echo")
        self.assertEqual(request["content_type"], "application/octet-stream")
        self.assertEqual(request["body"], FULL)

    def test_untrusted_certificate_is_refused(self):
        result = self.run_client("bad", "/full", root=self.untrusted)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("refused=TLS handshake failed", result.stdout)

    def test_bundle_of_roots_resolves_the_issuer(self):
        result = self.run_client("full", "/full", root=self.bundle)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("status=200", result.stdout)
        self.assertIn("body=1024", result.stdout)

    def test_bundle_without_a_usable_root_is_refused(self):
        result = self.run_client("full", "/full", root=self.p521_root)
        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertIn("no usable trust anchors", result.stderr)


if __name__ == "__main__":
    unittest.main()
