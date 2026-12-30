"""Fail closed for unobserved stores, mismatched native inputs and corrupt headers."""
import importlib

import pytest

contract = importlib.import_module('decomp.mods.controls.tests.xpp_header_witness')
BEFORE = bytes.fromhex('00000000d00701ff0080e8031e00aaf6')


def registers(**values):
    result = [0] * 13
    for key, value in values.items():
        result[int(key[1:])] = value
    return result


def test_exact_observed_native_sequence_reproduces_retained_assignment_header():
    header = contract.predict_store(BEFORE, 0xcddec4,
        registers(r3=contract.HEADER, r4=0, r2=28), 1000, 0)
    header = contract.predict_store(header, 0xcdcf1c,
        registers(r4=contract.HEADER, r2=-sum(header[:15]) & 255), 1000, 0)
    header = contract.predict_store(header, 0xcddf60,
        registers(r3=contract.HEADER, r4=8), 8, 0)
    header = contract.predict_store(header, 0xcdcf1c,
        registers(r4=contract.HEADER, r2=-sum(header[:15]) & 255), 8, 0)
    assert header == bytes.fromhex('00000000d00701ff008008001c00aadb')
    contract.valid_header(header)


@pytest.mark.parametrize('pc,regs,field,kind', [
    (0xcddf60, registers(r3=contract.HEADER, r4=8), 9, 0),
    (0xcddf60, registers(r3=contract.HEADER + 1, r4=8), 8, 0),
    (0xcddec4, registers(r3=contract.HEADER, r4=0, r2=28), 1000, 2),
    (0xcddec4, registers(r3=contract.HEADER, r4=1, r2=30), 1000, 0),
    (0xcddec4, registers(r3=contract.HEADER, r4=0, r2=24), 1000, 0),
    (0xcdcf1c, registers(r4=contract.HEADER, r2=0), 1000, 0),
    (0x1234, registers(), 1000, 0),
])
def test_wrong_writer_operand_address_or_native_input_is_rejected(pc, regs, field, kind):
    with pytest.raises(AssertionError):
        contract.predict_store(BEFORE, pc, regs, field, kind)


def test_loader_invariants_reject_changed_marker_checksum_and_fixture_byte_zero():
    contract.valid_header(BEFORE)
    for offset in (0, 14, 15):
        corrupted = bytearray(BEFORE)
        corrupted[offset] ^= 1
        with pytest.raises(AssertionError):
            contract.valid_header(corrupted)


@pytest.mark.parametrize('kind', [3, 4])
def test_demonstrated_native_cases_set_only_flag_bit_one(kind):
    initial = bytearray(BEFORE)
    initial[12] = 28
    expected = contract.predict_store(initial, 0xcddec4,
        registers(r3=contract.HEADER, r4=1, r2=30), 1000, kind)
    assert expected[:12] == initial[:12] and expected[13:] == initial[13:]
    assert expected[12] == 30


def test_valid_checksum_does_not_excuse_an_unwitnessed_header_change(tmp_path):
    class Board:
        header = BEFORE
        run = None
        def read_physical(self, address, size):
            assert address == contract.HEADER and size == 16
            return self.header
    board = Board()
    witness = contract.HeaderWitness(board, tmp_path)
    changed = bytearray(BEFORE)
    changed[4] ^= 1
    changed[15] = -sum(changed[:15]) & 255
    contract.valid_header(changed)
    board.header = bytes(changed)
    with pytest.raises(AssertionError, match='unwitnessed'):
        witness.check()
    assert (tmp_path / 'canonical-header-actual.bin').read_bytes() == changed


def test_same_value_receipts_compact_without_consuming_changed_store_bound(tmp_path):
    class Board:
        run = None
        def read_physical(self, address, size):
            return BEFORE
    witness = contract.HeaderWitness(Board(), tmp_path)
    unchanged = dict(pc='0xcdcf1c', before=BEFORE.hex(), predicted=BEFORE.hex())
    for _ in range(200):
        witness.retain(unchanged)
    assert witness.events == []
    assert witness.same_value['0xcdcf1c']['count'] == 200
    for _ in range(128):
        witness.retain(dict(pc='0xcddf60', before='00', predicted='01'))
    with pytest.raises(AssertionError, match='changed-store'):
        witness.retain(dict(pc='0xcddf60', before='00', predicted='01'))
