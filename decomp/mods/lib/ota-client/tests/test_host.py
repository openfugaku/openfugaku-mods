"""The OTA update engine against a local HTTPS release server."""

import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import re
import shutil
import ssl
import subprocess
import tempfile
import threading
import unittest

from decomp.mods.lib.corehttp.tests import host_objects as http
from decomp.mods.lib.mbedtls.tests import host_objects as tls
from decomp.mods.lib.mbedtls.tests.certificates import openssl_command
from decomp.tools.mod_ninja import AssetBundleRequest, request_settings_codecs
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

COMPONENT = Path(__file__).resolve().parents[1]
LIBS = COMPONENT.parent
DOCUMENTS = LIBS / "sd-boot-v2-documents"
ROOT = COMPONENT.parents[3]
FUJIMOD = ROOT / "fujimod"
BUILD = COMPONENT / "out/tests/host"
FIRMWARE = "X70-110"
# The SD boot v2 document parsers include the settings action and binding codecs.
# The OTA mod's own selection supplies them in seconds, where the whole catalog's
# shared bundle took most of the per-test limit on a cold runner.
SETTINGS_CODECS = AssetBundleRequest(("ota-update",))


def build_client():
    settings_output = request_settings_codecs(SETTINGS_CODECS)
    includes = (
        COMPONENT / "include",
        LIBS / "sd-boot-v2-store/include",
        LIBS / "boot-message/include",
        DOCUMENTS / "include",
        DOCUMENTS / "generated",
        settings_output, LIBS / "settings/include", LIBS / "json/include",
        *http.HEADERS, LIBS / "nuttx-net/include", *http.DEPENDENCIES,
    )
    sources = (
        COMPONENT / "ota_client.c",
        COMPONENT / "resolve.c",
        LIBS / "sd-boot-v2-store/ota_store.c",
        LIBS / "boot-message/boot_message.c",
        *sorted((DOCUMENTS / "generated").glob("*.generated.c")),
        LIBS / "settings/json.c", LIBS / "json/json.c",
        settings_output / "actions.c",
        settings_output / "bindings.c",
    )
    client = tuple(HostObject(source, http.FLAGS, includes, optional_warnings=False) for source in sources)
    host = HostObject(COMPONENT / "tests/host.c", http.FLAGS, includes, optional_warnings=False)
    objects = (*client, *http.library(), *tls.library(), tls.ROOTS, host, tls.HOST_PLATFORM)
    return HostBuilder(ROOT).build_check(HostLink("ota-client-host", objects))


def make_chain():
    root_key = BUILD / "root.key"
    root = BUILD / "root.pem"
    intermediate_key = BUILD / "intermediate.key"
    intermediate_request = BUILD / "intermediate.csr"
    intermediate = BUILD / "intermediate.pem"
    server_key = BUILD / "server.key"
    server_request = BUILD / "server.csr"
    server = BUILD / "server.pem"
    server_chain = BUILD / "server-chain.pem"
    intermediate_extensions = BUILD / "intermediate.ext"
    server_extensions = BUILD / "server.ext"
    openssl_command("req", "-x509", "-newkey", "ec",
                    "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes",
                    "-pkeyopt", "ec_param_enc:named_curve",
                    "-keyout", str(root_key), "-out", str(root), "-days", "2",
                    "-subj", "/CN=FM OTA Test Root",
                    "-addext", "basicConstraints=critical,CA:TRUE",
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
                    "-pkeyopt", "ec_param_enc:named_curve", "-nodes", "-keyout", str(intermediate_key),
                    "-out", str(intermediate_request),
                    "-subj", "/CN=FM OTA Test Intermediate")
    openssl_command("x509", "-req", "-sha256", "-in", str(intermediate_request),
                    "-CA", str(root), "-CAkey", str(root_key),
                    "-CAcreateserial", "-out", str(intermediate), "-days", "2",
                    "-extfile", str(intermediate_extensions))
    openssl_command("req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
                    "-pkeyopt", "ec_param_enc:named_curve", "-nodes", "-keyout", str(server_key),
                    "-out", str(server_request), "-subj", "/CN=localhost")
    openssl_command("x509", "-req", "-sha256", "-in", str(server_request),
                    "-CA", str(intermediate), "-CAkey", str(intermediate_key),
                    "-CAcreateserial", "-out", str(server), "-days", "2",
                    "-extfile", str(server_extensions))
    server_chain.write_bytes(server.read_bytes() + intermediate.read_bytes())
    return root, server_chain, server_key


