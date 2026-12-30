"""Locate the X-Processor 4 FocalUI menu, Q-menu, apply, input/AF, touch & calendar ABI.

    python -m tools.bringup.locators.xp4_focal_menu_input xt4-212 --out REPORT.json

Derives 28 core resident A32 symbols structurally from verified mapped bytes
across six groups, without hardcoded firmware addresses or reading facts.json:
  1. Core settings, string properties, and input mode:
     `input_record_mode`, `ui_backup_copy_profile`, `backup_get`, `conv_lookup`,
     `input_sync_from_settings`, `setp_get_string`, `setp_set_string`.
  2. Menu model, Q-menu tiles, pixel table, and Fn button:
     `pixel_size_rows`, `menu_row_resource`, `menu_row_child_by_key`,
     `menu_value_resource`, `menu_value_hidden`, `flash_unit_record`,
     `quick_tiles_build`, `menu_function_button`.
  3. Settings apply, publish, and REC parameter push:
     `ui_exe_record`, `menu_setparam`, `ui_setp_publish_after_apply`,
     `rec_setparam`, `rec_setparam_blocked`.
  4. User activity and idle timers:
     `ui_activity_reset`, `ui_idle_timer_rearm`.
  5. MENU-key AF gate and S1 lock-keep release:
     `ui_s1_lock_keep_release`, `ui_af_api_cancel`, `ui_af_gate_flag`,
     `ui_af_gate_count`.
  6. Touch panel dispatch and calendar clock:
     `touch_panel_dispatch_record`, `calendar_read`.

Static inspection only; nothing executes firmware, and a located address is
not an observed runtime behavior.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

from tools import firmware_registry as registry
from tools.bringup import focal_xpp
from tools.bringup.focal_xpp import GraphicsContractError, Image

PROCESSOR = 'X-Processor 4'
LOCATOR = 'xp4_focal_menu_input'
ORACLE = 'xt3-511'

EXPECTED_SYMBOLS = (
    # Group 1: core settings / strings / input
    'input_record_mode',
    'ui_backup_copy_profile',
    'backup_get',
    'conv_lookup',
    'input_sync_from_settings',
    'setp_get_string',
    'setp_set_string',
    # Group 2: menu-model / Q-menu / pixel table
    'pixel_size_rows',
    'menu_row_resource',
    'menu_row_child_by_key',
    'menu_value_resource',
    'menu_value_hidden',
    'flash_unit_record',
    'quick_tiles_build',
    'menu_function_button',
    # Group 3: apply / publish / REC setparam
    'ui_exe_record',
    'menu_setparam',
    'ui_setp_publish_after_apply',
    'rec_setparam',
    'rec_setparam_blocked',
    # Group 4: activity & idle timers
    'ui_activity_reset',
    'ui_idle_timer_rearm',
    # Group 5: AF-entry & S1-lock release
    'ui_s1_lock_keep_release',
    'ui_af_api_cancel',
    'ui_af_gate_flag',
    'ui_af_gate_count',
    # Group 6: touch & calendar
    'touch_panel_dispatch_record',
    'calendar_read',
)

EXCLUDED_SYMBOLS = (
    'ui_allocate_event_token',
    'vglib_current_output_descriptor',
    'focal_font_colors',
    'avout_write_calendar',
)

CATALOG_SETTING_NAMES = (
    'UI_SETP_INF_SET_LEFT1',
    'UI_SETP_AUTO_POWER_OFF',
    'UI_SETP_PCSHOOT_MODE',
    'UI_SETP_Q_MENU_SELECT1',
    'UI_SETP_ARTIST',
    'UI_SETP_SHOOTER_COPYRIGHT',
    'UI_SETP_CUSTOM_SAVE_NAME',
    'UI_SETP_FILE_NAME_ADOBERGB',
    'UI_SETP_FILE_NAME_SRGB',
    'UI_SETP_KEYBORD_LARGE_FOLDER_CREATE',
    'UI_SETP_FLASH_GR',
    'UI_SETP_FLASH_WIRELESS_CH',
    'UI_SETP_FLASH_LEDSET',
)

CATALOG_CONTROL_KEYS = ('EXE_M', 'DISP_B', 'S1', 'QUICK', 'AF', 'AF-LOCK', 'AEAF_LOCK')


class FocalMenuInputContractError(ValueError):
    """A Focal menu/input ABI symbol is absent, ambiguous, or structurally invalid."""


def _read(images, address, size):
    try:
        return focal_xpp.read(images, address, size)
    except GraphicsContractError as error:
        raise FocalMenuInputContractError(str(error)) from error


def _u32(images, address):
    return struct.unpack('<I', _read(images, address, 4))[0]


def _words(images, address, count):
    return struct.unpack(f'<{count}I', _read(images, address, count * 4))


def _imm16(word):
    return ((word >> 4) & 0xf000) | (word & 0xfff)


def _imm_arg(word):
    """Immediate operand of `mov r0, #imm8` or `movw r0, #imm16`."""
    if (word & 0xfffff000) == 0xe3a00000:
        return word & 0xff
    if (word & 0xfff0f000) == 0xe3000000:
        return _imm16(word)
    return None


def _mov_r0_imm(word):
    """Immediate value of `movw r0, #imm16` or `mov r0, #modified-imm`."""
    if (word & 0xfff0f000) == 0xe3000000:
        return _imm16(word)
    if (word & 0xfffff000) == 0xe3a00000:
        imm8 = word & 0xff
        rot = ((word >> 8) & 0xf) * 2
        if rot == 0:
            return imm8
        return ((imm8 >> rot) | (imm8 << (32 - rot))) & 0xffffffff
    return None


def _decode_bl(site, word):
    if (word >> 24) != 0xeb:
        return None
    disp = ((word & 0xffffff) ^ 0x800000) - 0x800000
    return site + 8 + disp * 4


def _decode_movw_movt(w0, w1):
    """Return `(register, value)` for unconditional A32 `movw`/`movt` pair, else None."""
    if (w0 & 0xfff00000) != 0xe3000000 or (w1 & 0xfff00000) != 0xe3400000:
        return None
    reg = (w0 >> 12) & 0xf
    if ((w1 >> 12) & 0xf) != reg:
        return None
    return reg, _imm16(w0) | (_imm16(w1) << 16)


def _decode_ldr_pc(site, word):
    """Return `(rd, literal_address)` for `ldr rd, [pc, #+/-imm12]`, else None."""
    if (word & 0xff7f0000) != 0xe51f0000:
        return None
    rd = (word >> 12) & 0xf
    offset = word & 0xfff
    if not (word & 0x00800000):
        offset = -offset
    return rd, site + 8 + offset


def _find_exact_bytes(images, needle):
    hits = []
    for image in images:
        offset = 0
        while (offset := image.data.find(needle, offset)) >= 0:
            hits.append(image.address + offset)
            offset += 1
    return hits


def _find_cstring(images, text):
    return _find_exact_bytes(images, text.encode('ascii') + b'\0')


def _scan_back_push(images, address, push_word=None, max_bytes=0x400):
    for back in range(0, max_bytes, 4):
        cand = address - back
        try:
            word = _u32(images, cand)
        except FocalMenuInputContractError:
            break
        if push_word is None:
            if (word & 0xffff4000) == 0xe92d4000:
                return cand
        elif word == push_word:
            return cand
    return None


def _wrapper16_callee(images, address):
    """Return callee if `address` is `push {fp, lr}; add fp, sp, #4; bl X; pop {fp, pc}`."""
    try:
        w = _words(images, address, 4)
    except FocalMenuInputContractError:
        return None
    if w[0] == 0xe92d4800 and w[1] == 0xe28db004 and w[3] == 0xe8bd8800:
        return _decode_bl(address + 8, w[2])
    return None


def load_images(firmware_id):
    """Load verified mapped resident images for an X-Processor 4 firmware."""
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != PROCESSOR:
        raise FocalMenuInputContractError(f'{firmware_id}: requires an {PROCESSOR} target')
    if registry.file_sha256(registry.source_path(entry)) != entry['source']['sha256']:
        raise FocalMenuInputContractError(f'{firmware_id}: DAT identity differs')
    images = []
    for row in registry.mapped_manifest(entry, unit='main')['sections']:
        body = (registry.ROOT / row['file']).read_bytes()
        if len(body) != row['size'] or hashlib.sha256(body).hexdigest() != row['sha256']:
            raise FocalMenuInputContractError(f'{row["name"]}: mapped image identity differs')
        images.append(Image(row['name'], row['address'], body, row.get('executable', True)))
    return entry, images


# -- Group 1: Core settings, strings & input mode ---------------------------

def _locate_core_settings_and_strings(images, bl_idx):
    # input_record_mode: unique `$INPUT eRecordMode` setter writes `strb r4, [r3]` where r3 = input_record_mode.
    str_hits = _find_cstring(images, '\t$INPUT eRecordMode %s->%s\r\n')
    if len(str_hits) != 1:
        raise FocalMenuInputContractError(
            f'input_record_mode: expected 1 "$INPUT eRecordMode" string, found {len(str_hits)}')
    str_refs = focal_xpp.movw_movt_sites(images, str_hits[0])
    if len(str_refs) != 1:
        raise FocalMenuInputContractError(
            f'input_record_mode: expected 1 string reference, found {len(str_refs)}')
    setter = _scan_back_push(images, str_refs[0][0], 0xe92d4830, 0x200)
    if setter is None:
        raise FocalMenuInputContractError('input_record_mode: enclosing setter push not found')

    irm_hits = []
    for addr in range(setter, str_refs[0][0], 4):
        w = _words(images, addr, 4)
        pair = _decode_movw_movt(w[0], w[1])
        if pair is not None and pair[0] == 3 and w[2] == 0xe5c34000 and w[3] == 0xe8bd8830:
            irm_hits.append(pair[1])
    if len(irm_hits) != 1:
        raise FocalMenuInputContractError(f'input_record_mode: expected 1 strb store, found {len(irm_hits)}')
    input_record_mode = irm_hits[0]
    read_refs = [a for a, reg in focal_xpp.movw_movt_sites(images, input_record_mode)
                 if setter <= a < str_refs[0][0] and reg == 3 and _u32(images, a + 8) == 0xe5d30000]
    if not read_refs:
        raise FocalMenuInputContractError(
            f'input_record_mode: {input_record_mode:#x} lacks pre-change ldrb r0, [r3] read in setter')

    # ui_backup_copy_profile + internal setp_apply_row via custom_setting_recall shape.
    recall_head = (0xe92d4830, 0xe28db00c, 0xe1a04000)
    recall_tail = (
        (0xe3540007, 0),
        (0x0a000000, 0x00ffffff),
        (0xe3a02000, 0),
        (0xe3a01008, 0),
        (0xe1a00004, 0),
        (0xeb000000, 0x00ffffff),
        (0xeb000000, 0x00ffffff),
        (0xe8bd8830, 0),
    )
    recalls = []
    for image in images:
        if not image.executable:
            continue
        words = focal_xpp.words(image)
        for i in range(len(words) - len(recall_tail)):
            if words[i] != recall_tail[0][0]:
                continue
            if any((words[i + j] & ~mask) != want for j, (want, mask) in enumerate(recall_tail)):
                continue
            for k in range(i - 1, max(i - 24, -1), -1):
                if tuple(words[k:k + 3]) == recall_head:
                    wrapper = _decode_bl(image.address + (i + 5) * 4, words[i + 5])
                    recalls.append((image.address + k * 4, wrapper))
                    break
    if len(recalls) != 1:
        raise FocalMenuInputContractError(
            f'ui_backup_copy_profile: expected 1 recall shape, found {len(recalls)}')
    recall_fn, copy_wrapper = recalls[0]
    if copy_wrapper is None or _wrapper16_callee(images, copy_wrapper) is None:
        raise FocalMenuInputContractError(
            f'ui_backup_copy_profile: {copy_wrapper} is not a 16-byte copy wrapper')
    recall_callers = bl_idx.get(recall_fn, [])
    if len(recall_callers) != 1:
        raise FocalMenuInputContractError(
            f'setp_apply_row: expected 1 recall caller, found {len(recall_callers)}')
    setp_apply_row = _scan_back_push(images, recall_callers[0], 0xe92d4ff0, 0x10000)
    if setp_apply_row is None:
        raise FocalMenuInputContractError('setp_apply_row: push {r4-r11, lr} not found')

    # backup_get + internal setp_get + cur_profile_fn.
    bg_hits = []
    for image in images:
        if not image.executable:
            continue
        words = focal_xpp.words(image)
        for i in range(len(words) - 7):
            if (words[i] == 0xe92d4800 and words[i + 1] == 0xe28db004 and words[i + 2] == 0xe240c001
                    and (words[i + 3] & 0xfff0f000) == 0xe300e000 and words[i + 4] == 0xe15c000e
                    and words[i + 5] == 0x979ff10c and (words[i + 6] >> 24) == 0xea
                    and _imm16(words[i + 3]) >= 0x500):
                bg_hits.append(image.address + i * 4)
    if len(bg_hits) != 1:
        raise FocalMenuInputContractError(f'backup_get: expected 1 jump-table entry, found {len(bg_hits)}')
    backup_get = bg_hits[0]

    sgb_hits = []
    for site in bl_idx.get(backup_get, []):
        w = _words(images, site - 36, 10)
        if (w[0] == 0xe92d4830 and w[1] == 0xe28db00c and w[2] == 0xe1a04000 and w[3] == 0xe1a05001
                and (w[4] >> 24) == 0xeb and w[5] == 0xe1a03000 and w[6] == 0xe3a02000
                and w[7] == 0xe1a01005 and w[8] == 0xe1a00004):
            sgb_hits.append((site - 36, _decode_bl(site - 20, w[4])))
    if len(sgb_hits) != 1:
        raise FocalMenuInputContractError(f'backup_get: expected 1 setp_get_body caller, found {len(sgb_hits)}')
    setp_get_body, cur_profile_fn = sgb_hits[0]
    sg_wrappers = [site - 8 for site in bl_idx.get(setp_get_body, [])
                   if _wrapper16_callee(images, site - 8) == setp_get_body]
    if len(sg_wrappers) != 1:
        raise FocalMenuInputContractError(f'backup_get: expected 1 setp_get wrapper, found {len(sg_wrappers)}')
    setp_get = sg_wrappers[0]

    # input_sync_from_settings + conv_lookup + setp_get_string + setp_set_string.
    sync_pat = struct.pack('<6I', 0xe92d4830, 0xe28db00c, 0xe24dd070, 0xe3a02068, 0xe3a01000, 0xe24b0074)
    sync_hits = [addr for addr in _find_exact_bytes(images, sync_pat) if addr % 4 == 0]
    if len(sync_hits) != 1:
        raise FocalMenuInputContractError(
            f'input_sync_from_settings: expected 1 match, found {len(sync_hits)}')
    sync_fn = sync_hits[0]

    cl_cands = set()
    for off in range(0, 0x100, 4):
        w = _words(images, sync_fn + off, 6)
        if (_decode_bl(sync_fn + off, w[0]) == setp_get and w[1] == 0xe3a03003
                and w[2] == 0xe3a02001 and w[3] == 0xe1a01000):
            target = _decode_bl(sync_fn + off + 20, w[5])
            if target is not None and _wrapper16_callee(images, target) is not None:
                cl_cands.add(target)
    if len(cl_cands) != 1:
        raise FocalMenuInputContractError(f'conv_lookup: expected 1 wrapper candidate, found {len(cl_cands)}')
    conv_lookup = next(iter(cl_cands))
    conv_lookup_body = _wrapper16_callee(images, conv_lookup)

    sync_end = None
    for off in range(0x40, 0x3000, 4):
        if _u32(images, sync_fn + off) == 0xe8bd8830:
            sync_end = sync_fn + off
            break
    if sync_end is None:
        raise FocalMenuInputContractError('input_sync_from_settings: pop {r4, r5, fp, pc} not found')

    gs_cands = set()
    for addr in range(sync_fn, sync_end, 4):
        target = _decode_bl(addr, _u32(images, addr))
        if target is not None and target not in (setp_get, conv_lookup) and _wrapper16_callee(images, target) is not None:
            prev = _words(images, addr - 20, 5)
            if 0xe3a02032 in prev or 0xe3a020ff in prev:
                gs_cands.add(target)
    if len(gs_cands) != 1:
        raise FocalMenuInputContractError(
            f'setp_get_string: expected 1 wrapper candidate, found {len(gs_cands)}')
    setp_get_string = next(iter(gs_cands))

    setp_set_string = setp_get_string - 0x10
    ss_body = _wrapper16_callee(images, setp_set_string)
    if ss_body is None:
        raise FocalMenuInputContractError(
            f'setp_set_string: {setp_set_string:#x} is not a 16-byte wrapper')
    ss_words = _words(images, ss_body, 8)
    if not any(_decode_bl(ss_body + 4 * k, w) == cur_profile_fn for k, w in enumerate(ss_words)):
        raise FocalMenuInputContractError(
            f'setp_set_string: body {ss_body:#x} does not call current-profile helper {cur_profile_fn:#x}')
    ss_in_apply = [site for site in bl_idx.get(setp_set_string, [])
                   if setp_apply_row <= site < setp_apply_row + 0x10000]
    if len(ss_in_apply) < 2:
        raise FocalMenuInputContractError(
            f'setp_set_string: expected >= 2 callers in setp_apply_row, found {len(ss_in_apply)}')

    symbols = {
        'input_record_mode': input_record_mode,
        'ui_backup_copy_profile': copy_wrapper,
        'backup_get': backup_get,
        'conv_lookup': conv_lookup,
        'input_sync_from_settings': sync_fn,
        'setp_get_string': setp_get_string,
        'setp_set_string': setp_set_string,
    }
    anchors = {
        'setp_get': setp_get,
        'setp_apply_row': setp_apply_row,
        'conv_lookup_body': conv_lookup_body,
    }
    return symbols, anchors


# -- Group 2: Menu model, Q-menu, pixel table & Fn button -------------------

def _locate_menu_model_and_quick(images, bl_idx, symbols, anchors):
    conv_lookup = symbols['conv_lookup']
    conv_lookup_body = anchors['conv_lookup_body']
    input_record_mode = symbols['input_record_mode']
    setp_get = anchors['setp_get']
    setp_apply_row = anchors['setp_apply_row']

    # pixel_size_rows: 15-row 20-byte table referenced right after conv_lookup_body.
    px_cands = set()
    for off in range(0x100, 0x300, 4):
        pair = _decode_movw_movt(_u32(images, conv_lookup_body + off), _u32(images, conv_lookup_body + off + 4))
        if pair is None:
            continue
        addr = pair[1]
        try:
            raw = _read(images, addr, 15 * 20)
        except FocalMenuInputContractError:
            continue
        rows = [struct.unpack_from('<5I', raw, i * 20) for i in range(15)]
        dims = {(r[2], r[3]) for r in rows}
        if ({(6240, 4160), (4416, 2944), (3120, 2080), (4992, 3328)} <= dims
                and all(r[2] > 0 and r[3] > 0 for r in rows)
                and (rows[1][4] & 0xff) == 1):
            px_cands.add(addr)
    if len(px_cands) != 1:
        raise FocalMenuInputContractError(f'pixel_size_rows: expected 1 table candidate, found {len(px_cands)}')
    pixel_size_rows = next(iter(px_cands))

    # menu_row_resource + internal menu_table_by_key.
    mrr_pat = struct.pack('<5I', 0xe92d4870, 0xe28db010, 0xe24dd034, 0xe1a04001, 0xe1a05002)
    mrr_hits = []
    for addr in _find_exact_bytes(images, mrr_pat):
        if addr % 4 != 0:
            continue
        w = _words(images, addr, 19)
        if w[6] == 0xe1a06000 and w[7] == 0xe3a02030 and w[8] == 0xe3a01000 and w[18] == 0xe0211493:
            mrr_hits.append((addr, _decode_bl(addr + 20, w[5])))
    if len(mrr_hits) != 1:
        raise FocalMenuInputContractError(f'menu_row_resource: expected 1 match, found {len(mrr_hits)}')
    menu_row_resource, menu_table_by_key = mrr_hits[0]
    if menu_table_by_key is None:
        raise FocalMenuInputContractError('menu_row_resource: missing menu_table_by_key call')

    # menu_row_child_by_key, menu_value_resource, menu_value_hidden via menu_table_by_key callers.
    mrc_hits, mvr_hits, mvh_hits = [], [], []
    for site in bl_idx.get(menu_table_by_key, []):
        push = _scan_back_push(images, site, max_bytes=0x24)
        if push is None:
            continue
        w = _words(images, push, 36)
        if w[0] == 0xe92d48f0 and w[2] == 0xe1a04001 and w[3] == 0xe1a05002 and 0xe596c014 in w:
            mrc_hits.append(push)
        elif (w[0] == 0xe92d4ff0 and w[2] == 0xe24dd03c and w[3] == 0xe1a06001
              and w[4] == 0xe1a05002 and 0xe1d730b4 in w):
            mvr_hits.append(push)
        elif (w[0] == 0xe92d4ff0 and w[2] == 0xe24dd014 and w[3] == 0xe1a04000
              and w[4] == 0xe1a06001 and 0xe1d830b4 in w and 0xe5983010 in w):
            mvh_hits.append(push)
    if len(mrc_hits) != 1:
        raise FocalMenuInputContractError(
            f'menu_row_child_by_key: expected 1 match, found {len(mrc_hits)}')
    if len(mvr_hits) != 1:
        raise FocalMenuInputContractError(
            f'menu_value_resource: expected 1 match, found {len(mvr_hits)}')
    if len(mvh_hits) != 1:
        raise FocalMenuInputContractError(
            f'menu_value_hidden: expected 1 match, found {len(mvh_hits)}')
    menu_row_child_by_key = mrc_hits[0]
    menu_value_resource = mvr_hits[0]
    menu_value_hidden = mvh_hits[0]

    # flash_unit_record: unique pointer read by 3 leaf getters between menu_value_resource and menu_value_hidden.
    fur_counts = {}
    for addr in range(menu_value_resource, menu_value_hidden, 4):
        w = _words(images, addr, 9)
        if (w[0] == 0xe52db004 and w[1] == 0xe28db000 and w[4] == 0xe5933000
                and (w[5] & 0xfffff000) == 0xe5d30000 and w[6] == 0xe28bd000
                and w[7] == 0xe49db004 and w[8] == 0xe12fff1e):
            pair = _decode_movw_movt(w[2], w[3])
            if pair is not None and pair[0] == 3:
                fur_counts.setdefault(pair[1], []).append(w[5] & 0xfff)
    fur_hits = [ptr for ptr, offs in fur_counts.items() if 0 in offs and len(offs) == 3]
    if len(fur_hits) != 1:
        raise FocalMenuInputContractError(f'flash_unit_record: expected 1 pointer global, found {len(fur_hits)}')
    flash_unit_record = fur_hits[0]

    # quick_tiles_build: unique caller of menu_row_child_by_key also calling setp_get, conv_lookup, and input_record_mode.
    qtb_hits = []
    for site in bl_idx.get(menu_row_child_by_key, []):
        push = _scan_back_push(images, site, max_bytes=0x180)
        if push is None:
            continue
        words = _words(images, push, 96)
        has_sg = any(_decode_bl(push + 4 * k, w) == setp_get for k, w in enumerate(words))
        has_cl = any(_decode_bl(push + 4 * k, w) == conv_lookup for k, w in enumerate(words))
        has_irm = any(
            (pair := _decode_movw_movt(words[k], words[k + 1])) is not None and pair[1] == input_record_mode
            for k in range(len(words) - 1)
        )
        if has_sg and has_cl and has_irm:
            qtb_hits.append(push)
    if len(qtb_hits) != 1:
        raise FocalMenuInputContractError(f'quick_tiles_build: expected 1 match, found {len(qtb_hits)}')
    quick_tiles_build = qtb_hits[0]

    # menu_function_button: 1..9 byte mapped through 9-case leaf switch in setp_apply_row and cross-checked elsewhere.
    fn_map_head = (0xe52db004, 0xe28db000, 0xe2400001, 0xe3500008, 0x979ff100)
    mfb_hits = []
    for site in bl_idx.get(conv_lookup, []):
        if not (setp_apply_row <= site < setp_apply_row + 0x10000):
            continue
        w = _words(images, site - 32, 9)
        ld = _decode_ldr_pc(site - 32, w[0])
        if (ld is not None and ld[0] == 3 and (w[1] & 0xfffff000) == 0xe5d30000
                and (w[2] >> 24) == 0xeb and w[3] == 0xe1a06000 and w[4] == 0xe3a03001
                and w[5] == 0xe3a02000 and w[6] == 0xe1a01005 and _mov_r0_imm(w[7]) is not None):
            fn_map = _decode_bl(site - 24, w[2])
            if fn_map is not None and _words(images, fn_map, 5) == fn_map_head:
                base = _u32(images, ld[1])
                mfb_hits.append((base + (w[1] & 0xfff), fn_map, _mov_r0_imm(w[7])))
    if len(mfb_hits) != 1:
        raise FocalMenuInputContractError(
            f'menu_function_button: expected 1 setp_apply_row case, found {len(mfb_hits)}')
    menu_function_button, fn_map, fn_button_property = mfb_hits[0]

    # Cross-check setp_effective_get case calls the same fn_map and reads the same byte + property.
    eff_matches = 0
    for site in bl_idx.get(fn_map, []):
        if site < setp_apply_row + 0x8000:
            continue
        w = _words(images, site - 8, 9)
        ld = _decode_ldr_pc(site - 8, w[0])
        if (ld is not None and ld[0] == 3 and (w[1] & 0xfffff000) == 0xe5d30000
                and _u32(images, ld[1]) + (w[1] & 0xfff) == menu_function_button
                and w[3] == 0xe3a01000 and _decode_bl(site + 8, w[4]) == setp_get
                and w[5] == 0xe3a03000 and w[6] == 0xe3a02001 and w[7] == 0xe1a01000
                and _mov_r0_imm(w[8]) == fn_button_property):
            eff_matches += 1
    if eff_matches != 1:
        raise FocalMenuInputContractError(
            f'menu_function_button: expected 1 setp_effective_get cross-check, found {eff_matches}')

    return (
        {
            'pixel_size_rows': pixel_size_rows,
            'menu_row_resource': menu_row_resource,
            'menu_row_child_by_key': menu_row_child_by_key,
            'menu_value_resource': menu_value_resource,
            'menu_value_hidden': menu_value_hidden,
            'flash_unit_record': flash_unit_record,
            'quick_tiles_build': quick_tiles_build,
            'menu_function_button': menu_function_button,
        },
        {'fn_button_property': fn_button_property},
    )


# -- Group 3: Apply, publish & REC parameter push ---------------------------

def _locate_apply_and_publish(images, bl_idx):
    # ui_exe_record: stores command halfword at [ip, #0x4b0]..[ip, #0x4c0].
    exe_pat = struct.pack('<4I', 0xe92d48f0, 0xe28db014, 0xe24dd010, 0xe59b5004)
    exe_hits = []
    for addr in _find_exact_bytes(images, exe_pat):
        if addr % 4 != 0:
            continue
        w = _words(images, addr, 11)
        if (w[5] == 0xe28cee4b and w[6] == 0xe1ce00b0 and w[7] == 0xe58c14b4
                and w[8] == 0xe58c24b8 and w[9] == 0xe58c34bc and w[10] == 0xe58c54c0):
            exe_hits.append(addr)
    if len(exe_hits) != 1:
        raise FocalMenuInputContractError(f'ui_exe_record: expected 1 match, found {len(exe_hits)}')
    ui_exe_record = exe_hits[0]

    # menu_setparam: 20-byte wrapper around menu_setparam_body calling ui_exe_record(CMD, prop, row, flags, a4).
    ms_body_hits = []
    for site in bl_idx.get(ui_exe_record, []):
        prev = _words(images, site - 20, 5)
        if (prev[0] == 0xe58d7000 and prev[1] == 0xe1a03006 and prev[2] == 0xe1a02005
                and prev[3] == 0xe1a01004 and (prev[4] & 0xfffff000) == 0xe3a00000):
            push = _scan_back_push(images, site, 0xe92d4ff0, 0x100)
            if push is not None:
                ms_body_hits.append((push, prev[4] & 0xff))
    if len(ms_body_hits) != 1:
        raise FocalMenuInputContractError(
            f'menu_setparam: expected 1 body caller of ui_exe_record, found {len(ms_body_hits)}')
    ms_body, ui_exe_setparam_cmd = ms_body_hits[0]

    ms_wrappers = []
    for site in bl_idx.get(ms_body, []):
        w = _words(images, site - 12, 5)
        if w[0] == 0xe92d4800 and w[1] == 0xe28db004 and w[2] == 0xe3a03000 and w[4] == 0xe8bd8800:
            ms_wrappers.append(site - 12)
    if len(ms_wrappers) != 1:
        raise FocalMenuInputContractError(f'menu_setparam: expected 1 wrapper, found {len(ms_wrappers)}')
    menu_setparam = ms_wrappers[0]

    # ui_setp_publish_after_apply: compares setparam snapshot and sends event 0x01090000 / 0x8029.
    pub_hits = []
    for addr in _find_exact_bytes(images, struct.pack('<2I', 0xe3a00000, 0xe3400109)):
        if addr % 4 != 0:
            continue
        w_after = _words(images, addr, 5)
        if (w_after[2] >> 24) == 0xeb and w_after[3] == 0xe1a01000 and w_after[4] == 0xe3080029:
            w_before = _words(images, addr - 24, 6)
            if w_before[:3] == (0xe4d30001, 0xe4d21001, 0xe1500001):
                push = _scan_back_push(images, addr, 0xe92d4800, 0x80)
                if push is not None:
                    pub_hits.append(push)
    if len(pub_hits) != 1:
        raise FocalMenuInputContractError(
            f'ui_setp_publish_after_apply: expected 1 match, found {len(pub_hits)}')
    ui_setp_publish_after_apply = pub_hits[0]

    # rec_setparam + rec_setparam_blocked.
    rs_str = _find_cstring(images, '>> rec_setparam(0x%04X)\r\n')
    if len(rs_str) != 1:
        raise FocalMenuInputContractError(
            f'rec_setparam: expected 1 log string, found {len(rs_str)}')
    rs_refs = focal_xpp.movw_movt_sites(images, rs_str[0])
    if len(rs_refs) != 1:
        raise FocalMenuInputContractError(
            f'rec_setparam: expected 1 log string reference, found {len(rs_refs)}')
    rec_setparam = _scan_back_push(images, rs_refs[0][0], 0xe92d4810, 0x400)
    if rec_setparam is None:
        raise FocalMenuInputContractError('rec_setparam: enclosing push {r4, fp, lr} not found')

    rsb_hits = set()
    for site in bl_idx.get(rec_setparam, []):
        w = _words(images, site - 12, 6)
        if ((w[0] >> 24) == 0xeb and w[1] == 0xe3500000 and (w[2] >> 24) == 0x1a
                and w[4] == 0xe3a00002 and w[5] == 0xe8bd8800):
            cand = _decode_bl(site - 12, w[0])
            if cand is not None and _u32(images, cand) == 0xe52db004 and 0 < rec_setparam - cand < 0x400:
                rsb_hits.add(cand)
    if len(rsb_hits) != 1:
        raise FocalMenuInputContractError(
            f'rec_setparam_blocked: expected 1 preceding predicate, found {len(rsb_hits)}')
    rec_setparam_blocked = next(iter(rsb_hits))

    return (
        {
            'ui_exe_record': ui_exe_record,
            'menu_setparam': menu_setparam,
            'ui_setp_publish_after_apply': ui_setp_publish_after_apply,
            'rec_setparam': rec_setparam,
            'rec_setparam_blocked': rec_setparam_blocked,
        },
        {'ui_exe_setparam_cmd': ui_exe_setparam_cmd},
    )


# -- Group 4: User activity & idle timers -----------------------------------

def _locate_timers(images, bl_idx, anchors):
    setp_get = anchors['setp_get']

    act_hits = []
    for site in bl_idx.get(setp_get, []):
        after = _words(images, site + 4, 3)
        if after == (0xe6ef0070, 0xe3500004, 0x979ff100):
            push = _scan_back_push(images, site, 0xe92d4800, 0x80)
            if push is not None and _u32(images, push + 4) == 0xe28db004:
                clr = _decode_bl(push + 8, _u32(images, push + 8))
                if clr is not None and _u32(images, clr + 8) == 0xe3a00003:
                    prop = _imm_arg(_u32(images, site - 4))
                    if prop is not None:
                        act_hits.append((push, prop))
    if len(act_hits) != 1:
        raise FocalMenuInputContractError(
            f'ui_activity_reset: expected 1 timer-3 activity switch, found {len(act_hits)}')
    ui_activity_reset, auto_power_off_property = act_hits[0]

    idle_pat = struct.pack('<3I', 0xe2433003, 0xe3530003, 0x979ff103)
    idle_hits = []
    for addr in _find_exact_bytes(images, idle_pat):
        if addr % 4 != 0:
            continue
        entry_addr = addr - 0x10
        w = _words(images, entry_addr, 4)
        if w[0] == 0xe92d4800 and w[1] == 0xe28db004 and _decode_ldr_pc(entry_addr + 8, w[2]) is not None:
            case0 = _u32(images, addr + 16)
            cw = _words(images, case0, 4)
            if (cw[0] >> 24) == 0xeb and cw[1] == 0xe2400002 and cw[2] == 0xe31000fd:
                idle_hits.append(entry_addr)
    if len(idle_hits) != 1:
        raise FocalMenuInputContractError(
            f'ui_idle_timer_rearm: expected 1 match, found {len(idle_hits)}')
    ui_idle_timer_rearm = idle_hits[0]

    return (
        {
            'ui_activity_reset': ui_activity_reset,
            'ui_idle_timer_rearm': ui_idle_timer_rearm,
        },
        {'auto_power_off_property': auto_power_off_property},
    )


# -- Group 5: AF-entry gate & S1-lock release -------------------------------

def _locate_af_entry(images, bl_idx, symbols, anchors):
    input_record_mode = symbols['input_record_mode']
    setp_get = anchors['setp_get']

    # Cross-check S1LockKeepDone byte from `$INFO_REC bS1LockKeepDone` log routine.
    s1_str = _find_cstring(images, '\t$INFO_REC bS1LockKeepDone %x->%x\r\n')
    if len(s1_str) != 1:
        raise FocalMenuInputContractError(
            f'ui_s1_lock_keep_release: expected 1 bS1LockKeepDone string, found {len(s1_str)}')
    s1_str_refs = focal_xpp.movw_movt_sites(images, s1_str[0])
    if len(s1_str_refs) != 1:
        raise FocalMenuInputContractError(
            f'ui_s1_lock_keep_release: expected 1 bS1LockKeepDone string ref, found {len(s1_str_refs)}')
    ref_at = s1_str_refs[0][0]
    ld_log = _decode_ldr_pc(ref_at - 8, _u32(images, ref_at - 8))
    w_log = _u32(images, ref_at - 4)
    if ld_log is None or (w_log & 0xfffff000) != 0xe5d33000:
        raise FocalMenuInputContractError('ui_s1_lock_keep_release: unexpected bS1LockKeepDone log read')
    s1_lock_byte = _u32(images, ld_log[1]) + (w_log & 0xfff)

    s1_pat = struct.pack('<4I', 0xe3130003, 0x012fff1e, 0xe92d4800, 0xe28db004)
    s1_hits = []
    for addr in _find_exact_bytes(images, s1_pat):
        if addr % 4 != 0:
            continue
        cand = addr - 8
        w = _words(images, cand, 24)
        ld = _decode_ldr_pc(cand, w[0])
        if (ld is not None and (w[1] & 0xfffff000) == 0xe5d33000
                and _u32(images, ld[1]) + (w[1] & 0xfff) == s1_lock_byte
                and 0xe3003101 in w and 0xe340020d in w):
            s1_hits.append(cand)
    if len(s1_hits) != 1:
        raise FocalMenuInputContractError(
            f'ui_s1_lock_keep_release: expected 1 match, found {len(s1_hits)}')
    ui_s1_lock_keep_release = s1_hits[0]

    af_hits = []
    for site in bl_idx.get(ui_s1_lock_keep_release, []):
        w_pre = _words(images, site - 8, 2)
        if w_pre[0] != 0xe3a00000 or (w_pre[1] >> 24) != 0xeb:
            continue
        cancel = _decode_bl(site - 4, w_pre[1])
        if cancel is None or _u32(images, cancel) != 0xe92d4810 or _u32(images, cancel + 0x40) != 0xe3a00681:
            continue
        gbase = site - 0x70
        gw = _words(images, gbase, 26)
        cnt_addr = None
        for k in range(len(gw) - 5):
            ld = _decode_ldr_pc(gbase + 4 * k, gw[k])
            if (ld is not None and ld[0] == 3 and (gw[k + 1] & 0xfffff000) == 0xe5933000
                    and gw[k + 2] == 0xe3530000 and gw[k + 4] == 0xe3530001):
                cnt_addr = _u32(images, ld[1]) + (gw[k + 1] & 0xfff)
                break
        flag_addr = None
        rec_mode_val = None
        for k in range(len(gw) - 4):
            pair = _decode_movw_movt(gw[k], gw[k + 1])
            if pair is not None and pair[0] == 3 and pair[1] == input_record_mode:
                if (gw[k + 2] & 0xfffff000) == 0xe5d33000:
                    off = gw[k + 2] & 0xfff
                    if off != 0 and gw[k + 3] == 0xe3530001:
                        flag_addr = pair[1] + off
                    elif off == 0 and (gw[k + 3] & 0xfffff000) == 0xe3530000:
                        rec_mode_val = gw[k + 3] & 0xff
        pcshoot_prop = None
        for k in range(1, len(gw)):
            if _decode_bl(gbase + 4 * k, gw[k]) == setp_get:
                pcshoot_prop = _imm_arg(gw[k - 1])
                if pcshoot_prop is not None:
                    break
        if cnt_addr is not None and flag_addr is not None and rec_mode_val is not None and pcshoot_prop is not None:
            af_hits.append((cancel, flag_addr, cnt_addr, rec_mode_val, pcshoot_prop))
    if len(af_hits) != 1:
        raise FocalMenuInputContractError(f'ui_af_api_cancel: expected 1 MENU AF-gate site, found {len(af_hits)}')
    ui_af_api_cancel, ui_af_gate_flag, ui_af_gate_count, af_gate_record_mode, pcshoot_property = af_hits[0]

    return (
        {
            'ui_s1_lock_keep_release': ui_s1_lock_keep_release,
            'ui_af_api_cancel': ui_af_api_cancel,
            'ui_af_gate_flag': ui_af_gate_flag,
            'ui_af_gate_count': ui_af_gate_count,
        },
        {
            'af_gate_record_mode': af_gate_record_mode,
            'pcshoot_property': pcshoot_property,
        },
    )


# -- Group 6: Touch panel dispatch & calendar -------------------------------

def _locate_touch_and_calendar(images, bl_idx):
    # touch_panel_dispatch_record: via `touchPanel` task creator -> task body -> unique contact-record dispatcher.
    tp_str = _find_cstring(images, 'touchPanel')
    if len(tp_str) != 1:
        raise FocalMenuInputContractError(f'touch_panel_dispatch_record: expected 1 "touchPanel" string, found {len(tp_str)}')
    tp_refs = focal_xpp.movw_movt_sites(images, tp_str[0])
    if len(tp_refs) != 1:
        raise FocalMenuInputContractError(f'touch_panel_dispatch_record: expected 1 task ref, found {len(tp_refs)}')

    task_body = None
    ref_site = tp_refs[0][0]
    for off in range(8, 0x38, 4):
        pair = _decode_movw_movt(_u32(images, ref_site + off), _u32(images, ref_site + off + 4))
        if pair is not None and pair[0] == 3 and _u32(images, ref_site + off + 8) == 0xe50b3010:
            task_body = pair[1]
            break
    if task_body is None:
        raise FocalMenuInputContractError('touch_panel_dispatch_record: touchPanel task entry not found')

    tp_disp_hits = set()
    for off in range(0, 0x1000, 4):
        target = _decode_bl(task_body + off, _u32(images, task_body + off))
        if target is None:
            continue
        try:
            tw = _words(images, target, 8)
        except FocalMenuInputContractError:
            continue
        if (tw[:4] == (0xe92d4830, 0xe28db00c, 0xe5d02000, 0xe3520000)
                and (tw[4] >> 24) == 0x1a and tw[5:8] == (0xe5d0200c, 0xe3520000, 0x08bd8830)):
            tp_disp_hits.add(target)
    if len(tp_disp_hits) != 1:
        raise FocalMenuInputContractError(
            f'touch_panel_dispatch_record: expected 1 dispatcher callee, found {len(tp_disp_hits)}')
    touch_panel_dispatch_record = next(iter(tp_disp_hits))

    # calendar_read: 16-byte wrapper triplet (calendar_read, raw_a, raw_b) calling calendar_read_selected.
    cal_pat = struct.pack('<3I', 0xe92d4830, 0xe28db00c, 0xe1a04000)
    cal_hits = []
    for addr in _find_exact_bytes(images, cal_pat):
        if addr % 4 != 0:
            continue
        w = _words(images, addr, 12)
        if ((w[3] >> 24) == 0xeb and w[4] == 0xe3500001 and w[5] == 0x0a000002
                and w[6] == 0xe1a00004 and (w[7] >> 24) == 0xeb and w[8] == 0xe8bd8830
                and w[9] == 0xe1a00004 and (w[10] >> 24) == 0xeb and w[11] == 0xe8bd8830):
            fn_a = _decode_bl(addr + 28, w[7])
            fn_b = _decode_bl(addr + 40, w[10])
            for site in bl_idx.get(addr, []):
                wrap = site - 8
                if (_wrapper16_callee(images, wrap) == addr
                        and _wrapper16_callee(images, wrap + 0x10) == fn_a
                        and _wrapper16_callee(images, wrap + 0x20) == fn_b):
                    cal_hits.append(wrap)
    if len(cal_hits) != 1:
        raise FocalMenuInputContractError(f'calendar_read: expected 1 wrapper triplet, found {len(cal_hits)}')
    calendar_read = cal_hits[0]

    return {
        'touch_panel_dispatch_record': touch_panel_dispatch_record,
        'calendar_read': calendar_read,
    }


def locate_images(images):
    """Run all six structural locators on a list of mapped `Image` objects."""
    bl_idx = focal_xpp.bl_index(images)
    symbols = {}
    constants = {}

    s1, anchors = _locate_core_settings_and_strings(images, bl_idx)
    symbols.update(s1)

    s2, c2 = _locate_menu_model_and_quick(images, bl_idx, symbols, anchors)
    symbols.update(s2)
    constants.update(c2)

    s3, c3 = _locate_apply_and_publish(images, bl_idx)
    symbols.update(s3)
    constants.update(c3)

    s4, c4 = _locate_timers(images, bl_idx, anchors)
    symbols.update(s4)
    constants.update(c4)

    s5, c5 = _locate_af_entry(images, bl_idx, symbols, anchors)
    symbols.update(s5)
    constants.update(c5)

    symbols.update(_locate_touch_and_calendar(images, bl_idx))

    missing = [name for name in EXPECTED_SYMBOLS if name not in symbols]
    extra = [name for name in symbols if name not in EXPECTED_SYMBOLS]
    if missing or extra:
        raise FocalMenuInputContractError(f'symbol set mismatch: missing={missing}, extra={extra}')
    forbidden = [name for name in EXCLUDED_SYMBOLS if name in symbols]
    if forbidden:
        raise FocalMenuInputContractError(f'excluded symbols present: {forbidden}')

    return {
        'schema': 1,
        'locator': LOCATOR,
        'evidence': 'static mapped A32 bytes only; runtime menu, apply, touch and AF behavior are unchecked',
        'symbols': {name: symbols[name] for name in EXPECTED_SYMBOLS},
        'constants': constants,
    }


def cross_check_catalog(entry, constants):
    """Read-only cross-check of recovered constants against generated firmware catalogs."""
    from tools import catalog_records

    catalog_dir = catalog_records.firmware_directory(entry['id'])
    result = {}

    setp_path = catalog_dir / 'ui-setting-names.generated.json'
    if setp_path.is_file():
        setp_doc = json.loads(setp_path.read_text())
        names = setp_doc.get('ui_setting_names', {})
        checks = {
            'fn_button_property': ('UI_SETP_INF_SET_LEFT1', constants['fn_button_property']),
            'auto_power_off_property': ('UI_SETP_AUTO_POWER_OFF', constants['auto_power_off_property']),
            'pcshoot_property': ('UI_SETP_PCSHOOT_MODE', constants['pcshoot_property']),
        }
        for const_key, (catalog_key, located_value) in checks.items():
            catalog_value = names.get(catalog_key)
            if catalog_value != located_value:
                raise FocalMenuInputContractError(
                    f'{const_key}: located {located_value:#x}, catalog {catalog_key}={catalog_value}')
        result['ui_setting_names'] = {k: names[k] for k in CATALOG_SETTING_NAMES if k in names}

    ctrl_path = catalog_dir / 'control-ids.generated.json'
    if ctrl_path.is_file():
        ctrl_doc = json.loads(ctrl_path.read_text())
        debug_keys = {row['name']: row['event'] for row in ctrl_doc.get('debug_keys', [])}
        result['control_debug_keys'] = {k: debug_keys[k] for k in CATALOG_CONTROL_KEYS if k in debug_keys}

    return result


def locate(firmware_id):
    """Load verified mapped images for `firmware_id`, locate all 28 symbols, and cross-check catalogs."""
    entry, images = load_images(firmware_id)
    report = locate_images(images)
    report['catalog_crosscheck'] = cross_check_catalog(entry, report['constants'])
    report.update(
        firmware_id=entry['id'],
        firmware_sha256=entry['source']['sha256'],
    )
    return report


def verify_oracle(firmware_id=ORACLE):
    """Cross-check all 28 located symbols against the reviewed target JSON on the oracle."""
    report = locate(firmware_id)
    target = json.loads((registry.ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
    target_syms = {k: int(v, 0) for k, v in target.get('symbols', {}).items()}
    mismatches = {}
    for name, addr in report['symbols'].items():
        if target_syms.get(name) != addr:
            expected = target_syms.get(name)
            mismatches[name] = {
                'expected': hex(expected) if expected is not None else None,
                'located': hex(addr),
            }
    if mismatches:
        raise FocalMenuInputContractError(f'{firmware_id} oracle mismatches: {mismatches}')
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware')
    parser.add_argument('--out', type=Path, default=None)
    args = parser.parse_args(argv)
    report = locate(args.firmware)
    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + '\n')
        print(json.dumps({
            'report': str(args.out),
            'firmware_id': report['firmware_id'],
            'symbols': len(report['symbols']),
            'constants': report['constants'],
        }))
    else:
        print(json.dumps(report, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
