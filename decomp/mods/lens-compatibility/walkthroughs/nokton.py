"""Boot an X-E3 SD image with an explicitly synthetic Nokton protocol peer.

This is an offline integration walkthrough, not a physical lens simulation.
The peer uses the verified identity, a fixed native aperture code of zero, and
the existing X-T20 synthetic correction tables and scene. It exercises the actual
serial/DMA exchange and stock shutter. It does not qualify hot swapping or
an aperture change during one mount.
"""
from __future__ import annotations
from tools.walkthroughs.card_json import card_json

import argparse
from collections.abc import Mapping
from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
import struct

from emulator.boards.boot_profile import resolve_boot
from emulator.viewer.xe3_132 import stock
from emulator.viewer.xe3_132.startup import CONFIG_POINTER, read_composed_card, read_startup
from fujimod.emulator import make_board
from tools import firmware_registry
from tools.emulator.prepare.armv7a import flash_calibration
from tools.emulator.prepare.xpp import card_definition, card_quantum


IDENTITY = b"CO201A\0\0CLSNW011"
EDITS = {0x4f: 2, 0x50: 0x70, 0x51: 2, 0x52: 0x70, 0x53: 2, 0x54: 0x70}
# Checked X-E3 serial control helper: after its MMIO write, before return.
# Observation only: neither the program nor a device is changed at this stop.
SERIAL_CONTROL_RETURN = 0x00c577fc
SERIAL_CONTROL_PREIMAGE = bytes.fromhex("0000a0e33088bde8")


def plain(value):
    if isinstance(value, Mapping):
        return {key: plain(item) for key, item in value.items()}
    if isinstance(value, (tuple, list)):
        return [plain(item) for item in value]
    return value


def protocol_profile(donor, storage, aperture_code, unmatched):
    """Change declared peripheral input and synthetic flash records only."""
    if aperture_code != 0:
        raise ValueError("This synthetic calibration supports only native aperture code 0")
    board = plain(donor.board)
    page = bytearray.fromhex(board["lens"]["page"])
    if len(page) != 128:
        raise ValueError("The donor peer information page is not 128 bytes")
    identity = b"UNKNWN\0\0CLSNW011" if unmatched else IDENTITY
    page[:16] = identity
    board["lens"]["page"] = page.hex()
    replies = dict(board["lens"]["replies"])
    # The body receives the two data bytes in order. The second is the
    # normalized aperture in the status callback's final byte.
    replies[0x22] = aperture_code << 8
    board["lens"]["replies"] = sorted(replies.items())
    calibration = dict(flash_calibration(donor))
    flash = bytearray(stock.flash_for_stills(donor, storage, calibration))
    # Restrict substitutions to the existing synthetic lens record regions;
    # stock firmware and the installed flash bytes are never patched here.
    for offset, length in donor.board["lens"]["registration"]["regions"]:
        record = bytes(flash[offset:offset + length])
        record = record.replace(b"LY043A", identity[:6]).replace(b"FLSNW039", b"CLSNW011")
        flash[offset:offset + length] = record
    return replace(donor, board=board, flash_storage=bytes(flash)), identity


def branch_target(word, pc):
    displacement = word & 0xffffff
    if displacement & 0x800000:
        displacement -= 1 << 24
    return pc + 8 + (displacement << 2)


def metering_returns(elf_path):
    """Locate actual post-call observations in the two linked ARM thunks."""
    from elftools.elf.elffile import ELFFile
    with elf_path.open("rb") as source:
        elf = ELFFile(source)
        symbols = {symbol.name: symbol["st_value"]
                   for symbol in elf.get_section_by_name(".symtab").iter_symbols()}
        helper = symbols["FM_ExposureXpp_apertureBound"]
        result = {}
        for name in ("FM_ExposureXpp_minimumEntry", "FM_ExposureXpp_maximumEntry"):
            address = symbols[name]
            section = next(section for section in elf.iter_sections()
                           if section["sh_addr"] <= address < section["sh_addr"] + section["sh_size"])
            at = address - section["sh_addr"]
            code = section.data()[at:at + 0x80]
            matches = [address + offset + 4 for offset in range(0, len(code) - 3, 4)
                       if (word := struct.unpack_from("<I", code, offset)[0]) >> 24 == 0xeb
                       and branch_target(word, address + offset) == helper]
            if not matches:
                raise ValueError(f"No aperture helper call in {name}")
            result[name] = matches[0]
    return result, symbols["link_state"]