def release_binary():
    cargo = shutil.which("cargo")
    if cargo is None:
        raise unittest.SkipTest("cargo is unavailable")
    # Fujimod's own target directory, which tools/test_changed.py builds this into before the tests.
    subprocess.run(
        [cargo, "build", "--quiet", "--manifest-path", str(FUJIMOD / "Cargo.toml"),
         "-p", "fujimod-release-manifest"],
        cwd=ROOT, check=True,
    )
    return FUJIMOD / "target/debug/fujimod-release-manifest"


def store_name(content):
    digest = hashlib.sha256(content).hexdigest()
    return digest[:8].upper() + "." + digest[8:11].upper()


def partial_name(content):
    name = store_name(content)
    return name[:11] + "~"


def sha256_hex(content):
    return hashlib.sha256(content).hexdigest()


class OtaServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, handler):
        super().__init__(address, handler)
        self.release_dir = None
        self.requests = []
        self.break_name = None
        self.break_after = 0
        self.served = {}
        self.corrupt = set()
        self.lock = threading.Lock()

    def record(self, path, range_header):
        with self.lock:
            self.requests.append((path, range_header))

    def reset(self):
        with self.lock:
            self.requests = []
            self.served = {}
        self.break_name = None
        self.break_after = 0
        self.corrupt = set()

    def get_request(self):
        connection, address = super().get_request()
        return self.ssl_context.wrap_socket(connection, server_side=True), address


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, format, *arguments):
        pass

    def send_body(self, status, body, content_range=None):
        self.send_response(status)
        self.send_header("Connection", "keep-alive")
        self.send_header("Content-Length", str(len(body)))
        if content_range is not None:
            self.send_header("Content-Range", content_range)
        self.end_headers()
        try:
            self.wfile.write(body)
            self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError):
            self.close_connection = True

    def do_GET(self):
        server = self.server
        range_header = self.headers.get("Range")
        server.record(self.path, range_header)
        latest_path = f"/ota/{FIRMWARE}/latest.json"
        if self.path == latest_path:
            body = (server.release_dir / "latest.json").read_bytes()
            self.send_body(200, body)
            return
        prefix = "/ota/store/"
        if not self.path.startswith(prefix):
            self.send_body(404, b"")
            return
        name = self.path[len(prefix):]
        source = server.release_dir / name
        if not source.is_file():
            self.send_body(404, b"")
            return
        body = source.read_bytes()
        if name in server.corrupt and body:
            body = bytes([body[0] ^ 0x80]) + body[1:]
        if range_header:
            if name == server.break_name:
                with server.lock:
                    count = server.served.get(name, 0)
                    if count >= server.break_after:
                        self.close_connection = True
                        return
                    server.served[name] = count + 1
            match = re.fullmatch(r"bytes=(\d+)-(\d+)", range_header)
            if match is None:
                self.send_body(416, b"")
                return
            start, end = int(match.group(1)), int(match.group(2))
            if start >= len(body) or end < start:
                self.send_body(416, b"")
                return
            end = min(end, len(body) - 1)
            piece = body[start:end + 1]
            self.send_body(206, piece, f"bytes {start}-{end}/{len(body)}")
            return
        self.send_body(200, body)


class OtaClientTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        BUILD.mkdir(parents=True, exist_ok=True)
        cls.root, server_chain, server_key = make_chain()
        cls.binary = release_binary()
        cls.executable = build_client()
        cls.releases = {}
        cls.release_files = {}
        cls.make_release("first", "1.2.0", {
            "/boot/fujimod.bin": b"stage-three" * 8,
            "/etc/ssl/cert.pem": b"certificate bundle\n",
            "/firmware.patch": bytes(index % 251 for index in range(40000)),
        })
        cls.make_release("reuse", "1.2.1", {
            "/firmware.patch": cls.release_files["first"]["/firmware.patch"],
        })
        cls.make_release("large", "1.2.2", {
            "/firmware.patch": bytes(index % 251 for index in range(100000)),
        })
        cls.make_release("resume", "1.3.0", {
            "/firmware.patch": bytes((index * 7) % 251 for index in range(40000)),
        })
        cls.make_release("corrupt", "1.4.0", {
            "/firmware.patch": b"corrupt me\n",
        })
        cls.make_release("cancel", "1.5.0", {
            "/firmware.patch": bytes((index * 11) % 251 for index in range(40000)),
        })
        cls.make_release("rollback", "1.1.0", {
            "/boot/fujimod.bin": b"older stage three\n",
            "/firmware.patch": b"older patch\n",
        })
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = ssl.TLSVersion.TLSv1_3
        context.maximum_version = ssl.TLSVersion.TLSv1_3
        context.load_cert_chain(server_chain, server_key)
        cls.server = OtaServer(("127.0.0.1", 0), Handler)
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

    @classmethod
    def make_release(cls, name, version, files):
        output = BUILD / "releases" / name
        if output.exists():
            shutil.rmtree(output)
        sources = BUILD / "sources" / name
        if sources.exists():
            shutil.rmtree(sources)
        sources.mkdir(parents=True)
        arguments = [str(cls.binary), "--firmware", FIRMWARE,
                     "--version", version, "--date", "2026-11-10",
                     "--commit", "abcdef0123456789", "--output", str(output)]
        for index, (path, content) in enumerate(files.items()):
            source = sources / f"file-{index}"
            source.write_bytes(content)
            arguments.append(f"{path}={source}")
        subprocess.run(arguments, check=True, capture_output=True, text=True)
        cls.releases[name] = output
        cls.release_files[name] = files

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="ota-client-")
        self.card = Path(self.temp.name)
        self.server.reset()

    def tearDown(self):
        self.temp.cleanup()

    def use(self, name):
        self.server.release_dir = self.releases[name]
        self.server.reset()

    def run_client(self, cancel_after=None, mode="download"):
        arguments = [str(self.executable), "localhost", str(self.port),
                     str(self.root), str(self.card), FIRMWARE, mode]
        if cancel_after is not None:
            arguments.append(str(cancel_after))
        result = subprocess.run(arguments, text=True, capture_output=True,
                                timeout=120)
        self.assertIn("status=", result.stdout, result.stdout + result.stderr)
        values = {}
        for line in result.stdout.splitlines():
            key, _, value = line.partition("=")
            values[key] = value
        return result, values

    def active_manifest(self):
        directory = self.card / "FUJIMOD/SYSTEM" / FIRMWARE
        manifests = []
        for slot in ("A", "B"):
            path = directory / f"{slot}.JSN"
            if path.is_file():
                manifests.append((slot, json.loads(path.read_text())))
        self.assertTrue(manifests)
        return max(manifests, key=lambda item: item[1]["gen"])

    def store_path(self, content):
        return self.card / "FUJIMOD/SYSTEM/STORE" / store_name(content)

    def test_first_install(self):
        self.use("first")
        result, values = self.run_client()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(values["name"], "updated")
        self.assertEqual(values["gen"], "0")
        self.assertEqual(values["slot"], "0")
        self.assertEqual(values["version"], "1.2.0")
        self.assertEqual(values["downloaded"], "3")
        self.assertGreaterEqual(int(values["resolve_calls"]), 1)
        slot, manifest = self.active_manifest()
        self.assertEqual(slot, "A")
        release = json.loads((self.releases["first"] / "latest.json").read_text())
        self.assertEqual(manifest["date"], release["date"])
        self.assertEqual(manifest["commit"], release["commit"])
        self.assertEqual(manifest["version"], "1.2.0")
        for path, content in self.release_files["first"].items():
            self.assertEqual(manifest["fs"][path], sha256_hex(content))
            self.assertEqual(self.store_path(content).read_bytes(), content)
        self.assertIn((f"/ota/{FIRMWARE}/latest.json", None), self.server.requests)

    def test_check_first_install_is_read_only_and_reports_missing(self):
        self.use("first")
        result, values = self.run_client(mode="check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "4")
        self.assertEqual(values["version"], "1.2.0")
        self.assertEqual(values["file_count"], "3")
        self.assertEqual(values["missing_files"], "3")
        expected_bytes = sum(len(content)
                             for content in self.release_files["first"].values())
        self.assertEqual(int(values["missing_bytes"]), expected_bytes)
        self.assertEqual(values["phases"], "check,done")
        for index in range(3):
            self.assertEqual(values[f"file_{index}_present"], "0")
            self.assertEqual(values[f"file_{index}_done"], "0")
            self.assertGreater(int(values[f"file_{index}_size"]), 0)
        self.assertFalse((self.card / "FUJIMOD/SYSTEM/STORE").exists())
        self.assertFalse((self.card / "FUJIMOD/SYSTEM" / FIRMWARE / "A.JSN").exists())
        self.assertEqual(self.server.requests,
                         [(f"/ota/{FIRMWARE}/latest.json", None)])

    def test_prepare_download_hashes_reused_files_once_before_commit(self):
        self.use("first")
        first, _ = self.run_client()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        self.use("reuse")
        result, values = self.run_client(mode="prepare-download")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(values["preparation_hashes"], "0")
        self.assertEqual(values["hashes"], "1")
        self.assertEqual(values["reused"], "1")
        self.assertEqual(self.active_manifest()[1]["version"], "1.2.1")

    def test_prepare_download_rejects_corrupt_reused_file_before_commit(self):
        self.use("first")
        first, _ = self.run_client()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        patch = self.release_files["first"]["/firmware.patch"]
        self.store_path(patch).write_bytes(bytes([patch[0] ^ 1]) + patch[1:])
        self.use("reuse")
        result, values = self.run_client(mode="prepare-download")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(values["preparation_hashes"], "0")
        self.assertEqual(values["hashes"], "1")
        self.assertEqual(self.active_manifest()[1]["version"], "1.2.0")

    def test_preserve_download_keeps_previous_payload_without_listing_roots(self):
        self.use("first")
        first, _ = self.run_client()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        previous = self.release_files["first"]["/firmware.patch"]
        self.use("resume")
        result, values = self.run_client(mode="preserve-download")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(values["removed"], "0")
        self.assertNotIn("sweep", values["phases"].split(","))
        self.assertEqual(self.store_path(previous).read_bytes(), previous)
        self.assertEqual(self.active_manifest()[1]["version"], "1.3.0")

    def test_large_download_buffer_requests_32_kib_ranges(self):
        self.use("large")
        contents = self.release_files["large"]["/firmware.patch"]
        result, values = self.run_client(mode="prepare-download")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(self.store_path(contents).read_bytes(), contents)
        resource = f"/ota/store/{store_name(contents)}"
        self.assertEqual([header for path, header in self.server.requests
                          if path == resource and header], [
            "bytes=0-32767", "bytes=32768-65535", "bytes=65536-98303",
            "bytes=98304-131071",
        ])

    def test_noop_when_versions_match(self):
        self.use("first")
        first, _ = self.run_client()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        manifest_path = self.card / "FUJIMOD/SYSTEM" / FIRMWARE / "A.JSN"
        before = manifest_path.read_bytes()
        self.server.requests = []
        result, values = self.run_client()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "2")
        self.assertEqual(values["name"], "up to date")
        self.assertEqual(values["downloaded"], "0")
        self.assertEqual(manifest_path.read_bytes(), before)
        self.assertEqual(self.server.requests,
                         [(f"/ota/{FIRMWARE}/latest.json", None)])
        # The same release after two failed starts is not what runs: it is offered again.
        slot = {"gen": json.loads(before)["gen"], "attempts": 2, "confirmed": False}
        empty = {"gen": -1, "attempts": 0, "confirmed": False}
        manifest_path.with_name("STATE.JSN").write_text(json.dumps(
            {"a": slot, "b": empty, "stage2": {"attempts": 0, "confirmed": False}}))
        result, values = self.run_client(mode="check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "4")

    def test_check_partial_resume_reports_remaining_bytes_without_writing(self):
        self.use("resume")
        content = self.release_files["resume"]["/firmware.patch"]
        self.server.break_name = store_name(content)
        self.server.break_after = 1
        first, _ = self.run_client()
        self.assertNotEqual(first.returncode, 0, first.stdout + first.stderr)
        partial = self.card / "FUJIMOD/SYSTEM/STORE" / partial_name(content)
        before = partial.read_bytes()
        self.server.break_name = None
        self.server.requests = []
        result, values = self.run_client(mode="check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "4")
        self.assertEqual(values["file_count"], "1")
        self.assertEqual(values["missing_files"], "1")
        self.assertEqual(int(values["missing_bytes"]), len(content) - len(before))
        self.assertEqual(values["file_0_present"], "0")
        self.assertEqual(values["file_0_done"], str(len(before)))
        self.assertEqual(partial.read_bytes(), before)
        self.assertEqual(self.server.requests,
                         [(f"/ota/{FIRMWARE}/latest.json", None)])

    def test_check_up_to_date_reports_no_missing_files(self):
        self.use("first")
        installed, _ = self.run_client()
        self.assertEqual(installed.returncode, 0, installed.stdout + installed.stderr)
        self.server.requests = []
        result, values = self.run_client(mode="check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "2")
        self.assertEqual(values["version"], "1.2.0")
        self.assertEqual(values["file_count"], "3")
        self.assertEqual(values["missing_files"], "0")
        self.assertEqual(values["missing_bytes"], "0")
        for index in range(3):
            self.assertEqual(values[f"file_{index}_present"], "1")
            self.assertEqual(values[f"file_{index}_done"],
                             values[f"file_{index}_size"])
        self.assertEqual(self.server.requests,
                         [(f"/ota/{FIRMWARE}/latest.json", None)])

    def test_interrupted_download_resumes(self):
        self.use("resume")
        content = self.release_files["resume"]["/firmware.patch"]
        self.server.break_name = store_name(content)
        self.server.break_after = 1
        first, values = self.run_client()
        self.assertNotEqual(first.returncode, 0, first.stdout + first.stderr)
        self.assertLess(int(values["status"]), 0)
        partial = self.card / "FUJIMOD/SYSTEM/STORE" / partial_name(content)
        self.assertTrue(partial.is_file())
        self.assertGreater(partial.stat().st_size, 0)
        self.assertLess(partial.stat().st_size, len(content))
        self.server.break_name = None
        second, values = self.run_client()
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(values["downloaded"], "1")
        self.assertFalse(partial.exists())
        self.assertEqual(self.store_path(content).read_bytes(), content)
        ranges = [item[1] for item in self.server.requests
                  if item[0].endswith(store_name(content)) and item[1]]
        self.assertTrue(any(not value.startswith("bytes=0-") for value in ranges))

    def test_cancellation_keeps_the_partial(self):
        self.use("cancel")
        content = self.release_files["cancel"]["/firmware.patch"]
        first, values = self.run_client(cancel_after=4096)
        self.assertEqual(values["status"], "3")
        self.assertEqual(values["canceled"], "1")
        partial = self.card / "FUJIMOD/SYSTEM/STORE" / partial_name(content)
        self.assertTrue(partial.is_file())
        self.assertGreaterEqual(partial.stat().st_size, 4096)
        self.assertLess(partial.stat().st_size, len(content))
        second, values = self.run_client()
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(self.store_path(content).read_bytes(), content)

    def test_corrupt_store_file_is_rejected(self):
        self.use("first")
        first, _ = self.run_client()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        manifest_path = self.card / "FUJIMOD/SYSTEM" / FIRMWARE / "A.JSN"
        before = manifest_path.read_bytes()
        self.use("corrupt")
        content = self.release_files["corrupt"]["/firmware.patch"]
        self.server.corrupt.add(store_name(content))
        result, values = self.run_client()
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "-8")
        self.assertEqual(values["name"], "hash mismatch")
        self.assertEqual(values["error"], "-3")
        self.assertFalse(self.store_path(content).exists())
        partial = self.card / "FUJIMOD/SYSTEM/STORE" / partial_name(content)
        self.assertFalse(partial.exists())
        self.assertFalse((self.card / "FUJIMOD/SYSTEM" / FIRMWARE / "B.JSN").exists())
        self.assertEqual(manifest_path.read_bytes(), before)
        slot, manifest = self.active_manifest()
        self.assertEqual(slot, "A")
        self.assertEqual(manifest["gen"], 0)
        self.assertEqual(manifest["version"], "1.2.0")

    def test_rollback_installs_an_older_version(self):
        self.use("first")
        first, _ = self.run_client()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        self.use("rollback")
        result, values = self.run_client()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(values["status"], "1")
        self.assertEqual(values["version"], "1.1.0")
        self.assertEqual(values["gen"], "1")
        self.assertEqual(values["slot"], "1")
        slot, manifest = self.active_manifest()
        self.assertEqual(slot, "B")
        self.assertEqual(manifest["version"], "1.1.0")
        for path, content in self.release_files["rollback"].items():
            self.assertEqual(manifest["fs"][path], sha256_hex(content))
            self.assertEqual(self.store_path(content).read_bytes(), content)


if __name__ == "__main__":
    unittest.main()
