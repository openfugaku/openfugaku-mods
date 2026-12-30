"""The local HTTPS release server and its generated test root."""

from http.client import HTTPSConnection, IncompleteRead, RemoteDisconnected
import json
from pathlib import Path
import shutil
import ssl
import unittest

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "out/tests/server"

from tools import ota_server  # noqa: E402


class ReleaseServerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if shutil.which("openssl") is None:
            raise unittest.SkipTest("openssl is unavailable")
        cls.root, cls.chain, cls.key = ota_server.make_chain(OUT / "chain")
        cls.release = OUT / "release"
        cls.release.mkdir(parents=True, exist_ok=True)
        cls.payload = bytes((index * 7) % 251 for index in range(5000))
        name = "TEST0001.ABC"
        (cls.release / name).write_bytes(cls.payload)
        (cls.release / "latest.json").write_text(json.dumps({
            "firmware": "X70-110",
            "version": "1.2.3",
            "fs": {"/firmware.bin": name},
        }))
        cls.store_path = f"/ota/store/{name}"
        cls.server = ota_server.ReleaseServer(cls.release, cls.root,
                                              cls.chain, cls.key)
        cls.context = ssl.create_default_context(cafile=str(cls.root))

    @classmethod
    def tearDownClass(cls):
        if getattr(cls, "server", None) is not None:
            cls.server.close()

    def request(self, path, range_header=None):
        connection = HTTPSConnection("127.0.0.1", self.server.port,
                                     context=self.context, timeout=5)
        headers = {}
        if range_header is not None:
            headers["Range"] = range_header
        connection.request("GET", path, headers=headers)
        response = connection.getresponse()
        body = response.read()
        status = response.status
        content_range = response.getheader("Content-Range")
        connection.close()
        return status, body, content_range

    def test_serves_the_release_layout(self):
        status, body, _ = self.request("/ota/X70-110/latest.json")
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["version"], "1.2.3")
        status, body, content_range = self.request(self.store_path)
        self.assertEqual(status, 200)
        self.assertEqual(body, self.payload)
        self.assertIsNone(content_range)
        status, body, _ = self.request("/ota/X70-110/missing.json")
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")

    def test_range_request_returns_the_remaining_bytes(self):
        status, body, content_range = self.request(
            self.store_path, f"bytes=1024-{len(self.payload) - 1}")
        self.assertEqual(status, 206)
        self.assertEqual(body, self.payload[1024:])
        self.assertEqual(content_range,
                         f"bytes 1024-{len(self.payload) - 1}/{len(self.payload)}")
        status, body, content_range = self.request(self.store_path, "bytes=4990-")
        self.assertEqual(status, 206)
        self.assertEqual(body, self.payload[4990:])
        status, body, _ = self.request(self.store_path, "bytes=6000-")
        self.assertEqual(status, 416)
        self.assertEqual(body, b"")

    def test_cut_download_returns_a_short_body(self):
        self.server.cut_download(self.store_path, 1500)
        self.addCleanup(self.server.clear_cut)
        connection = HTTPSConnection("127.0.0.1", self.server.port,
                                     context=self.context, timeout=5)
        partial = b""
        try:
            connection.request("GET", self.store_path)
            response = connection.getresponse()
            self.assertEqual(response.status, 200)
            self.assertEqual(int(response.getheader("Content-Length")),
                             len(self.payload))
            try:
                partial = response.read()
            except IncompleteRead as error:
                partial = error.partial
        except (RemoteDisconnected, ConnectionResetError):
            pass
        finally:
            connection.close()
        self.assertTrue(self.server.cut_done)
        self.assertLess(len(partial), len(self.payload))
        self.assertEqual(partial, self.payload[:len(partial)])

    def test_bundle_combines_the_release_roots_and_the_test_root(self):
        base, _, _ = ota_server.make_chain(OUT / "other")
        bundle = ota_server.bundle_with_test_root(base, self.root,
                                                  OUT / "bundle.pem")
        contents = bundle.read_bytes()
        self.assertTrue(contents.startswith(base.read_bytes()))
        self.assertIn(self.root.read_bytes(), contents)
        context = ssl.create_default_context(cafile=str(bundle))
        self.assertTrue(context.get_ca_certs())


if __name__ == "__main__":
    unittest.main()