class SerialObserver:
    """Resume read-only instruction stops transparently to stock helpers."""
    def __init__(self, board):
        self.board = board
        self.pages = {}
        self.write_transfer = False
        for core in (0, 1):
            board.native.instruction_points(core, [SERIAL_CONTROL_RETURN])

    def __getattr__(self, name):
        return getattr(self.board, name)

    def run(self, instructions):
        end = self.board.instructions + instructions
        while self.board.instructions < end:
            before = self.board.instructions
            self.board.run(end - before)
            if self.board.failure:
                raise RuntimeError(str(self.board.failure))
            event = self.board.native.instruction_event()
            if event is not None:
                core, pc = event
                if pc != SERIAL_CONTROL_RETURN:
                    raise RuntimeError(f"Unexpected instruction observation {event}")
                states = card_json(self.board.native.device_states("xpp-lens-port"))
                for state in states:
                    link = state["link"]
                    sent = bytes(link["transmitted"])
                    if link["busy"]:
                        self.write_transfer = link["bulk"] == 0x15
                    elif self.write_transfer and len(sent) == 131:
                        self.write_transfer = False
                        # Bulk negotiation uses a ready/end header, zeros
                        # and Z. It is a transfer, but contains no page.
                        if sent[:2] in (b"\xff\xff", b"\xff\x00") and not any(sent[2:-1]) and sent[-1] == ord("Z"):
                            continue
                        if (sum(sent[:-1]) & 255) != sent[-1]:
                            raise ValueError("Outgoing page checksum layout needs verification: "
                                             f"head={sent[:8].hex()} tail={sent[-8:].hex()} "
                                             f"sum={sum(sent[:-1]) & 255}")
                        self.pages[sha256(sent).hexdigest()] = sent[2:130]
                self.board.native.instruction_resume(core, pc)
            elif self.board.instructions <= before:
                raise RuntimeError("Strict execution stopped without an observation")

    def stop_observing(self):
        for core in (0, 1):
            self.board.native.instruction_points(core, [])


def prepare_graph(profile, boot, header):
    definition, assets, _ = card_definition(
        profile, boot, card_files={"ffsys.bin": header, "ffboot.bin": boot},
        quantum=card_quantum("xe3-132"))
    nodes = {node["name"]: node for node in definition.devices["nodes"]}
    # The final assembly owns device configuration; declare the scenario
    # input there as well as in the compatibility board description.
    peers = [node["model"] for node in definition.devices["nodes"]
             if node["model"]["kind"] == "lens"]
    if len(peers) != 1:
        raise ValueError("The donor graph must declare one serial lens")
    peers[0]["page"] = list(bytes.fromhex(profile.board["lens"]["page"]))
    peers[0]["replies"] = [list(row) for row in profile.board["lens"]["replies"]]
    nodes["controls-encoder-front"]["name"] = "controls-encoder-rear"
    nodes["controls-encoder-rear"]["name"] = "controls-encoder-front"
    serial = {node["name"]: node["model"]["peer"] for node in definition.devices["nodes"]
              if node["model"]["kind"] == "serial-port"}
    if serial["serial2"]["kind"] != "registers" or serial["serial4"]["kind"] != "frames":
        raise ValueError("The donor graph serial peers changed")
    serial["serial2"]["frames"] = serial["serial4"]["registers"]
    serial["serial4"].clear()
    serial["serial4"]["kind"] = "none"
    adc = next(node["name"] for node in definition.devices["nodes"] if node["model"]["kind"] == "adc")
    return definition, assets, adc


