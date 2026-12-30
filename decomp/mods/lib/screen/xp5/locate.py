"""Locate XP5 shooting-plane imports without a reference firmware at build time.

The adjacent installer and converter are the pair identified in Xcape
8a8e7682. Match both complete bodies
and independently require the converter's sole call to the installer.
The linker checks exact stock digests and registered BSS ownership.
"""

import struct

from decomp.tools.mod_aarch64 import direct_call_target
from decomp.tools.mod_xp5_imports import fingerprint, symbol


INSTALL_SIZE = 0x224
CONVERT_SIZE = 0x170
CONVERT_ENTRY = bytes.fromhex("fd7bbaa9fd030091f35301a9f51300f9f303002af403012aff3700b9")
SHAPE = "5fc162f967d059785870db0977c151cc91516ecd574f060e8f2d29b13189948a"


def functions(image):
    if image.arch != "aarch64":
        raise ValueError("XP5 screen requires AArch64 firmware")
    matches = []
    for caller in image.patterns(CONVERT_ENTRY):
        callee = caller - INSTALL_SIZE
        try:
            code = image.read(callee, INSTALL_SIZE + CONVERT_SIZE)
        except ValueError:
            continue
        if fingerprint(code) != SHAPE:
            continue
        calls = [offset for offset in range(0, CONVERT_SIZE, 4)
                 if direct_call_target(struct.unpack_from("<I", code, INSTALL_SIZE + offset)[0],
                                       caller + offset) == callee]
        if calls == [0x140]:
            matches.append((callee, caller, code))
    if len(matches) != 1:
        raise ValueError(f"expected one XP5 screen install pair, found {len(matches)}")
    callee, caller, code = matches[0]
    return {
        "osd_install_plane": (callee, code[:INSTALL_SIZE]),
        "osd_convert_install": (caller, code[INSTALL_SIZE:]),
    }


def imports(image, facts):
    try:
        mode = facts["ui_mode"]["value"]
        menu = facts["remote_menu"]["value"]["menu_active_address"]
    except (KeyError, TypeError) as error:
        raise ValueError("XP5 screen requires UI mode and active menu facts") from error
    if mode == menu or any(type(x) is not int or x <= 0 or x % 4 for x in (mode, menu)):
        raise ValueError("XP5 screen requires two distinct aligned state words")
    rows = {name: symbol(name, address, data) for name, (address, data) in functions(image).items()}
    for name, address in (("osd_ui_mode", mode), ("osd_menu_active", menu)):
        rows[name] = dict(name=name, address=hex(address), end=hex(address + 4), kind="bss", sha256="")
    return rows
