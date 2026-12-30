"""A local TLS 1.3 release server and generated release fixtures for OTA.

The server serves the release layout used by `ota-client`:
`/ota/<firmware>/latest.json` and `/ota/store/<store name>`. Range requests
serve a resumed download. A test can cut the transfer at a resource byte
offset to leave the OTA store's partial file for the next run.

`bundle_with_test_root` appends the generated root to a release certificate
bundle and `test_root_bundle` writes the root alone. Host verification and the
camera client both trust whichever bundle they are given, so the server
certificate only has to name the release host.

The same module builds the first-install card, a newer release and the
virtual access point used by the emulator test and walkthroughs.
"""

from __future__ import annotations

from dataclasses import dataclass
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import ssl
import subprocess
import tempfile
import threading


FIRMWARE = "X70-110"
CAMERA_FIRMWARE = "x70-110"
HOSTNAME = "fujimod.com"
HOST_ADDRESS = "203.0.113.10"
NTP_SECONDS = 1_800_000_000
DOWNLOAD_CHUNK = 4096
SSID = "Camera OTA"
PASSPHRASE = "camera ota key"
WALKTHROUGH_PASSPHRASE = "fujimod-test"
STAGE3_ADDRESS = 0x1D020000
STAGE3_ENTRY = "stage3_marker_entry"
ROOT = Path(__file__).resolve().parents[1]
WALKTHROUGH_TOOLS = "ota-tools"


def _openssl(*arguments: str) -> None:
    openssl = shutil.which("openssl")
    if openssl is None:
        raise RuntimeError("openssl is unavailable")
    subprocess.run([openssl, *arguments], check=True, capture_output=True)


def _generate_named_p256_key(path: Path) -> None:
    _openssl(
        "ecparam",
        "-name",
        "prime256v1",
        "-param_enc",
        "named_curve",
        "-genkey",
        "-noout",
        "-out",
        str(path),
    )


def make_chain(directory: Path, hostname: str = HOSTNAME,
               addresses: tuple[str, ...] = ("127.0.0.1",)):
    """Generate a P-256 root and a server certificate naming `hostname`
    and the IPv4 `addresses`.

    Returns `(root, server_chain, server_key)`. The server chain is the leaf
    followed by its root, which is also the trust anchor the client loads.
    """
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    root_key = directory / "root.key"
    root = directory / "root.pem"
    server_key = directory / "server.key"
    server_request = directory / "server.csr"
    server = directory / "server.pem"
    server_chain = directory / "server-chain.pem"
    extensions = directory / "server.ext"

    _generate_named_p256_key(root_key)
    _openssl(
        "req", "-new", "-x509", "-key", str(root_key), "-out", str(root),
        "-days", "3650",
        "-subj", "/CN=FujiMod OTA Test Root",
        "-addext", "basicConstraints=critical,CA:TRUE",
        "-addext", "keyUsage=critical,keyCertSign,cRLSign",
        "-addext", "subjectKeyIdentifier=hash",
    )
    extensions.write_text(
        "basicConstraints=critical,CA:FALSE\n"
        "keyUsage=critical,digitalSignature\n"
        "extendedKeyUsage=serverAuth\n"
        "subjectKeyIdentifier=hash\n"
        "authorityKeyIdentifier=keyid:always\n"
        f"subjectAltName=DNS:{hostname},"
        + ",".join(f"IP:{address}" for address in addresses) + "\n"
    )
    _generate_named_p256_key(server_key)
    _openssl(
        "req", "-new", "-key", str(server_key), "-out", str(server_request),
        "-subj", f"/CN={hostname}",
    )
    # LibreSSL can default to SHA-1 here, which the camera rejects.
    _openssl("x509", "-req", "-sha256", "-in", str(server_request),
             "-CA", str(root), "-CAkey", str(root_key), "-CAcreateserial",
             "-out", str(server), "-days", "3650", "-extfile", str(extensions))
    server_chain.write_bytes(server.read_bytes() + root.read_bytes())
    return root, server_chain, server_key


def bundle_with_test_root(base: Path, root: Path, output: Path) -> Path:
    """Write `base` followed by the generated root and return `output`."""
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(Path(base).read_bytes() + Path(root).read_bytes())
    return output


def test_root_bundle(root: Path, output: Path) -> Path:
    """Write only the generated root, the anchor the client trusts.

    The emulator release does not need the pinned CA bundle: the test server
    chains to this root, so the smallest bundle that verifies it keeps the
    emulated card reads and the TLS trust-store parse small.
    """
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(Path(root).read_bytes())
    return output


