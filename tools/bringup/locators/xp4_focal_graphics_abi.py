"""Locate the X-Processor 4 Focal graphics ABI structurally from mapped A32 bytes.

    python -m tools.bringup.locators.xp4_focal_graphics_abi xt4-212 --out REPORT.json

Derives all six Focal graphics ABI groups directly from verified mapped images
without hardcoded firmware addresses:
  1. Export tables (EGL, GLES, OpenVG) via tools.bringup.focal_xpp.
  2. GL internals (xpp_gl_texture_lookup, xpp_texture_tiled_4x4_lookup,
     xpp_gl_current_context, GL singleton).
  3. VGLIB OSD pass, EGL lock/unlock, frame-ack callbacks, and display present.
  4. Native pixmap surface & allocation override (lib/xpp-gl-session).
  5. Native timing (dispatch_delay_request, dispatch_get_milliseconds).
  6. Native font overlay (overlay bank 0: focal_font_rasterize,
     ov48b_configure_font, ov48b_get_text_metrics,
     overlay_font_object_get_option, focal_font_active_handle, focal_font_colors).

Static inspection only; nothing executes firmware, and a located address is
not an observed runtime behavior.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

from tools import firmware_lz
from tools import firmware_registry as registry, stock_facts
from tools.bringup import focal_xpp
from tools.bringup.focal_xpp import GraphicsContractError, Image, read

PROCESSOR = 'X-Processor 4'
LOCATOR = 'xp4_focal_graphics_abi'

TEXTURE_LOOKUP_SIZE = 0x54
TEXTURE_LOOKUP_SHA256 = '0acbbae035fac2c0d86703a2736a905d12f9322acb0a592482774f331a0abc98'

TILED_4X4_BYTES = bytes.fromhex(
    '00000000010000000400000005000000'
    '02000000030000000600000007000000'
    '08000000090000000c0000000d000000'
    '0a0000000b0000000e0000000f000000'
)
TILED_4X4_SHA256 = '5a36e69b60e4d530bd1555ea6ea7c30c8cf9524654354e5f334a10bc97369d5a'

REQUIRED_EGL_EXPORTS = (
    'eglGetError',
    'eglGetProcAddress',
    'eglCopyBuffers',
    'eglCreatePixmapSurface',
    'eglMakeCurrent',
    'eglGetDisplay',
    'eglInitialize',
    'eglQueryAPI',
    'eglBindAPI',
    'eglChooseConfig',
    'eglCreateContext',
    'eglDestroyContext',
    'eglDestroySurface',
    'eglGetCurrentContext',
    'eglGetCurrentDisplay',
    'eglGetCurrentSurface',
)


def _u32(images, address):
    return struct.unpack('<I', read(images, address, 4))[0]


def _is_executable(images, address):
    if address & 3:
        return False
    return any(im.executable and im.address <= address and address + 4 <= im.address + len(im.data)
               for im in images)


def _decode_bl(site, word):
    if (word >> 24) != 0xeb:
        return None
    disp = ((word & 0xffffff) ^ 0x800000) - 0x800000
    return site + 8 + disp * 4


def _decode_b(site, word):
    if (word >> 24) != 0xea:
        return None
    disp = ((word & 0xffffff) ^ 0x800000) - 0x800000
    return site + 8 + disp * 4


def _imm16(word):
    return ((word >> 4) & 0xf000) | (word & 0xfff)


def _decode_movw_movt(w0, w1):
    """Return (register, value) for unconditional A32 movw/movt pair, else None."""
    if (w0 & 0xfff00000) != 0xe3000000 or (w1 & 0xfff00000) != 0xe3400000:
        return None
    reg = (w0 >> 12) & 0xf
    if ((w1 >> 12) & 0xf) != reg:
        return None
    return reg, _imm16(w0) | (_imm16(w1) << 16)


def _find_bl_sites(images, target):
    sites = []
    for im in images:
        if not im.executable:
            continue
        limit = len(im.data) // 4 * 4
        for idx, (word,) in enumerate(struct.iter_unpack('<I', im.data[:limit])):
            site = im.address + idx * 4
            if _decode_bl(site, word) == target:
                sites.append(site)
    return sites


def _find_exact_bytes(images, needle):
    hits = []
    for im in images:
        off = 0
        while (off := im.data.find(needle, off)) >= 0:
            hits.append(im.address + off)
            off += 1
    return hits


def _scan_back_for_push_lr(images, address, max_bytes=0x300):
    for back in range(0, max_bytes, 4):
        cand = address - back
        try:
            word = _u32(images, cand)
        except GraphicsContractError:
            break
        if (word & 0xffff4000) == 0xe92d4000:
            return cand
    return None


def _bank0_mapped(entry, images):
    """Whether a mapped unit already holds overlay bank 0, whatever the unit is named."""
    lm_path = stock_facts.firmware_file(entry, 'update-load-map.json')
    if not lm_path.is_file():
        return False
    banks = [b for b in json.loads(lm_path.read_text())['facts']['load_map']['value'].get('overlay_banks', [])
             if b.get('id') == 0]
    if len(banks) != 1:
        return False
    start, size = banks[0]['address'], banks[0]['size']
    return any(i.address <= start and start + size <= i.address + len(i.data) for i in images)


def _load_overlay_bank0(entry):
    """Load verified overlay bank 0 from update-load-map.json when overlay48b is not registered."""
    lm_path = stock_facts.firmware_file(entry, 'update-load-map.json')
    if not lm_path.is_file():
        raise GraphicsContractError(f'{entry["id"]}: missing overlay48b unit and {lm_path.name}')
    lm = json.loads(lm_path.read_text())['facts']['load_map']['value']
    units = [u for u in lm.get('units', []) if u.get('id') == 7]
    banks = [b for b in lm.get('overlay_banks', []) if b.get('id') == 0]
    if len(units) != 1 or len(banks) != 1:
        raise GraphicsContractError(f'{entry["id"]}: ambiguous unit 7 or bank 0 in update-load-map.json')
    unit7, bank0 = units[0], banks[0]
    raw = registry.source_path(entry).read_bytes()
    if hashlib.sha256(raw).hexdigest() != entry['source']['sha256']:
        raise GraphicsContractError(f'{entry["id"]}: DAT identity differs')
    inverted = registry.invert(raw)
    unit7_data, _ = firmware_lz.decompress(inverted[unit7['source']['dat_offset']:])
    if hashlib.sha256(unit7_data).hexdigest() != unit7['source']['sha256']:
        raise GraphicsContractError(f'{entry["id"]}: decoded unit 7 sha256 differs from update-load-map.json')
    bank0_data = unit7_data[:bank0['size']]
    if len(bank0_data) != bank0['size'] or hashlib.sha256(bank0_data).hexdigest() != bank0['sha256']:
        raise GraphicsContractError(f'{entry["id"]}: overlay bank 0 sha256 differs from update-load-map.json')
    return Image('overlay-bank-0', bank0['address'], bank0_data, True)


def load_images(firmware_id):
    """Load verified mapped resident images and overlay bank 0 for an X-Processor 4 firmware."""
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != PROCESSOR:
        raise GraphicsContractError(f'{firmware_id}: requires an {PROCESSOR} target')
    if registry.file_sha256(registry.source_path(entry)) != entry['source']['sha256']:
        raise GraphicsContractError(f'{firmware_id}: DAT identity differs')
    images = []
    units = registry.unit_names(entry)
    for unit in units:
        for row in registry.mapped_manifest(entry, unit=unit)['sections']:
            body = (registry.ROOT / row['file']).read_bytes()
            if len(body) != row['size'] or hashlib.sha256(body).hexdigest() != row['sha256']:
                raise GraphicsContractError(f'{row["name"]}: mapped image identity differs')
            images.append(Image(row['name'], row['address'], body, row.get('executable', True)))
    if not _bank0_mapped(entry, images):
        images.append(_load_overlay_bank0(entry))
    return entry, images


# -- Group 1: Export tables -------------------------------------------------

def _locate_exports(images):
    inspected = focal_xpp.inspect(images)
    egl = {row['name']: row['address'] for row in inspected['tables']['egl']['entries']}
    gles = {row['name']: row['address'] for row in inspected['tables']['gles']['entries']}
    openvg = {row['name']: row['address'] for row in inspected['tables']['openvg']['entries']}
    missing = [name for name in REQUIRED_EGL_EXPORTS if name not in egl]
    if missing:
        raise GraphicsContractError(f'Missing required EGL exports: {", ".join(missing)}')
    if 'glGetError' not in gles:
        raise GraphicsContractError('Missing required GLES export: glGetError')
    return inspected['tables'], egl, gles, openvg


# -- Group 2: GL internals --------------------------------------------------

def _locate_gl_internals(images, gles):
    # xpp_texture_tiled_4x4_lookup: unique 64-byte permutation table.
    tiled_hits = [addr for addr in _find_exact_bytes(images, TILED_4X4_BYTES) if addr % 4 == 0]
    if len(tiled_hits) != 1:
        raise GraphicsContractError(f'xpp_texture_tiled_4x4_lookup: expected 1 hit, found {len(tiled_hits)}')
    tiled_addr = tiled_hits[0]

    # xpp_gl_texture_lookup: position-independent 0x54-byte routine matching the X-T20 twin hash.
    tex_addr = None
    for im in images:
        if not im.executable:
            continue
        # First two words of xpp_gl_texture_lookup are movw/movt r3, #0xcccccccd (mod 20 reciprocal).
        anchor = bytes.fromhex('cd3c0ce3cc3c4ce3')
        off = 0
        while (off := im.data.find(anchor, off)) >= 0:
            if off % 4 == 0 and off + TEXTURE_LOOKUP_SIZE <= len(im.data):
                if hashlib.sha256(im.data[off:off + TEXTURE_LOOKUP_SIZE]).hexdigest() == TEXTURE_LOOKUP_SHA256:
                    if tex_addr is not None:
                        raise GraphicsContractError('xpp_gl_texture_lookup: multiple matching routines')
                    tex_addr = im.address + off
            off += 4 - (off % 4)
    if tex_addr is None:
        raise GraphicsContractError('xpp_gl_texture_lookup: no matching 0x54-byte routine')

    # xpp_gl_current_context: glGetError (+4) calls a thunk that branches unconditionally to it.
    gl_get_error = gles['glGetError']
    if _u32(images, gl_get_error) != 0xe92d4008:  # push {r3, lr}
        raise GraphicsContractError(f'glGetError {gl_get_error:#010x}: unexpected prologue')
    thunk = _decode_bl(gl_get_error + 4, _u32(images, gl_get_error + 4))
    if thunk is None:
        raise GraphicsContractError(f'glGetError {gl_get_error:#010x}: +4 is not a BL to context thunk')
    ctx_addr = _decode_b(thunk, _u32(images, thunk))
    if ctx_addr is None or not _is_executable(images, ctx_addr):
        raise GraphicsContractError(f'glGetError context thunk {thunk:#010x}: not a branch to code')
    if _u32(images, ctx_addr) != 0xe92d4070:  # push {r4, r5, r6, lr}
        raise GraphicsContractError(f'xpp_gl_current_context {ctx_addr:#010x}: unexpected prologue')
    # Verify singleton store (+0x48..+0x4c movw/movt r3, singleton; +0x5c str r6, [r3]; +0x6c str r4, [r3, #0x18])
    pair = _decode_movw_movt(_u32(images, ctx_addr + 0x48), _u32(images, ctx_addr + 0x4c))
    if pair is None or pair[0] != 3 or _u32(images, ctx_addr + 0x6c) != 0xe5834018:
        raise GraphicsContractError(f'xpp_gl_current_context {ctx_addr:#010x}: missing singleton +0x18 contract')
    gl_singleton = pair[1]

    return {
        'symbols': {
            'xpp_gl_texture_lookup': tex_addr,
            'xpp_texture_tiled_4x4_lookup': tiled_addr,
            'xpp_gl_current_context': ctx_addr,
            'xpp_gl_context_singleton': gl_singleton,
        },
        'byte_regions': {
            'xpp_gl_texture_lookup': {
                'address': tex_addr,
                'size': TEXTURE_LOOKUP_SIZE,
                'sha256': TEXTURE_LOOKUP_SHA256,
            },
            'xpp_texture_tiled_4x4_lookup': {
                'address': tiled_addr,
                'size': len(TILED_4X4_BYTES),
                'sha256': TILED_4X4_SHA256,
            },
        },
    }


# -- Group 3: VGLIB OSD pass, lock/unlock, frame-ack, display present -------

def _locate_vglib_osd(images, egl):
    ecb_sites = _find_bl_sites(images, egl['eglCopyBuffers'])
    if len(ecb_sites) != 1:
        raise GraphicsContractError(f'BL eglCopyBuffers: expected 1 site, found {len(ecb_sites)}')
    copy_call_site = ecb_sites[0]

    vg_render_frame = _scan_back_for_push_lr(images, copy_call_site, 0x100)
    if vg_render_frame is None or _u32(images, vg_render_frame) != 0xe92d4bf0:
        raise GraphicsContractError(f'vg_render_frame around {copy_call_site:#010x}: missing push {{r4-r9, fp, lr}}')

    # Check copy site context: ldr r0, [r3, #0x74] at -4; movw/movt r3, vglib_state at -0x14/-0x10
    if _u32(images, copy_call_site - 4) != 0xe5930074:
        raise GraphicsContractError(f'BL eglCopyBuffers {copy_call_site:#010x}: expected ldr r0, [r3, #0x74]')
    state_pair = _decode_movw_movt(_u32(images, copy_call_site - 0x14), _u32(images, copy_call_site - 0x10))
    if state_pair is None or state_pair[0] != 3:
        raise GraphicsContractError(f'vg_render_frame {vg_render_frame:#010x}: missing VGLIB state movw/movt')
    vglib_state = state_pair[1]
    vglib_egl_display = vglib_state + 0x74
    vglib_egl_configuration = vglib_state + 0x7c
    vg_draw_result = vglib_state + 0x15c
    vglib_current_output_descriptor = vglib_state + 0x164

    # Inside vg_render_frame: movw/movt r0, vg_draw_object at +0x68 (copy_call_site - 0x30)
    draw_obj_site = copy_call_site - 0x30
    draw_obj_pair = _decode_movw_movt(_u32(images, draw_obj_site), _u32(images, draw_obj_site + 4))
    if draw_obj_pair is None or draw_obj_pair[0] != 0 or not _is_executable(images, draw_obj_pair[1]):
        raise GraphicsContractError(f'vg_render_frame {vg_render_frame:#010x}: missing vg_draw_object movw/movt r0')
    vg_draw_object = draw_obj_pair[1]
    if _u32(images, copy_call_site + 0x4c) != 0xe593015c:  # ldr r0, [r3, #0x15c]
        raise GraphicsContractError(f'vg_render_frame {vg_render_frame:#010x}: missing vg_draw_result return read')

    # Find callers of vg_render_frame -> unique pass function containing 0xfefe wait and osd_present_display
    render_callers = _find_bl_sites(images, vg_render_frame)
    if not render_callers:
        raise GraphicsContractError(f'vg_render_frame {vg_render_frame:#010x}: no BL callers')

    osd_present_candidates = set()
    pass_unlock_sites = []
    commit_cb_sites = []
    sched_fn = None
    rtos_flag_wait = None

    # First, find the VGLIB pass block: contains BL vg_render_frame followed by BL osd_present_display,
    # then movw/movt r3, vglib_schedule_frame_ack_callback; str r3, [r1, #0x130]!; ... movw r0, #0xfefe; bl rtos_flag_wait; ... bl unlock
    pass_fns = {_scan_back_for_push_lr(images, s, 0x600) for s in render_callers}
    pass_fns.discard(None)
    if len(pass_fns) != 1:
        raise GraphicsContractError(f'vg_render_frame callers: expected 1 enclosing pass function, found {len(pass_fns)}')
    pass_fn = pass_fns.pop()

    # Scan pass_fn (up to 0x700 bytes) for the sequence after the last BL vg_render_frame or inline
    for off in range(0, 0x600, 4):
        addr = pass_fn + off
        w0 = _u32(images, addr)
        # Look for str r3, [r1, #0x130]! (0xe5a13130) preceded by movw/movt r3 at -12/-8
        if w0 == 0xe5a13130:
            cb_pair = _decode_movw_movt(_u32(images, addr - 12), _u32(images, addr - 8))
            if cb_pair is not None and cb_pair[0] == 3:
                commit_cb_sites.append(addr - 12)
                sched_fn = cb_pair[1]
            # Verify movw r0, #0xfefe at +0x14 and BL unlock at +0x58
            if _u32(images, addr + 0x14) != 0xe30f0efe:
                raise GraphicsContractError(f'VGLIB pass {pass_fn:#010x}: missing 0xfefe message wait')
            recv = _decode_bl(addr + 0x18, _u32(images, addr + 0x18))
            if recv is None:
                raise GraphicsContractError(f'VGLIB pass {pass_fn:#010x}: missing receive BL after 0xfefe')
            rtos_flag_wait = recv
            unlock_site = addr + 0x58
            unlock_fn = _decode_bl(unlock_site, _u32(images, unlock_site))
            if unlock_fn is None:
                raise GraphicsContractError(f'VGLIB pass {pass_fn:#010x}: missing unlock BL at {unlock_site:#010x}')
            pass_unlock_sites.append((unlock_site, unlock_fn))
        # Also collect osd_present_display candidates: BL immediately after str r*, [sp] and mov r0, r4/0/4/6
        # Specifically right at +0x30 after each BL vg_render_frame!
    if len(commit_cb_sites) != 1 or len(pass_unlock_sites) != 1:
        raise GraphicsContractError(f'VGLIB pass {pass_fn:#010x}: ambiguous commit/unlock sites')
    commit_cb_site = commit_cb_sites[0]
    unlock_call_site, vglib_egl_unlock = pass_unlock_sites[0]

    osd_present_candidates = set()
    for off in range(0x18, 0x600, 4):
        site = pass_fn + off
        target = _decode_bl(site, _u32(images, site))
        if target is None:
            continue
        if (
            _u32(images, site - 0x18) == 0xe593201c
            and (_u32(images, site - 0x14) & 0xffff0ff0) == 0xe6ef0070
            and (_u32(images, site - 0x10) & 0xffff0fff) == 0xe58d0000
            and (_u32(images, site - 0x0c) & 0xfffffffe) == 0xe3a03000
        ):
            osd_present_candidates.add(target)
    if len(osd_present_candidates) != 1:
        raise GraphicsContractError(f'osd_present_display: expected 1 unique target, found {len(osd_present_candidates)}')
    osd_present_display = osd_present_candidates.pop()
    if _u32(images, osd_present_display) != 0xe92d48f0:  # push {r4-r7, fp, lr}
        raise GraphicsContractError(f'osd_present_display {osd_present_display:#010x}: unexpected prologue')

    # Verify vglib_egl_unlock and locate vglib_egl_lock right before it
    if (_u32(images, vglib_egl_unlock) != 0xe92d4800
            or (_u32(images, vglib_egl_unlock + 8) & 0xffffff00) != 0xe3a00000):
        raise GraphicsContractError(f'vglib_egl_unlock {vglib_egl_unlock:#010x}: unexpected body')
    sem_id = _u32(images, vglib_egl_unlock + 8) & 0xff
    vglib_egl_lock = vglib_egl_unlock - 0x1c
    if (_u32(images, vglib_egl_lock) != 0xe92d4800
            or _u32(images, vglib_egl_lock + 8) != 0xe3e01000
            or _u32(images, vglib_egl_lock + 0xc) != (0xe3a00000 | sem_id)):
        raise GraphicsContractError(f'vglib_egl_lock {vglib_egl_lock:#010x}: semaphore {sem_id:#x} mismatch')
    # Verify pass_fn calls vglib_egl_lock at pass_fn + 0xc
    if _decode_bl(pass_fn + 0xc, _u32(images, pass_fn + 0xc)) != vglib_egl_lock:
        raise GraphicsContractError(f'VGLIB pass {pass_fn:#010x}: does not call vglib_egl_lock at +0xc')

    # Inspect vglib_schedule_frame_ack_callback -> disp_output_descriptor_first_byte & vglib_frame_ack_callback
    if (_u32(images, sched_fn) != 0xe92d4800
            or _u32(images, sched_fn + 0x14) != 0xe5930164):
        raise GraphicsContractError(f'vglib_schedule_frame_ack_callback {sched_fn:#010x}: unexpected body')
    sched_state = _decode_movw_movt(_u32(images, sched_fn + 0xc), _u32(images, sched_fn + 0x10))
    if sched_state is None or sched_state[1] != vglib_state:
        raise GraphicsContractError(f'vglib_schedule_frame_ack_callback {sched_fn:#010x}: state mismatch')
    disp_first_byte = _decode_bl(sched_fn + 0x18, _u32(images, sched_fn + 0x18))
    if disp_first_byte is None:
        raise GraphicsContractError(f'vglib_schedule_frame_ack_callback {sched_fn:#010x}: missing descriptor reader BL')
    shown_cb_site = sched_fn + 0x2c
    shown_pair = _decode_movw_movt(_u32(images, shown_cb_site), _u32(images, shown_cb_site + 4))
    if shown_pair is None or shown_pair[0] != 3:
        raise GraphicsContractError(f'vglib_schedule_frame_ack_callback {sched_fn:#010x}: missing frame_ack movw/movt')
    ack_fn = shown_pair[1]

    # Inspect vglib_frame_ack_callback: push {fp, lr}; add fp, sp, #4; movw r1, #0xfefe; mov r0, #task; bl rtos_flag_set; pop
    if (_u32(images, ack_fn) != 0xe92d4800
            or _u32(images, ack_fn + 8) != 0xe30f1efe
            or (_u32(images, ack_fn + 0xc) & 0xffffff00) != 0xe3a00000):
        raise GraphicsContractError(f'vglib_frame_ack_callback {ack_fn:#010x}: unexpected body')
    vglib_task_id = _u32(images, ack_fn + 0xc) & 0xff
    rtos_flag_set = _decode_bl(ack_fn + 0x10, _u32(images, ack_fn + 0x10))
    if rtos_flag_set is None:
        raise GraphicsContractError(f'vglib_frame_ack_callback {ack_fn:#010x}: missing send BL')

    # Locate disp_osd_present_request in [disp_first_byte - 0x1000, disp_first_byte)
    disp_osd_matches = []
    for cand in range(disp_first_byte - 0x1000, disp_first_byte, 4):
        try:
            words = struct.unpack('<18I', read(images, cand, 72))
        except GraphicsContractError:
            continue
        if words[0] != 0xe92d4800 or words[1] != 0xe28db004:
            continue
        p0 = _decode_movw_movt(words[2], words[3])
        p1 = _decode_movw_movt(words[7], words[8])
        p2 = _decode_movw_movt(words[12], words[13])
        if p0 is None or p0[0] != 3 or p1 != p0 or p2 != p0:
            continue
        if (words[4] == 0xe5d3300f and words[5] == 0xe3530000
                and words[9] == 0xe5d33011 and words[10] == 0xe3530001
                and words[14] == 0xe5d33009 and words[15] == 0xe3530000):
            msg_pair = _decode_movw_movt(words[16], words[17])
            if msg_pair is not None and msg_pair[0] == 1:
                disp_osd_matches.append(cand)
    if len(disp_osd_matches) != 1:
        raise GraphicsContractError(f'disp_osd_present_request: expected 1 match, found {len(disp_osd_matches)}')
    disp_osd_present_request = disp_osd_matches[0]

    return {
        'symbols': {
            'vg_render_frame': vg_render_frame,
            'vg_draw_object': vg_draw_object,
            'vg_draw_result': vg_draw_result,
            'vglib_egl_display': vglib_egl_display,
            'vglib_egl_configuration': vglib_egl_configuration,
            'vglib_current_output_descriptor': vglib_current_output_descriptor,
            'osd_present_display': osd_present_display,
            'vglib_egl_lock': vglib_egl_lock,
            'vglib_egl_unlock': vglib_egl_unlock,
            'vglib_schedule_frame_ack_callback': sched_fn,
            'vglib_frame_ack_callback': ack_fn,
            'disp_osd_present_request': disp_osd_present_request,
            'disp_output_descriptor_first_byte': disp_first_byte,
            'rtos_flag_wait': rtos_flag_wait,
            'rtos_flag_set': rtos_flag_set,
        },
        'hook_sites': {
            'vg_render_frame_draw_object_site': draw_obj_site,
            'vg_render_frame_copy_buffers_call': copy_call_site,
            'osd_present_commit_callback_site': commit_cb_site,
            'schedule_shown_callback_site': shown_cb_site,
            'osd_present_pass_end_unlock_call': unlock_call_site,
        },
        'constants': {
            'vglib_egl_semaphore': sem_id,
            'vglib_task_id': vglib_task_id,
        },
    }


# -- Group 4: Native pixmap surface & allocation override -------------------

def _locate_pixmap_surface(images, egl):
    ecps_sites = _find_bl_sites(images, egl['eglCreatePixmapSurface'])
    if len(ecps_sites) != 1:
        raise GraphicsContractError(f'BL eglCreatePixmapSurface: expected 1 site, found {len(ecps_sites)}')
    ecps_site = ecps_sites[0]

    if _u32(images, ecps_site - 8) != 0xe599107c or _u32(images, ecps_site - 4) != 0xe5990074:
        raise GraphicsContractError(f'BL eglCreatePixmapSurface at {ecps_site:#010x}: unexpected display/config loads')

    # Inside VGLIB surface setup:
    # -0x5c: bl graphics_native_create_record
    # -0x14: bl graphics_set_allocation_override
    create_site = ecps_site - 0x5c
    override_site = ecps_site - 0x14
    create_rec = _decode_bl(create_site, _u32(images, create_site))
    set_override = _decode_bl(override_site, _u32(images, override_site))
    if create_rec is None or set_override is None:
        raise GraphicsContractError(f'VGLIB surface setup around {ecps_site:#010x}: missing native_create/override BL')

    # Verify graphics_native_create_record (+0x1c: mov r0, #0x20) and graphics_native_destroy_record right after (+0x3c)
    if _u32(images, create_rec) != 0xe92d48f0 or _u32(images, create_rec + 0x20) != 0xe3a00020:
        raise GraphicsContractError(f'graphics_native_create_record {create_rec:#010x}: unexpected body')
    destroy_rec = create_rec + 0x3c
    if _u32(images, destroy_rec) != 0xe2510000 or _u32(images, destroy_rec + 4) != 0x012fff1e:
        raise GraphicsContractError(f'graphics_native_destroy_record {destroy_rec:#010x}: unexpected body')

    # Verify graphics_set_allocation_override: push {fp}; add fp, sp, #0; movw/movt r3, override; str r0, [r3]
    if _u32(images, set_override) != 0xe52db004 or _u32(images, set_override + 0x10) != 0xe5830000:
        raise GraphicsContractError(f'graphics_set_allocation_override {set_override:#010x}: unexpected body')
    ov_pair = _decode_movw_movt(_u32(images, set_override + 8), _u32(images, set_override + 0xc))
    if ov_pair is None or ov_pair[0] != 3:
        raise GraphicsContractError(f'graphics_set_allocation_override {set_override:#010x}: missing override global')
    alloc_override = ov_pair[1]

    # ES unbind export hook site: eglMakeCurrent calls prepare_current_api (movw r3, #0x30a1; cmp r0, r3; push {r4-r6, lr})
    emc = egl['eglMakeCurrent']
    prep_calls = set()
    for off in range(0x200, 0x400, 4):
        target = _decode_bl(emc + off, _u32(images, emc + off))
        if target is not None and _u32(images, target) == 0xe30330a1 and _u32(images, target + 8) == 0xe92d4070:
            prep_calls.add(target)
    if len(prep_calls) != 1:
        raise GraphicsContractError(f'eglMakeCurrent {emc:#010x}: expected 1 prepare_current_api call, found {len(prep_calls)}')
    prep_fn = prep_calls.pop()

    # Locate unique ES unbind sequence inside prep_fn: mov r2, #3; str r2, [sp]; mov r2, r5; bl wait_rb; cmp r0, #1
    unbind_sites = []
    for off in range(0, 0x240, 4):
        addr = prep_fn + off
        if (_u32(images, addr) == 0xe3a02003
                and _u32(images, addr + 4) == 0xe58d2000
                and _u32(images, addr + 8) == 0xe1a02005
                and _u32(images, addr + 0x10) == 0xe3500001):
            wait_rb = _decode_bl(addr + 0xc, _u32(images, addr + 0xc))
            if wait_rb is not None:
                unbind_sites.append((addr + 0xc, wait_rb))
    if len(unbind_sites) != 1:
        raise GraphicsContractError(f'prepare_current_api {prep_fn:#010x}: expected 1 ES unbind BL, found {len(unbind_sites)}')
    es_unbind_call, wait_render_buffer = unbind_sites[0]
    if _u32(images, wait_render_buffer) != 0xe3510000 or _u32(images, wait_render_buffer + 8) != 0xe92d4030:
        raise GraphicsContractError(f'graphics_wait_render_buffer_adapter {wait_render_buffer:#010x}: unexpected prologue')

    return {
        'symbols': {
            'graphics_native_create_record': create_rec,
            'graphics_native_destroy_record': destroy_rec,
            'graphics_set_allocation_override': set_override,
            'graphics_allocation_override': alloc_override,
            'graphics_wait_render_buffer_adapter': wait_render_buffer,
        },
        'hook_sites': {
            'es_unbind_export_call': es_unbind_call,
        },
    }


# -- Group 5: Native timing -------------------------------------------------

def _locate_timing(images, rtos_flag_set):
    lo = rtos_flag_set - 0x1000
    hi = rtos_flag_set + 0x2000

    # dispatch_delay_request: push {r4, r5, fp, lr}; add fp, sp, #0xc; subs r5, r0, #0; beq ...; ... mov r0, #9
    delay_matches = []
    # dispatch_get_milliseconds: push {r4-r8, sb, sl, fp, lr}; add fp, sp, #0x20; sub sp, sp, #0x1c; mov r7, r0; ... clz r6, r0; lsr r6, r6, #5; moveq r8, #0
    ms_matches = []

    for addr in range(lo, hi, 4):
        try:
            words = struct.unpack('<18I', read(images, addr, 72))
        except GraphicsContractError:
            continue
        if (words[0] == 0xe92d4830 and words[1] == 0xe28db00c
                and words[2] == 0xe2505000 and (words[3] >> 24) == 0x0a
                and words[10] == 0xe3a00009):
            delay_matches.append(addr)
        if (words[0] == 0xe92d4ff0 and words[1] == 0xe28db020
                and words[2] == 0xe24dd01c and words[3] == 0xe1a07000
                and words[15] == 0xe16f6f10 and words[16] == 0xe1a062a6
                and words[17] == 0x03a08000):
            ms_matches.append(addr)

    if len(delay_matches) != 1:
        raise GraphicsContractError(f'dispatch_delay_request: expected 1 match near {rtos_flag_set:#x}, found {len(delay_matches)}')
    if len(ms_matches) != 1:
        raise GraphicsContractError(f'dispatch_get_milliseconds: expected 1 match near {rtos_flag_set:#x}, found {len(ms_matches)}')

    return {
        'symbols': {
            'dispatch_delay_request': delay_matches[0],
            'dispatch_get_milliseconds': ms_matches[0],
        },
    }


# -- Group 6: Native font overlay (overlay bank 0) --------------------------

def _locate_font_overlay(images):
    str_hits = _find_exact_bytes(images, b'UI:RST:raster() CreateHnd==N\0')
    if len(str_hits) != 1:
        raise GraphicsContractError(f'UI:RST:raster() CreateHnd==N: expected 1 string hit, found {len(str_hits)}')
    str_addr = str_hits[0]

    refs = [site for site, reg in focal_xpp.movw_movt_sites(images, str_addr) if reg == 0]
    if len(refs) != 1:
        raise GraphicsContractError(f'UI:RST:raster() CreateHnd==N {str_addr:#010x}: expected 1 r0 ref, found {len(refs)}')
    ref_site = refs[0]

    focal_font_rasterize = _scan_back_for_push_lr(images, ref_site, 0x200)
    if focal_font_rasterize is None or _u32(images, focal_font_rasterize) != 0xe92d4bf0:
        raise GraphicsContractError(f'focal_font_rasterize around {ref_site:#010x}: missing push {{r4-r9, fp, lr}}')
    state_pair = _decode_movw_movt(_u32(images, focal_font_rasterize + 0xc), _u32(images, focal_font_rasterize + 0x10))
    if state_pair is None or state_pair[0] != 3 or _u32(images, focal_font_rasterize + 0x14) != 0xe5936004:
        raise GraphicsContractError(f'focal_font_rasterize {focal_font_rasterize:#010x}: missing font state block contract')
    font_state = state_pair[1]
    focal_font_active_handle = font_state + 4
    focal_font_colors = font_state + 0xf1

    # ov48b_configure_font lies just before focal_font_rasterize: movw/movt r3, font_state; ldr ip, [r3, #4]
    cfg_matches = []
    for cand in range(focal_font_rasterize - 0x600, focal_font_rasterize, 4):
        pair = _decode_movw_movt(_u32(images, cand), _u32(images, cand + 4))
        if (pair is not None and pair == (3, font_state)
                and _u32(images, cand + 8) == 0xe593c004
                and _u32(images, cand + 0x34) == 0xe92d48f0):
            cfg_matches.append(cand)
    if len(cfg_matches) != 1:
        raise GraphicsContractError(f'ov48b_configure_font: expected 1 match before {focal_font_rasterize:#010x}, found {len(cfg_matches)}')
    ov48b_configure_font = cfg_matches[0]

    # ov48b_get_text_metrics lies between ov48b_configure_font and focal_font_rasterize
    metrics_matches = []
    for cand in range(ov48b_configure_font + 0x200, focal_font_rasterize, 4):
        w0 = _u32(images, cand)
        if w0 in (0xe92d4870, 0xe92d48f0) and _u32(images, cand + 0xc) == 0xe2504000:
            # Verify it loads font_state into r3 and [r3, #4] into r6
            for probe_off in (0x28, 0x2c):
                pair = _decode_movw_movt(_u32(images, cand + probe_off), _u32(images, cand + probe_off + 4))
                if pair == (3, font_state) and _u32(images, cand + probe_off + 8) == 0xe5936004:
                    metrics_matches.append(cand)
                    break
    if len(metrics_matches) != 1:
        raise GraphicsContractError(f'ov48b_get_text_metrics: expected 1 match, found {len(metrics_matches)}')
    ov48b_get_text_metrics = metrics_matches[0]

    # overlay_font_object_get_option: in the same overlay unit, push {r4, r5, fp, lr}; subs r4, r0, #0; ... +0x2c sub r3, r5, #0x64
    opt_matches = []
    for cand in range(focal_font_rasterize, focal_font_rasterize + 0x8000, 4):
        try:
            w0 = _u32(images, cand)
            w1 = _u32(images, cand + 4)
            w3 = _u32(images, cand + 0xc)
            w4 = _u32(images, cand + 0x10)
            w_sub = _u32(images, cand + 0x2c)
            w_cmp = _u32(images, cand + 0x30)
            w_tbl = _u32(images, cand + 0x34)
        except GraphicsContractError:
            break
        if (w0 == 0xe92d4830 and w1 == 0xe2504000 and w3 == 0xe24dd020 and w4 == 0x0a0000cd
                and w_sub == 0xe2453064 and w_cmp == 0xe3530007 and w_tbl == 0x979ff103):
            opt_matches.append(cand)
    if len(opt_matches) != 1:
        raise GraphicsContractError(f'overlay_font_object_get_option: expected 1 match, found {len(opt_matches)}')
    overlay_font_object_get_option = opt_matches[0]

    return {
        'symbols': {
            'focal_font_rasterize': focal_font_rasterize,
            'ov48b_configure_font': ov48b_configure_font,
            'ov48b_get_text_metrics': ov48b_get_text_metrics,
            'overlay_font_object_get_option': overlay_font_object_get_option,
            'focal_font_active_handle': focal_font_active_handle,
            'focal_font_colors': focal_font_colors,
        },
        'constants': {
            'font_state_block': font_state,
        },
    }


def locate_images(images):
    """Run all six structural locators on a list of mapped Image objects."""
    tables, egl, gles, _openvg = _locate_exports(images)
    gl_group = _locate_gl_internals(images, gles)
    vglib_group = _locate_vglib_osd(images, egl)
    pixmap_group = _locate_pixmap_surface(images, egl)
    timing_group = _locate_timing(images, vglib_group['symbols']['rtos_flag_set'])
    font_group = _locate_font_overlay(images)

    symbols = {
        'egl_get_proc_address': egl['eglGetProcAddress'],
        'egl_copy_buffers': egl['eglCopyBuffers'],
    }
    symbols.update(gl_group['symbols'])
    symbols.update(vglib_group['symbols'])
    symbols.update(pixmap_group['symbols'])
    symbols.update(timing_group['symbols'])
    symbols.update(font_group['symbols'])

    hook_sites = {}
    hook_sites.update(vglib_group['hook_sites'])
    hook_sites.update(pixmap_group['hook_sites'])

    constants = {}
    constants.update(vglib_group['constants'])
    constants.update(font_group['constants'])

    return {
        'schema': 1,
        'locator': LOCATOR,
        'evidence': 'static mapped A32 bytes only; contexts, rendering and display ownership are unchecked',
        'tables': {
            api: {
                'address': tbl['address'],
                'count': len(tbl['entries']),
                'sha256': tbl['sha256'],
            }
            for api, tbl in tables.items()
        },
        'egl_exports': {name: egl[name] for name in REQUIRED_EGL_EXPORTS},
        'symbols': symbols,
        'hook_sites': hook_sites,
        'constants': constants,
        'byte_regions': gl_group['byte_regions'],
    }


def locate(firmware_id):
    """Load verified mapped images for `firmware_id` and run all six ABI locators."""
    entry, images = load_images(firmware_id)
    report = locate_images(images)
    report.update(
        firmware_id=entry['id'],
        firmware_sha256=entry['source']['sha256'],
    )
    return report


def verify_oracle(firmware_id='xt3-511'):
    """Cross-check located symbols against the reviewed target JSON on the oracle."""
    report = locate(firmware_id)
    target = json.loads((registry.ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
    target_syms = {k: int(v, 0) for k, v in target.get('symbols', {}).items()}
    mismatches = {}
    for name, addr in report['symbols'].items():
        if name in target_syms and target_syms[name] != addr:
            mismatches[name] = {'expected': hex(target_syms[name]), 'located': hex(addr)}
    if mismatches:
        raise GraphicsContractError(f'{firmware_id} oracle mismatches: {mismatches}')
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware')
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args(argv)
    report = locate(args.firmware)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({
        'report': str(args.out),
        'firmware_id': report['firmware_id'],
        'symbols': len(report['symbols']),
        'hook_sites': len(report['hook_sites']),
    }))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