def walkthrough(args):
    entry = firmware_registry.load("xe3-132")
    header, stock_boot, storage = read_startup(entry, 2, args.stock_sd_card, args.dat)
    if stock_boot[SERIAL_CONTROL_RETURN:SERIAL_CONTROL_RETURN + 8] != SERIAL_CONTROL_PREIMAGE:
        raise ValueError("The serial observation preimage differs from checked X-E3 stock")
    _, header, boot = read_composed_card(entry, 2, args.sd_card, header)
    profile, identity = protocol_profile(resolve_boot("xt20-211"), storage,
                                         args.aperture_code, args.unmatched)
    returns, link_state = metering_returns(args.elf)
    definition, assets, adc = prepare_graph(profile, boot, header)
    with make_board(definition, assets) as actual:
        actual.set_execution_policy("exact")
        actual.native_storage_nodes = {"sd-host": "sd"}
        board = SerialObserver(actual)
        for bank, pin, high in ((13, 2, True), (3, 13, True), (3, 14, False),
                               (0, 15, False), (13, 9, True), (0, 14, True)):
            board.native.xpp_gpio_input("gpio", bank, pin, high)
        setup, _ = stock.wait_for_lcd(board, 5, stock.SETUP_CAPTURE,
                                       budget=360_000_000, step=2_000_000)
        config = int.from_bytes(board.read_memory(CONFIG_POINTER[2], 4), "little")
        focus_idle = stock.adc_midpoint(board, config, 0x11a02, 0x11a00)
        board.native.xpp_adc_input(adc, 1, focus_idle)
        board.native.xpp_gpio_input("gpio", 13, 7, True)
        stock.complete_setup(board, adc, config)
        rec, _ = stock.wait_for_lcd(board, 3, stock.REC_CAPTURE,
                                   budget=368_000_000, step=4_000_000, required=3)
        board.stop_observing()
        # Stock reuses its page buffer for later transfers. Observe the
        # service's copied, mount-qualified identity instead of that buffer.
        snapshot = bytes(board.read_memory(link_state, 40))
        mount = int.from_bytes(snapshot[:4], "little")
        reported = snapshot[4:20]
        length = int.from_bytes(snapshot[36:40], "little")
        if not mount or length != 16 or reported != identity:
            raise ValueError("Mounted identity snapshot differs from peer: "
                             f"mount={mount} length={length} identity={reported.hex()}")
        correction = bytes(board.read_memory(config + 0x1a0000, 10))
        if correction[:8] != b"CLSNW011" or correction[9] != 0:
            raise ValueError("The stock body did not load the declared synthetic lens correction")
        pages = [{"sha256": digest, "version_bytes": [page[offset] for offset in EDITS]}
                 for digest, page in board.pages.items()]
        changed = [page for page in board.pages.values()
                   if all(page[offset] == value for offset, value in EDITS.items())]
        if bool(changed) == args.unmatched:
            raise ValueError("Outgoing startup page does not match the selected profile decision")
        if not pages:
            raise ValueError("No complete startup page crossed the modeled serial transport")
        actual.native.function_watch_begin(sorted(returns.values()), quota=64,
                                             edge_limit=128, state_limit=128)
        photo, _ = stock.capture_photo(board)
        stock.wait_for_live_view_after_photo(board)
        observed = board.native.function_watch_state()
        values = {name: [row["registers"][0] for row in observed["states"]
                         if row["callee"] == address] for name, address in returns.items()}
        if any(not samples for samples in values.values()):
            raise ValueError("Both metering-bound calls must be observed during capture")
        if not args.unmatched and any(args.aperture_code not in samples for samples in values.values()):
            raise ValueError(f"Both metering bounds did not return the declared aperture: {values}")
        if args.unmatched and any(value != 0xffffffff for samples in values.values() for value in samples):
            raise ValueError(f"An unmatched lens activated the metering override: {values}")
        return dict(firmware="xe3-132", device_selector=2, passed=True,
                    peer="synthetic fixed-aperture XPP serial lens", aperture_code=args.aperture_code,
                    matched=not args.unmatched, identity_sha256=sha256(identity).hexdigest(),
                    startup_pages=pages, metering_returns=values, setup=setup, rec=rec, photo=photo,
                    limits=["Only native aperture code 0 in this synthetic calibration",
                            "No physical calibration or lens timing claim",
                            "No aperture change during a mount or hot-swap validation"])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--stock-sd-card", type=Path, required=True)
    parser.add_argument("--sd-card", type=Path, required=True, help="composed selector-2 image directory")
    parser.add_argument("--elf", type=Path, required=True, help="linked mod ELF for the composed image")
    parser.add_argument("--dat", type=Path)
    parser.add_argument("--aperture-code", type=int, choices=(0,), default=0)
    parser.add_argument("--unmatched", action="store_true")
    args = parser.parse_args()
    try:
        result = walkthrough(args)
    except (OSError, ValueError, RuntimeError, TimeoutError) as error:
        result = dict(passed=False, error=str(error))
    print(json.dumps(result))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