class _ReleaseServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, handler):
        super().__init__(address, handler)
        self.release = None
        self.turns = []
        self.firmware = FIRMWARE
        self.requests = []
        self.cut_path = None
        self.cut_after = 0
        self.cut_done = False
        self.lock = threading.Lock()

    def record(self, path, range_header):
        with self.lock:
            self.requests.append((path, range_header))

    def cut_bytes(self, path, start, length):
        """Body bytes to serve when the cut point falls inside this response.

        `cut_after` is a byte offset in the resource, so a response entirely
        before it is served whole and the response that straddles it is cut.
        """
        with self.lock:
            if self.cut_path != path or self.cut_after <= start:
                return None
            if self.cut_after >= start + length:
                return None
            return self.cut_after - start

    def note_cut(self):
        with self.lock:
            self.cut_done = True

    def get_request(self):
        connection, address = super().get_request()
        return self.ssl_context.wrap_socket(connection, server_side=True), address


class _Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, format, *arguments):
        pass

    def _headers(self, status, length, content_range=None):
        self.send_response(status)
        self.send_header("Connection", "keep-alive")
        self.send_header("Content-Length", str(length))
        if content_range is not None:
            self.send_header("Content-Range", content_range)
        self.end_headers()

    def _body(self, status, body, *, path, start=0, content_range=None):
        self._headers(status, len(body), content_range)
        cut = self.server.cut_bytes(path, start, len(body))
        if cut is not None:
            try:
                self.wfile.write(body[:cut])
                self.wfile.flush()
            finally:
                self.server.note_cut()
                self.close_connection = True
                try:
                    self.connection.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
            return
        try:
            self.wfile.write(body)
            self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError):
            self.close_connection = True

    def do_GET(self):
        server = self.server
        range_header = self.headers.get("Range")
        server.record(self.path, range_header)
        latest = f"/ota/{server.firmware}/latest.json"
        if self.path == latest:
            with server.lock:
                if server.turns:
                    server.release = server.turns.pop(0)
            source = server.release / "latest.json"
            if not source.is_file():
                self._body(404, b"", path=self.path)
                return
            self._body(200, source.read_bytes(), path=self.path)
            return
        prefix = "/ota/store/"
        if not self.path.startswith(prefix):
            self._body(404, b"", path=self.path)
            return
        name = self.path[len(prefix):]
        if not name or "/" in name:
            self._body(404, b"", path=self.path)
            return
        source = server.release / name
        if not source.is_file():
            self._body(404, b"", path=self.path)
            return
        body = source.read_bytes()
        if range_header:
            match = re.fullmatch(r"bytes=(\d+)-(\d*)", range_header)
            if match is None:
                self._body(416, b"", path=self.path)
                return
            start = int(match.group(1))
            end = int(match.group(2)) if match.group(2) else len(body) - 1
            if start >= len(body) or end < start:
                self._body(416, b"", path=self.path)
                return
            end = min(end, len(body) - 1)
            self._body(206, body[start:end + 1], path=self.path, start=start,
                       content_range=f"bytes {start}-{end}/{len(body)}")
            return
        self._body(200, body, path=self.path)


class ReleaseServer:
    """An HTTPS release server with an optional persistent cut. It listens on
    loopback unless `address` names another interface and port."""

    def __init__(self, release: Path, root: Path, server_chain: Path,
                 server_key: Path, firmware: str = FIRMWARE,
                 address: tuple[str, int] = ("127.0.0.1", 0)):
        self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.context.minimum_version = ssl.TLSVersion.TLSv1_3
        self.context.maximum_version = ssl.TLSVersion.TLSv1_3
        self.context.load_cert_chain(Path(server_chain), Path(server_key))
        self.server = _ReleaseServer(address, _Handler)
        self.server.ssl_context = self.context
        self.server.release = Path(release)
        self.server.firmware = firmware
        self.thread = threading.Thread(target=self.server.serve_forever,
                                       daemon=True)
        self.thread.start()

    def serve(self, release: Path) -> None:
        """Serve another release directory from now on."""
        with self.server.lock:
            self.server.release = Path(release)

    def serve_in_turn(self, releases) -> None:
        """Serve each release in order, advancing at every latest.json request,
        for updates run by the camera with no host in between; the last one
        stays."""
        with self.server.lock:
            self.server.turns = [Path(release) for release in releases]

    @property
    def port(self) -> int:
        return self.server.server_address[1]

    @property
    def requests(self):
        with self.server.lock:
            return list(self.server.requests)

    def cut_download(self, path: str, after: int) -> None:
        """Cut every response for `path` that reaches byte `after`.

        `after` is an offset in the resource. The cut lasts until `clear_cut`,
        so a client that reconnects and retries the same file keeps failing
        instead of recovering mid-run.
        """
        with self.server.lock:
            self.server.cut_path = path
            self.server.cut_after = after
            self.server.cut_done = False

    def clear_cut(self) -> None:
        """Stop cutting responses."""
        with self.server.lock:
            self.server.cut_path = None
            self.server.cut_after = 0

    @property
    def cut_done(self) -> bool:
        with self.server.lock:
            return self.server.cut_done

    def close(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)

    def __enter__(self):
        return self

    def __exit__(self, *arguments):
        self.close()


