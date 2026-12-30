"""Read automatic-review state from checked native setter/storage instructions.

Passive stopped-memory reads only. The profile reader addresses image bank0,
matching the native still-photo setting used by this walkthrough. It neither
changes a setting nor substitutes a native getter result.
"""
from functools import lru_cache
from hashlib import sha256
import sys

from tools import firmware_registry
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError
from tools.bringup.locators.firmware_image import FirmwareImage

PINS = {
    'x70-110': dict(apply_sha='039763bd5a07f0c51cfdbe2afe7af30900c6abadc2b442e458d5f867f46f2d55',
        setter_sha='f7424936d739701101e1079a0b6a7edc3421f05517d9cbd71e2bffb2c37d04e3',
        reader_prefix_sha='ad811b4ea7c0f1a50150126a200502eaf9bcda6c0b58ed28cf2014ce770dac18',
        case_bytes=32,case_sha='753c7dc64c5bcd302a38d47bf69d9f9e35320322797883c9f935abb55222c7e1'),
    'xe2-411': dict(apply_sha='37af00f0aed5b650a0050737c75ead0da69785ad24837243ded3053d7070b011',
        setter_sha='3c9f7c8dc47f146e825a75f13ee9921aa6b55ae7d465ba4b7349fe8bcb8643bd',
        reader_prefix_sha='05c43dc0c294043569fe017ff5344d42c9da24a744a451beb45937d056a27a28',
        case_bytes=40,case_sha='c9d6b6f69d747d5d6fe47b35045498efd163a30685877012c049ae632f817237'),
    'xe2s-111': dict(apply_sha='3488bd8adc0eb346fc2249a9edf7ca60a4f813e6470455d7e789137c603ed1ec',
        setter_sha='c58c6c2304ec0fc47d1e418c868c97c56914fa7abbbefd937ff9704d46a53800',
        reader_prefix_sha='69aaf8e3f739de686d1ea128facca9e5b3a7b82a4789f4825053ed0a8fa0d0b3',
        case_bytes=40,case_sha='4f3a2a3d31bf7883c72b6aab1e4d74e0f5f9e93c8b8652233453adc6322d2cc5'),
    # X100T 1.11: apply 0x90aab4 (108 bytes) calls the setter 0x902078 (112 bytes);
    # REC_VIEW's case reads profile bank 0xc97ae4 stride 0x1710 at +0x16d, as the X70's 32-byte case.
    'x100t-111': dict(apply_sha='420eade559d2f3ed17ea2f24c3ce69314ecb2fbf0c9f85c4fd0d94e4845b9bcb',
        setter_sha='4c23ffe552aa96e25ca3371b47c12ea61c9228d8976613bc3f202f3354f9eef1',
        reader_prefix_sha='ed6d15a5903b864c5ecf8a829ad6c79d52f005945ffafbfe9e83b224325ab7d3',
        case_bytes=32,case_sha='ce473b3558c43099458d30edbda73c26d7ac4c8682ca9e655cf4a16897cfc86f'),
}


def verify(stock, view):
    firmware = stock.firmware_id
    if firmware not in PINS or view.entry['id'] != firmware or view.arch != 'arm32':
        raise StockInputError('Automatic-review state lacks a checked native body contract')
    pin = PINS[firmware]
    names = [code for code, name in stock.setting_names.items() if name == 'UI_SETP_REC_VIEW']
    if len(names) != 1:
        raise StockInputError('Automatic-review setting identity is not unique')
    setting, = names
    apply = stock.symbol('ui_apply_available_view_mode')
    if view.function_ranges(apply) != ((apply, apply+108),) or sha256(view.read(apply,108)).hexdigest() != pin['apply_sha']:
        raise StockInputError('Automatic-review complete native apply body differs')
    word = view.words(apply+0x64,1)[0]
    if word >> 24 != 0xeb or view.words(apply+0x60,1)[0] != 0xe1a00004:
        raise StockInputError('Automatic-review setter call ABI differs')
    displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
    setter = apply+0x6c+displacement*4
    if view.function_ranges(setter) != ((setter,setter+112),) or sha256(view.read(setter,112)).hexdigest() != pin['setter_sha']:
        raise StockInputError('Automatic-review complete native setter differs')
    state = stock.symbol('ui_input_settings')
    instructions = view.instructions(setter,112)
    loads = [i for i in instructions if i.mnemonic == 'ldr' and i.op_str.startswith('r0, [r3, #')]
    stores = [i for i in instructions if i.mnemonic == 'str' and i.op_str.startswith('r4, [r3, #')]
    materialized = [a.operands[1].imm | b.operands[1].imm << 16
        for a,b in zip(instructions,instructions[1:]) if a.mnemonic == 'movw' and b.mnemonic == 'movt'
        and a.reg_name(a.operands[0].reg) == b.reg_name(b.operands[0].reg) == 'r3']
    if (len(loads) != 1 or len(stores) != 1 or loads[0].operands[1].mem.disp != stores[0].operands[1].mem.disp
            or materialized.count(state) != 2):
        raise StockInputError('Automatic-review scalar input load/store differs')
    reader = stock.symbol('ui_profile_setting_read')
    if sha256(view.read(reader,28)).hexdigest() != pin['reader_prefix_sha']:
        raise StockInputError('Automatic-review native profile dispatch differs')
    case = view.words(reader+0x1c+(setting-1)*4,1)[0]
    if sha256(view.read(case,pin['case_bytes'])).hexdigest() != pin['case_sha']:
        raise StockInputError('Automatic-review native storage case differs')
    code = view.instructions(case,pin['case_bytes'])
    banks = [a.operands[1].imm | b.operands[1].imm << 16
        for a,b in zip(code,code[1:]) if a.mnemonic.startswith('movw') and b.mnemonic.startswith('movt')
        and a.reg_name(a.operands[0].reg) == b.reg_name(b.operands[0].reg) == 'r3']
    strides = [i.operands[1].imm for i in code if i.mnemonic.startswith('mov')
               and i.reg_name(i.operands[0].reg) == 'r2']
    fields = [i for i in code if i.mnemonic.startswith('ldrb') and i.op_str.startswith('r0, [r3, #')]
    shifts = [(view.words(i.address,1)[0] >> 7) & 31 for i in code
              if i.mnemonic == 'lsr' and i.op_str.startswith('r0, r0, #')]
    if len(banks) != 1 or len(strides) != 1 or len(fields) != 1 or len(shifts) > 1:
        raise StockInputError('Automatic-review storage geometry is ambiguous')
    shift = shifts[0] if shifts else 0
    return dict(firmware=firmware,setting=setting,setter=setter,profile_reader=reader,
        input_base=state,input_address=state+loads[0].operands[1].mem.disp,
        profile_bank=banks[0],profile_stride=strides[0],profile_offset=fields[0].operands[1].mem.disp,
        profile_shift=shift,profile_bits=8-shift,proof=pin)


@lru_cache(maxsize=None)
def contract(firmware):
    return verify(StockInputs(firmware),FirmwareImage(firmware))


def read_review_setting(camera):
    p = contract(camera.catalog.firmware_id)
    if camera.symbols['ui_input_settings'] != p['input_base']:
        raise StockInputError('Automatic-review image symbol differs from the native contract')
    raw = camera.board.read_memory(p['profile_bank']+p['profile_offset'],1,0)[0]
    return dict(profile=(raw >> p['profile_shift']) & ((1 << p['profile_bits'])-1),
                input=camera.word(p['input_address']))
