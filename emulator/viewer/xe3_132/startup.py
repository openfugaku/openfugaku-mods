"""The X-E3's stock SD startup files: make them from the update, or verify a directory that has them.

The update holds one payload for each of the body's two hardware variants, named by its device selector.
"""

from hashlib import sha256
import json
from pathlib import Path
import struct

from tools import firmware_registry as registry
from tools import stock_facts
from tools.firmware_bytes import read_inverted


FIRMWARE = "xe3-132"
UI_MODE = 0x01246B94
HEADER_SHA256 = "7aa79e97c654e533889ecd2570892a05ccd0cd6b5f26aa6d62c214165b90d0c7"
STARTUP_IMAGES = {
    1: (47042560, "0590779fc76df5f50f36759539b2be427b68e01a6618899226b64b0c3c3988ad"),
    2: (46858240, "006bce539c3a79ebb9397b278ceaeaeb9572bdca1065fd67b0ff2d2eef3923cb"),
}
# The boot header, `ffsys.bin`, stands at this offset in each payload.
HEADER_OFFSET = 0x478
# Fujimod's preload helper replaces the body of the loader's raw section read and is told where the
# firmware's cache maintenance routine, SD enable byte and preloaded byte are.
HELPER = registry.ROOT / "fujimod/crates/recovery/assets/xpp-preloaded.generated.bin"
HELPER_LAYOUT = HELPER.with_suffix(".json")
HELPER_ADDRESS = 0xcea08c
HELPER_CALLS = (0xce9394, 0xcea1e8)
ENABLED_BYTE, PRELOADED_BYTE = 0xfeed04, 0x950008
CACHE_MAINTENANCE = {1: 0xcfd48c, 2: 0xcfd568}
# The boot stage finds its sections already in RAM: it skips the table read, and a loaded overlay counts as read.
STARTUP_WORDS = {0x4b0: 0xe3a00000, 0x5a8: 0xe3530000, 0x5f4: 0xe3530000, 0x678: 0xe3530000, PRELOADED_BYTE: 1}
CONFIG_POINTER = {1: 0x010663c4, 2: 0x010663cc}
SETUP_BUTTONS = ((0x11a52, 0x11a50), (0x11a3e, 0x11a3c),
                 (0x11a3e, 0x11a3c), (0x11a52, 0x11a50))


def checked_input(data, size, digest, label):
    if len(data) != size or sha256(data).hexdigest() != digest:
        raise ValueError(f"{label} size or SHA-256 differs from the verified input")
    return data


def install_helper(ram, selector):
    """Make a composed RAM image start from an SD card that already holds every section."""
    helper, layout = bytearray(HELPER.read_bytes()), json.loads(HELPER_LAYOUT.read_text())
    struct.pack_into("<3I", helper, layout["config"], CACHE_MAINTENANCE[selector], ENABLED_BYTE, PRELOADED_BYTE)
    struct.pack_into("<I", helper, layout["config_reference"], HELPER_ADDRESS + layout["config"])
    ram[HELPER_ADDRESS:HELPER_ADDRESS + len(helper)] = helper
    for call in HELPER_CALLS:
        distance = HELPER_ADDRESS + layout["preloaded"] - call - 8
        struct.pack_into("<I", ram, call, 0xeb000000 | distance >> 2 & 0xffffff)
    for address, word in STARTUP_WORDS.items():
        struct.pack_into("<I", ram, address, word)


def make_card(selector):
    """The two startup files made from the official update."""
    from fujimod import recovery

    entry = registry.load(FIRMWARE)
    source, payload = entry["source"], read_payload(entry, selector)
    inverted = read_inverted(registry.source_path(entry), sha256=source["sha256"], size=source["size"])
    ram = bytearray(recovery.transform(inverted, payload["facts"]["ram_plans"]["value"]["full"]).data)
    install_helper(ram, selector)
    start = payload["dat_start"] + HEADER_OFFSET
    return bytes(inverted[start:start + 2048]), bytes(ram)


def read_card(selector, card=None):
    """The verified `ffsys.bin` and `ffboot.bin` of a directory, or made from the update without one."""
    if type(selector) is not int or selector not in STARTUP_IMAGES:
        raise ValueError("X-E3 1.32 startup requires device selector 1 or 2")
    files = (make_card(selector) if card is None
             else [(Path(card) / name).read_bytes() for name in ("ffsys.bin", "ffboot.bin")])
    size, digest = STARTUP_IMAGES[selector]
    return (checked_input(files[0], 2048, HEADER_SHA256, "ffsys.bin"),
            checked_input(files[1], size, digest, "ffboot.bin"))


def read_composed_card(entry, selector, directory, stock_header):
    if type(selector) is not int or selector not in STARTUP_IMAGES:
        raise ValueError("X-E3 1.32 startup requires device selector 1 or 2")
    manifest = json.loads((directory / "manifest.json").read_text())
    device = manifest.get("device_selector")
    if type(device) is not int or (manifest.get("schema"), manifest.get("firmware_id"),
            manifest.get("firmware_sha256"), device, manifest.get("stock_ffboot_sha256")) != (
            "xpp-mod-card-v1", FIRMWARE, entry["source"]["sha256"], selector, STARTUP_IMAGES[selector][1]):
        raise ValueError("The composed card identifies a different X-E3 payload")
    files = []
    for name in ("ffsys.bin", "ffboot.bin"):
        info = manifest["files"][name]
        files.append(checked_input((directory / name).read_bytes(), info["bytes"], info["sha256"], name))
    header, boot = files
    if header != stock_header:
        raise ValueError("The composed card uses a different stock boot header")
    return manifest, header, boot


def read_payload(entry, selector):
    source = entry["source"]
    load_map = json.loads(stock_facts.firmware_file(entry, "update-load-map.json").read_text())
    if (load_map["format_version"], load_map["firmware_id"], load_map["firmware_sha256"]) != (
            2, FIRMWARE, source["sha256"]):
        raise ValueError("The X-E3 load map identifies a different update")
    payloads = load_map["facts"]["load_map"]["value"]["payloads"]
    matches = [row for row in payloads if row["device_selector"] == selector]
    if len(matches) != 1:
        raise ValueError("The X-E3 selector has no unique load map")
    return matches[0]


def read_startup(entry, selector, card, dat_path):
    ffsys, ffboot = read_card(selector, card)
    source = entry["source"]
    payload = read_payload(entry, selector)
    bias = payload["facts"]["load_map"]["value"]["flash_dat_bias"]
    if not 0 <= payload["dat_start"] <= bias < payload["dat_end"] <= source["size"]:
        raise ValueError("The X-E3 flash extent escapes the selected payload")
    storage = read_inverted(dat_path or registry.source_path(entry), sha256=source["sha256"],
                            size=source["size"], offset=bias, length=payload["dat_end"] - bias)
    return ffsys, ffboot, storage