class _LocalInput:
    """The response shape the pinned-input downloader expects."""

    def __init__(self, data):
        self._data = data

    def read(self):
        return self._data

    def __enter__(self):
        return self

    def __exit__(self, *arguments):
        return False


def local_input_opener(paths):
    """Serve generated release inputs to the pinned-input downloader."""

    def open_input(request, timeout=0):
        del timeout
        name = request.full_url.rsplit("/", 1)[-1]
        return _LocalInput(Path(paths[name]).read_bytes())

    return open_input


def sha256_file(path):
    with Path(path).open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def card_files(directory):
    """Every file in a card tree, keyed by its FAT path."""
    directory = Path(directory)
    return {
        path.relative_to(directory).as_posix(): path.read_bytes()
        for path in directory.rglob("*")
        if path.is_file()
    }


def build_program(source, address, entry, output):
    """Compile one freestanding stage-3 program for an emulator fixture."""
    from decomp.tools.mod import build

    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    name = Path(source).stem
    obj, elf, binary = output / f"{name}.o", output / f"{name}.elf", output / f"{name}.bin"
    subprocess.run([str(build.CC), "-marm", "-mcpu=cortex-r4",
                    "-mfloat-abi=soft", "-Os", "-c", str(source), "-o", str(obj)],
                   check=True, capture_output=True)
    subprocess.run([str(build.LD), "-Ttext", hex(address), f"--entry={entry}",
                    "-o", str(elf), str(obj)], check=True, capture_output=True)
    subprocess.run([str(build.OBJCOPY), "-O", "binary", str(elf), str(binary)],
                   check=True, capture_output=True)
    return binary


def network_document(ssid=SSID, passphrase=PASSPHRASE):
    """NETWORKS.JSN for one saved WPA2 network."""
    return json.dumps({
        "version": 1,
        "networks": [{"ssid": ssid, "security": "wpa2", "passphrase": passphrase}],
    }).encode()


def access_point(local_port, *, ssid=SSID, passphrase=PASSPHRASE,
                 hostname=HOSTNAME, host=HOST_ADDRESS, host_port=443,
                 gateway=(192, 168, 4, 1),
                 # The camera's resolver list ends with its fallback server,
                 # so the virtual network answers there too.
                 dns_servers=((192, 168, 4, 1), (1, 1, 1, 1)),
                 ntp_address=(192, 168, 4, 1), ntp_seconds=NTP_SECONDS):
    """The virtual MT5931 network the camera reaches this server through."""
    if type(local_port) is not int or not 1 <= local_port <= 65535:
        raise ValueError("Release server port must be 1..65535")
    own_host = [int(part) for part in host.split(".")] if isinstance(host, str) else list(host)
    return dict(
        ssid=ssid, bssid=[2, 0, 0, 0, 0, 1], channel=6, rcpi=180,
        gateway=list(gateway), dns_servers=[list(address) for address in dns_servers],
        hostname=hostname, host=own_host, host_port=host_port,
        wpa2_passphrase=passphrase, local_port=local_port,
        ntp=dict(hostname="time.cloudflare.com", address=list(ntp_address),
                 seconds=ntp_seconds))


@dataclass(frozen=True)
class ReleaseInputs:
    root: Path
    server_chain: Path
    server_key: Path
    bundle: Path
    document: Path
    opener: object
    cache_dir: Path


def updates_settings():
    """Sender settings naming the release host, for a card already booting an image."""
    return json.dumps({"updates": {"host": HOST_ADDRESS}}).encode()


@dataclass(frozen=True)
class GeneratedReleases:
    inputs: ReleaseInputs
    first_version: str
    release_version: str
    first_card: Path
    first_files: dict
    release: Path
    stage3: Path
    previous_stage3: Path
    release_stage3: Path


def release_inputs(directory, *, hostname=HOSTNAME,
                   addresses=("127.0.0.1", HOST_ADDRESS)) -> ReleaseInputs:
    """Generate the root, server certificate and pinned-input document."""
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    root, chain, key = make_chain(directory / "chain", hostname=hostname,
                                  addresses=tuple(addresses))
    bundle = test_root_bundle(root, directory / "bundle.pem")
    document = directory / "release-inputs.json"
    document.write_text(json.dumps({"schema": 1, "inputs": {"cert": dict(
        url="https://ota.test/cert.pem", release_path="/etc/ssl/cert.pem",
        bytes=bundle.stat().st_size, sha256=sha256_file(bundle))}}))
    return ReleaseInputs(root=root, server_chain=chain, server_key=key,
        bundle=bundle, document=document,
        opener=local_input_opener({"cert.pem": bundle}),
        cache_dir=directory / "input-cache")


