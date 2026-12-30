"""Pinned X-T20 stock INPUT routines and ISO table evidence, without emulation."""
import hashlib
import struct
from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods

ROUTINES = (
    (0xbf2bbc, 0xbf2c5c, "a998306971406ce873b7de4f170f103ab927dc4e9aa431f1a1ba5b9dd59b1ed3"),
    (0xbf328c, 0xbf332c, "577266a2eea61a6d4fbbd51ee7fae20e13fb11c3fe15dfb15703cf4b493ba6b7"),
    (0xbf3e6c, 0xbf3f0c, "7b5cdc1dbcb2625589c661e5cf7c58839c1a2e95c79f6faf7b2cd7a2be42fc7d"),
    (0xbf472c, 0xbf47cc, "d0f3fa110e9dbb316ddfca523c632d49867a21ee597cc0fac39ca5e6c9d848dd"),
    (0xbf7774, 0xbf7814, "eb4e278e5bc7ac790aaa3c8257d62af678a8e2da81851ef4a59b082abe47f995"),
    (0xc19d18, 0xc19e80, "d883df32989f64c364678684bf58bd4bdb12aa377e93484f43b9af432ace6324"),
    (0xc195ec, 0xc196bc, "79a88296f3a213d8256ef5d4962280f04faea698011c700ec90e96afe9a8a8a0"),
    (0xc1d468, 0xc1d4b8, "8ff2fd6c8b500363d77e80acbd59ef3dfdf8288ad4546c738991ea1fba6a226e"),
    (0xc1cac0, 0xc1caf4, "27ceb2bf56a135c27ec8ffd7e59c67c9522c59f01d2f265d6ceca99fb7e85ab8"),
    (0xb52ea4, 0xb52ee0, "0f50972884728825d3ebde12b6ab8127973c9fec0ca80cfa90aafbf025eedf1e"),
    (0xc1cd08, 0xc1cd74, "dea6d900b890b60e201908e55ddad177ae8e306943a208856188a27d518daa37"),
    (0xb59bd0, 0xb59e74, "8392e1f137c6531d0e623c0d8c481e685845e26793df21c0d64259653790371e"),
    (0xb597e0, 0xb59840, "0ff9d3c77212297b9ac66ba3c0815d1a8639d166d07226134467c04190bc6fe7"),
    (0xb5a000, 0xb5a09c, "1a6561f71a0d79dae7b72276ff100a81931088915e9c80c45933aa9228815063"),
)


def test_input_routines_tables_and_byte_field_bindings():
    entry = registry.load('xt20-211')
    source = registry.ROOT / entry['source']['path']
    assert hashlib.file_digest(source.open('rb'), 'sha256').hexdigest() == entry['source']['sha256']
    spans = [(s['address'], (registry.ROOT / s['file']).read_bytes())
             for s in registry.mapped_manifest(entry)['sections']]

    def read(address, size):
        matches = [data[address-base:address-base+size] for base, data in spans
                   if base <= address and address + size <= base + len(data)]
        assert len(matches) == 1
        return matches[0]

    for start, end, digest in ROUTINES:
        assert hashlib.sha256(read(start, end-start)).hexdigest() == digest
    # The selected-profile getter forwards r0 to normalization. Its argument
    # survives unless normalization's conditional record-mode override applies.
    assert read(0xc1d470, 4) == bytes.fromhex('92fdffeb')
    assert read(0xc1cae4, 4) == bytes.fromhex('0000d305')
    symbols = xpp_mods.load_target('xt20-211')['symbols']
    for name, offset, store in (
            ('input_record_mode', 0x00, 0xbf2c54),
            ('input_photometry', 0x3c, 0xbf3324),
            ('input_ccd_raw', 0x4e, 0xbf3f04),
            ('input_iso', 0x56, 0xbf47c4),
            ('input_drange', 0x58, 0xbf780c)):
        assert int(symbols[name], 16) == 0x1158d54 + offset
        assert read(store-8, 8) == bytes.fromhex('543d08e3153140e3')
        assert struct.unpack('<I', read(store, 4))[0] == 0xe5c34000 | offset
    # conv_lookup 0x230's column 3 is fixed eISO for Auto ISO's base;
    # 0x23d instead contains Auto ceilings. Do not confuse those contracts.
    assert struct.unpack('<I', read(0xf6f0c8 + 0x230*4, 4))[0] == 0xe6f1d4
    base = [struct.unpack('<4I', read(0xe6f1d4 + i*16, 16)) for i in range(19)]
    assert [row[2] for row in base] == list(range(29, 10, -1))
    assert base[-1] == (18, 0x7ffffffe, 11, 200)