def export_walkthrough_tools(directory):
    """Prepare the compiled fixture inputs for a recording job."""
    from tools import sd_boot_v2_release

    directory.mkdir()
    tests = ROOT / "firmware/exr-processor/sd-boot-v2-stage2/tests"
    with tempfile.TemporaryDirectory(dir=directory.parent) as scratch:
        programs = {
            "stage3": build_program(tests / "stage3_marker.S", STAGE3_ADDRESS, STAGE3_ENTRY, scratch),
            "previous_stage3": build_program(tests / "stage3_alt.S", STAGE3_ADDRESS, STAGE3_ENTRY, scratch),
            "manifest_executable": sd_boot_v2_release.manifest_tool(),
        }
        receipt = {}
        for name, source in programs.items():
            target = directory / name
            shutil.copyfile(source, target)
            receipt[name] = sha256_file(target)
    (directory / "sha256.json").write_text(json.dumps(receipt, sort_keys=True) + "\n")


def walkthrough_tools(directory):
    """Verify the prepared tools before constructing a fresh local release."""
    if not directory.exists():
        return {}
    if not directory.is_dir() or directory.is_symlink():
        raise ValueError("OTA walkthrough tools must be a directory in the recording artifact")
    names = ("stage3", "previous_stage3", "manifest_executable")
    receipt = json.loads((directory / "sha256.json").read_text())
    if set(receipt) != set(names):
        raise ValueError("OTA walkthrough tools receipt has unexpected entries")
    paths = {name: directory / name for name in names}
    for name, path in paths.items():
        if not path.is_file() or path.is_symlink() or sha256_file(path) != receipt[name]:
            raise ValueError(f"OTA walkthrough tool differs from its receipt: {name}")
    manifest = paths["manifest_executable"]
    manifest.chmod(manifest.stat().st_mode | 0o100)
    return paths


def build_releases(directory, *, first_version, release_version,
                   hostname=HOSTNAME, addresses=("127.0.0.1", HOST_ADDRESS),
                   stage3=None, previous_stage3=None,
                   release_stage3=None, extensions=None, manifest_executable=None) -> GeneratedReleases:
    """Build a first-install card and a newer release for the OTA tests.

    The returned card files include the first-install tree and SETTINGS.JSN
    naming HOST_ADDRESS, but no NETWORKS.JSN: a walkthrough joins through the
    UI. The root bundle is among the release files stored on the card.
    """
    from tools import sd_boot_v2_release

    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    inputs = release_inputs(directory, hostname=hostname, addresses=addresses)
    tests = ROOT / "firmware/exr-processor/sd-boot-v2-stage2/tests"
    if stage3 is None:
        stage3 = build_program(tests / "stage3_marker.S", STAGE3_ADDRESS,
                               STAGE3_ENTRY, directory / "stage3")
    if previous_stage3 is None:
        previous_stage3 = build_program(tests / "stage3_alt.S", STAGE3_ADDRESS,
                                        STAGE3_ENTRY, directory / "stage3-previous")
    if release_stage3 is None:
        release_stage3 = directory / "stage3-release.bin"
        release_stage3.write_bytes(
            Path(stage3).read_bytes().ljust(DOWNLOAD_CHUNK + 2, b"\0"))
    if manifest_executable is None:
        manifest_executable = sd_boot_v2_release.manifest_tool()
    first_card = directory / "card-first"
    sd_boot_v2_release.build(CAMERA_FIRMWARE, first_version,
        directory / "release-first", first_card, stage3=previous_stage3,
        inputs_path=inputs.document, cache_dir=inputs.cache_dir, opener=inputs.opener,
        extensions=extensions, release_paths=["/etc/ssl/cert.pem"],
        manifest_executable=manifest_executable)
    first_files = card_files(first_card)
    first_files["FUJIMOD/SETTINGS.JSN"] = updates_settings()
    release = directory / "release"
    sd_boot_v2_release.build(CAMERA_FIRMWARE, release_version, release,
        None, stage3=release_stage3, inputs_path=inputs.document,
        cache_dir=inputs.cache_dir, opener=inputs.opener, extensions=extensions,
        release_paths=["/etc/ssl/cert.pem"], manifest_executable=manifest_executable)
    return GeneratedReleases(inputs=inputs, first_version=first_version,
        release_version=release_version, first_card=first_card,
        first_files=first_files, release=release, stage3=Path(stage3),
        previous_stage3=Path(previous_stage3), release_stage3=Path(release_stage3))
