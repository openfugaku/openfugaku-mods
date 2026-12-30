#!/usr/bin/env python3
"""Recover X100VI 1.31 film-dependent colour/tone factory inputs, offline.

The selectors follow stock AArch64 instructions, not camera menu recipes.
Generated JSON belongs in an ignored build directory. No execution,
camera access, firmware modification or configuration writes occur here.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import tempfile

from tools.extract_x100vi import ROOT, SOURCE_SHA256, STREAMS, LABELS, firmware_registry
from tools.extract_x100vi_film_params import CFG_DAT, CFG_SIZE, FILM_MAP
from tools.firmware_lz import decompress


def sha(data):
    return hashlib.sha256(data).hexdigest()


class Image:
    def __init__(self, source, decoded=None):
        source = Path(source).read_bytes()
        if sha(source) != SOURCE_SHA256:
            raise ValueError('Expected hash-pinned X100VI 1.31 DAT')
        self.cfg = source.translate(bytes(255 - n for n in range(256)))[CFG_DAT:CFG_DAT + CFG_SIZE]
        if sha(self.cfg) != 'b35b2c029714fa28233d1acf2a7c2768818485fd857f6c2c9a0fea16f2f5046e':
            raise ValueError('Factory configuration hash mismatch')
        self.used_keys = set()
        # Without a decoded directory, the registry's mapped sections.
        self.regions = [] if decoded else firmware_registry.mapped_regions(firmware_registry.load('x100vi-131'))
        for off, digest, base, size in STREAMS[2:4] if decoded else ():
            data = (Path(decoded) / f'stream-{off:08x}.bin').read_bytes()
            if sha(data) != digest:
                raise ValueError(f'Decoded stream hash mismatch: {off:#x}')
            self.regions.append((base, data[:size]))
        # One instruction of each routine whose selectors this file follows.
        guarded = (0x15fc174, 0x3141268, 0x313a590, 0x313a8e4, 0x313ad24, 0x3141910, 0x3140b84, 0x145e324,
                  0x3140218, 0x313ffec, 0x313ff88, 0x31403cc, 0x31406cc, 0x314f8e0, 0x314f8f4, 0x314f908,
                  0x314f91c)
        if sha(b''.join(self.read(address, 4) for address in guarded)) != \
                'e7600578f2e11e9b130e7981f86fd7c1489411207b5895d752bdf79e40e31630':
            raise ValueError('The routines this file follows differ')
        # Validate the UI -> processing-index switch before using FILM_MAP.
        for enum, entry in enumerate(self.read(0x3672d48, 22), 1):
            target = 0x314ef08 + (entry if entry < 128 else entry - 256) * 4
            word = self.u32(target)
            if (word & 0xffe0001f != 0x52800001 or
                    (word >> 5) & 65535 != FILM_MAP.get(enum, 0)):
                raise ValueError(f'Processing-index instruction mismatch: enum {enum}')

    def read(self, addr, size):
        for base, data in self.regions:
            if base <= addr and addr + size <= base + len(data):
                return data[addr - base:addr - base + size]
        raise ValueError(f'Unmapped static address {addr:#x}')

    def u32(self, addr):
        return struct.unpack('<I', self.read(addr, 4))[0]

    def cfg_value(self, key, width=1):
        banked = any(key < end and key + width > start for start, end in
                     [(0x4f000, 0x54f00), (0x8aa000, 0x8d7940)])
        if banked or width not in (1, 2) or key < 0 or key + width > len(self.cfg):
            raise ValueError(f'Banked or unavailable factory key {key:#x}')
        self.used_keys.update(range(key, key + width))
        return int.from_bytes(self.cfg[key:key + width], 'little')

    def lookup(self, table, index, count=1, width=1):
        keys = [self.u32(table + (index * count + i) * 4) for i in range(count)]
        return {'key_table': hex(table), 'index': index,
                'keys': [hex(k) for k in keys],
                'raw': [self.cfg_value(k, width) for k in keys]}


def x100vi_source():
    """(Image, inverted DAT bytes, decoded-stream cache) of the hash-pinned X100VI 1.31 original.
    The cache is regenerated from the original, and nothing but the original is read."""
    source = firmware_registry.source_path(firmware_registry.load('x100vi-131'))
    data = source.read_bytes()
    if sha(data) != SOURCE_SHA256:
        raise ValueError('X100VI original hash mismatch')
    cache = Path(tempfile.gettempdir())/f'fujimod-film-source-cache-{SOURCE_SHA256[:16]}'
    cache.mkdir(parents=True, exist_ok=True)
    inverted = data.translate(bytes(255-i for i in range(256)))
    for off, digest, _, _ in STREAMS[2:4]+[STREAMS[5]]:
        path = cache/f'stream-{off:08x}.bin'
        if not path.exists() or sha(path.read_bytes()) != digest:
            decoded, _ = decompress(inverted[off:])
            if sha(decoded) != digest:
                raise ValueError('X100VI decoded hash mismatch')
            # Generators run in parallel: each writes its own file, then puts it in place whole.
            fresh = path.with_suffix(f'.{os.getpid()}')
            fresh.write_bytes(decoded)
            fresh.replace(path)
    return Image(source, cache), inverted, cache


def signed_stock(value, mask):
    """The firmware's OR-mask extension, retained even for noncanonical input."""
    return (value | mask) - 65536 if value & mask else value


def cubic_join_residuals(left, right, left_width, right_width):
    """Exact integer test for two adjacent Bézier pieces being one polynomial.

    The shared endpoint plus equal first, second and third derivatives is
    necessary and sufficient. Widths can differ; no floating-point tolerance
    or hardware rounding is involved. This tests the parameter polynomials,
    not equality of the cameras' quantized pixel outputs.
    """
    a, b, wa, wb = left, right, left_width, right_width
    return [a[3] - b[0],
            (a[3]-a[2])*wb - (b[1]-b[0])*wa,
            (a[3]-2*a[2]+a[1])*wb**2 - (b[2]-2*b[1]+b[0])*wa**2,
            (a[3]-3*a[2]+3*a[1]-a[0])*wb**3 -
            (b[3]-3*b[2]+3*b[1]-b[0])*wa**3]


def look_index(image, film, filt):
    """0x15fc174: processing index -> 22-slot colour/tone index."""
    if not 0 <= film <= 19:
        return 0
    entry = image.read(0x1b98c84 + film, 1)[0]
    target = 0x15fc194 + (entry if entry < 128 else entry - 256) * 4
    word = image.u32(target)
    if word == 0x3900005f:  # STRB WZR,[X2]
        return 0
    if word & 0xffe0001f == 0x52800000:  # MOVZ W0,imm
        return (word >> 5) & 65535
    if film == 2 and target == 0x15fc268 and word == 0xb9414000:
        for addr, expected in [(0x15fc270, 13), (0x15fc29c, 14),
                               (0x15fc288, 15), (0x15fc28c, 16)]:
            w = image.u32(addr)
            if w & 0xffe00000 != 0x52800000 or (w >> 5) & 65535 != expected:
                raise ValueError('Monochrome look-index guard mismatch')
        return 13 + filt
    raise ValueError(f'Unrecognized look-index target {target:#x}')


def tone_inputs(image, look):
    result = []
    for kind in range(5):
        row = image.lookup(0x36671d0, kind * 22 + look)
        key = int(row['keys'][0], 16)
        selectors = [image.cfg_value(key + channel) for channel in range(3)] if look in (7, 9, 10) else row['raw'] * 3
        curves = []
        for slot in range(7):
            ids = []
            for selector in selectors:
                ids.append(image.lookup(0x3666b40, (selector - 1) * 7 + slot)['raw'][0]
                           if 1 <= selector <= 60 else 0)
            curves.append(ids)
        result.append({'kind': kind, **row, 'channel_selectors': selectors,
                       'curve_ids_by_remap_slot': curves})
    return result


def matrix_inputs(image, look):
    row = image.lookup(0x3668450, look)
    selector = row['raw'][0]
    if 1 <= selector <= 31:
        vals = image.lookup(0x3667ff0, selector - 1, 9, 2)
        vals['q10'] = [signed_stock(v, 0xf000) for v in vals['raw']]
    else:
        vals = {'q10': [1024, 0, 0, 0, 1024, 0, 0, 0, 1024]}
    return {**row, 'selector': selector, 'enabled': selector != 0, 'coefficients': vals}


def chroma_inputs(image, film, filt):
    row = image.lookup(0x365f528 if film == 2 else 0x365f4d8, filt if film == 2 else film)
    selector = row['raw'][0]
    if 1 <= selector <= 31:
        vals = image.lookup(0x365f538, selector - 1, 4, 2)
        raw = [signed_stock(v, 0xf000) for v in vals['raw']]
        vals['q10_builder_order'] = [raw[i] for i in (0, 2, 3, 1)]
    else:
        vals = {'q10_builder_order': [1024, 0, 0, 1024]}
    # 0x313a258 reads slots 0,2,3,1; 0x313a590 stores these at 3c,3e,42,40.
    vals['packed_relative_offsets'] = ['0x3c', '0x3e', '0x42', '0x40']
    return {**row, 'selector': selector, 'enabled': selector != 0, 'coefficients': vals}


def luma_band_inputs(image, film, filt):
    """0x313a8e4: four band bounds and five (correction, gain) pairs, the field
    shape the X70 has at 0x1098f4c. On a camera the output luma chooses the band."""
    result = []
    # 0x313a8e4: dev+180/17c choose one of four tables. These are the
    # four stock branches, rather than assumptions about menu DR labels.
    for label, table, mono in [('zero', 0x3661ad0, 0x3662058),
                               ('three_or_17c_two', 0x36619e0, 0x3662028),
                               ('one_two_or_17c_three_four', 0x3661a30, 0x3662038),
                               ('four_or_other_17c', 0x3661a80, 0x3662048)]:
        row = image.lookup(mono if film == 2 else table, filt if film == 2 else film)
        selector = row['raw'][0]
        if 1 <= selector <= 23:
            bounds = image.lookup(0x3661b20, selector - 1, 4)
            vals = image.lookup(0x3661648, selector - 1, 10, 2)
            vals['corrections'] = [signed_stock(v, 0xfc00) for v in vals['raw'][:5]]
            vals['gains_x256'] = vals['raw'][5:]
        else:
            bounds = {'raw': [0] * 4}
            vals = {'corrections': [0] * 5, 'gains_x256': [256] * 5}
        result.append({'branch': label, **row, 'selector': selector,
                       'enabled': selector != 0, 'boundaries': bounds, 'values': vals})
    return result


def extended_color_inputs(image, film, filt):
    """0x313ad24, normal still/neutral monochrome tint, dev+2a0/100=0."""
    if film == 0:
        tables, index = (0x3661278, 0x36612c8), 0
    elif film == 2:
        tables, index = (0x36613b8, 0x36613c8), filt
    else:
        tables, index = (0x3661318, 0x3661368), film
    result = []
    for table in tables:
        row = image.lookup(table, index)
        selector = row['raw'][0]
        if 1 <= selector <= 47:
            codes = image.lookup(0x3660e10, selector - 1, 6)
            vals = image.lookup(0x365fea0, selector - 1, 21, 2)
            masks = [0xfc00] * 4 + [0, 0, 0xff00] + [0xf800] * 14
            vals['signed_builder_values'] = [signed_stock(v, m) if m else v
                                             for v, m in zip(vals['raw'], masks)]
        else:
            codes = {'raw': [0] * 6}
            vals = {'signed_builder_values': [512, 0, 0, 512] + [0] * 17}
        result.append({**row, 'selector': selector, 'codes': codes, 'values': vals})
    return {'enabled': result[0]['selector'] != 0, 'banks': result}


def curve_records(image):
    count = image.u32(0x1c8938c)
    if count != 34:
        raise ValueError('Unexpected tone-curve count')
    result = []
    for i in range(count):
        addr = 0x1c77208 + i * 76
        blob = image.read(addr, 76)
        ident = struct.unpack_from('<I', blob)[0]
        exponents = list(blob[4:14])
        points = list(struct.unpack_from('<31H', blob, 14))
        if ident != i or max(exponents) > 7 or max(points) > 16383:
            raise ValueError('Unexpected tone-curve record')
        # Equal widths are the only adjacent powers of two that can merge
        # into one power-of-two segment. An exact cubic merge must satisfy
        # all three de Casteljau identities, without rounding.
        merges = []
        joins = []
        for j in range(9):
            residuals = cubic_join_residuals(points[j*3:j*3+4],
                                            points[j*3+3:j*3+7],
                                            1 << exponents[j], 1 << exponents[j+1])
            joins.append({'first_segment': j, 'derivative_residuals': residuals,
                          'same_polynomial': residuals == [0]*4})
            if exponents[j] != exponents[j + 1]:
                continue
            q = points[j * 3:j * 3 + 7]
            p = [q[0], 2 * q[1] - q[0], 2 * q[5] - q[6], q[6]]
            residual = [4*q[2] - (p[0] + 2*p[1] + p[2]),
                        8*q[3] - (p[0] + 3*p[1] + 3*p[2] + p[3]),
                        4*q[4] - (p[1] + 2*p[2] + p[3])]
            merges.append({'first_segment': j, 'identity_residuals': residual,
                            'exact': residual == [0, 0, 0]})
        result.append({'id': ident, 'address': hex(addr), 'sha256': sha(blob),
                       'segment_exponents': exponents, 'points_u14': points,
                       'adjacent_cubic_merges': merges,
                       'adjacent_polynomial_joins': joins,
                       'minimum_polynomial_pieces': 1 + sum(not j['same_polynomial'] for j in joins)})
    return result


def bezier(points, t):
    u = 1 - t
    return u**3*points[0] + 3*u*u*t*points[1] + 3*u*t*t*points[2] + t**3*points[3]


def x70_reala_tone_fit(curve):
    """Fit the last two equal-width pieces to one, preserving endpoints.

    Earlier pieces remain exact in the normalized Bézier model. This is an
    offline parameter candidate, not stock firmware execution or a claim
    that two cameras produce equal pixels.
    """
    exponents = curve['segment_exponents']
    if exponents != [3, 3, 4, 5, 6, 6, 6, 7, 6, 6]:
        raise ValueError('REALA tone fit requires the verified ten-piece width pattern')
    q = curve['points_u14'][24:]

    def target(t):
        return bezier(q[:4], t*2) if t <= .5 else bezier(q[3:], t*2-1)

    aa = ab = bb = ay = by = 0.0
    for i in range(513):
        t = i/512
        u = 1-t
        a, b = 3*u*u*t, 3*u*t*t
        y = target(t) - u**3*q[0] - t**3*q[6]
        aa += a*a
        ab += a*b
        bb += b*b
        ay += a*y
        by += b*y
    determinant = aa*bb-ab*ab
    p = [q[0], round((ay*bb-by*ab)/determinant),
         round((by*aa-ay*ab)/determinant), q[6]]
    errors = [bezier(p, i/4096)-target(i/4096) for i in range(4097)]
    return {'source_curve_id': curve['id'], 'segment_exponents': [e-1 for e in exponents[:8]] + [exponents[8]],
            'points_u14': curve['points_u14'][:25] + p[1:],
            'fit': '513-sample least squares on the final two pieces, fixed endpoints, rounded u14 controls',
            'sampled_max_abs_error_u14': max(abs(e) for e in errors),
            'error_samples': 4097, 'scope': 'Normalized cubic parameter model; no quantized hardware-output or camera validation'}


def selective_color_profiles(image, table, literal_zero=False):
    """Six rows per joint control preset; ordinary slot zero holds literals."""
    profiles = []
    for effect_a in range(3):
        for effect_b in range(3):
            slot = image.read(0x36653f8 + effect_a*3 + effect_b, 1)[0]
            rows = []
            for row in range(6):
                addr = table + slot*264 + row*44
                if literal_zero and slot == 0:
                    def literals(start, count):
                        return {'literal_table': hex(start),
                                'raw': [image.u32(start+4*i) for i in range(count)]}
                    codes = literals(addr, 3)
                    primary = literals(addr+12, 4)
                    secondary = literals(addr+28, 4)
                else:
                    codes = image.lookup(addr, 0, 3)
                    primary = image.lookup(addr+12, 0, 4, 2)
                    secondary = image.lookup(addr+28, 0, 4, 2)
                primary['signed_values'] = [signed_stock(v, 0xfc00) for v in primary['raw']]
                secondary['signed_values'] = [signed_stock(v, 0xc000) for v in secondary['raw']]
                rows.append({'row': row, 'codes': codes, 'primary': primary, 'secondary': secondary})
            profiles.append({'control_11c': effect_a, 'control_120': effect_b,
                             'slot': slot, 'rows': rows})
    return profiles


def selective_color_register_inputs(image):
    """0x1461cb8 packs the group; 0x1461f68 submits these descriptors.

    This identifies register destinations, not the hardware's pixel equations.
    Descriptor offsets are relative to the serialized group at shadow +0x4f4.
    """
    table = 0x19dd8b0
    raw = image.read(table, 8 * 24)
    descriptors = []
    for address, offset, count, padding in struct.iter_unpack('<QQH6s', raw):
        if padding != bytes(6) or count == 0 or offset + count * 4 > 0xa8:
            raise ValueError('Unexpected selective-color register descriptor')
        descriptors.append({'register': hex(address), 'shadow_offset': hex(offset),
                            'words': count})
    return {'packed_group_offset': '0x4d8', 'shadow_group_offset': '0x4f4',
            'update_mask': '0x40', 'descriptor_table': hex(table),
            'descriptor_sha256': sha(raw), 'descriptors': descriptors,
            'code_hashes': {hex(a): {'size': n, 'sha256': sha(image.read(a, n))}
                            for a, n in [(0x31322dc, 140), (0x2f34788, 396),
                                         (0x1461f8c, 32), (0x1461cb8, 668),
                                         (0x2f34914, 376), (0x1461f68, 36),
                                         (0x145c334, 184), (0x145c15c, 128)]},
            'scope': 'Static serializer and register-copy descriptors. Direct writes use '
                     '0x9ed60; a nonzero submission context uses 0x14abdd4. '
                     'No hardware execution or pixel equation recovered.'}


def color_chrome_inputs(image):
    """Ordinary Color Chrome / FX Blue presets, before the pixel operator."""
    headers = []
    for effect_a, effect_b, key in [(0, 0, None), (1, 0, 0x1f756),
                                   (0, 1, 0x1f757), (1, 1, 0x1f758)]:
        selector = image.cfg_value(key) if key is not None else 0
        vals = image.lookup(0x3665420, selector, 12, 2) if 1 <= selector <= 7 else {'raw': [0]*12}
        vals['signed_values'] = [signed_stock(v, 0xf000) for v in vals['raw']]
        boundaries = (image.lookup(0x36655a0, effect_a + 2*effect_b, 6, 2)
                      if effect_a or effect_b else
                      {'literal_instructions': '0x314075c..0x314078c',
                       'raw': [55, 160, 195, 215, 325, 355]})
        headers.append({'control_11c_nonzero': effect_a, 'control_120_nonzero': effect_b,
                        'selector_key': hex(key) if key is not None else None,
                        'selector': selector, 'values': vals, 'boundaries': boundaries})
    return {'controls': {'color_chrome': {'normalized_input': '0x18c', 'context': '0x11c',
                                         'setter': '0x314f8e0'},
                         'fx_blue': {'normalized_input': '0x190', 'context': '0x120',
                                     'setter': '0x314f908'},
                         'setter_mapping': '1 -> 1; 2 -> 2; other -> 0'},
            'profile_table': '0x36658b0', 'joint_selector_table': '0x36653f8',
            'profiles': selective_color_profiles(image, 0x36658b0, literal_zero=True),
            'headers': headers, 'neutral_color_tint_gains': [512, 512],
            'register_consumer': selective_color_register_inputs(image),
            'code_hashes': {hex(a): {'size': n, 'sha256': sha(image.read(a, n))}
                            for a, n in [(0x314f8e0, 40), (0x314f908, 40),
                                         (0x313ff88, 100), (0x31403cc, 584),
                                         (0x31406cc, 196)]},
            'scope': 'Ordinary color-film factory presets for all nine numeric control combinations. '
                     'Both-zero rows are literal defaults, not cfg keys. Enable is separately gated by '
                     'processing mode; the exact per-pixel hardware operator is not implemented here.'}


def reala_selective_colour(image):
    """The separate 0x3140958 group: REALA enables this at zero effect controls."""
    profiles = selective_color_profiles(image, 0x36661f8)
    headers = []
    for effect_a, effect_b, key in [(0, 0, 0x1f759), (1, 0, 0x1f75a),
                             (0, 1, 0x1f75b), (1, 1, 0x1f75c)]:
        selector = image.cfg_value(key)
        vals = image.lookup(0x3665420, selector, 12, 2) if 1 <= selector <= 7 else {'raw': [0]*12}
        vals['signed_values'] = [signed_stock(v, 0xf000) for v in vals['raw']]
        headers.append({'control_11c_nonzero': effect_a, 'control_120_nonzero': effect_b,
                        'selector_key': hex(key), 'selector': selector, 'values': vals,
                        'boundaries': image.lookup(0x3665600, effect_a + 2*effect_b, 6, 2)})
    return {'neutral_enable_key': '0x1f755', 'neutral_enable': image.cfg_value(0x1f755),
            'profiles': profiles, 'headers': headers, 'neutral_tint_gains': [512, 512],
            'normal_other_films': {'neutral_enabled': False, 'rows': [[64, 128, 192] + [0]*8]*6},
            'packed_layout': {'enable': '0x0', 'constant_one': '0x1', 'header_u16': '0x2 + 2*i; i=0..11',
                              'codes_u8': '0x1a + 3*row + i; row=0..5, i=0..2',
                              'primary_u16': '0x2c + 8*row + 2*i; i=0..3',
                              'secondary_u16': '0x5c + 8*row + 2*i; i=0..3',
                              'boundaries_u16': '0x8c + 2*i; i=0..5', 'tint_u16': ['0x98', '0x9a']},
            'scope': 'Normal REALA color correction, all 3x3 control-index profiles and 2x2 nonzero-control headers. Separate from 0x313ad24. The X70 parameter candidate omits this group.'}


def recover(image):
    films = []
    for enum, label in enumerate(LABELS):
        film = FILM_MAP.get(enum, 0)
        filt = {9: 1, 8: 2, 10: 3}.get(enum, 0)
        look = look_index(image, film, filt)
        films.append({'enum': enum, 'label': label, 'processing_index': film,
                      'look_index': look, 'ordinary_mono_filter': filt,
                      'acros_flag': int(14 <= enum <= 17),
                      'tone': tone_inputs(image, look), 'colour_matrix': matrix_inputs(image, look),
                      'chroma_matrix': chroma_inputs(image, film, filt),
                      'luma_bands': luma_band_inputs(image, film, filt),
                      'extended_colour': extended_color_inputs(image, film, filt)})
    curves = curve_records(image)
    ids = {v for f in films for t in f['tone'] for slots in t['curve_ids_by_remap_slot'] for v in slots}
    if not ids <= {c['id'] for c in curves}:
        raise ValueError('Selected tone curve outside recovered table')
    reala = films[22]
    if (reala['tone'][0]['curve_ids_by_remap_slot'][0] != [1]*3 or
            reala['extended_colour']['enabled']):
        raise ValueError('REALA transfer assumptions changed')
    return {'source_sha256': SOURCE_SHA256,
            'streams_sha256': {hex(s[0]): s[1] for s in STREAMS[2:4]},
            'factory_cfg': {'DAT_offset': hex(CFG_DAT), 'size': CFG_SIZE, 'sha256': sha(image.cfg)},
            'branch_context': {'dev_12c': 1, 'dev_100': 0, 'dev_fc': 0, 'dev_2a0': 0,
                               'dev_2bc': 0, 'dev_2f8': 0, 'dev_300': 0, 'tint': 'neutral',
                               'cfg_b5': image.cfg_value(0xb5), 'cfg_1f15d': image.cfg_value(0x1f15d),
                               'cfg_1f15e': image.cfg_value(0x1f15e)},
            'chroma_gains': {'color_levels': image.lookup(0x365f858, 0, 9),
                             'iso_steps': image.lookup(0x365f880, 0, 15),
                             'normal_filter': image.lookup(0x365f8c0, image.u32(0x1b98c98)),
                             'operation': 'coefficient * color_gain * iso_gain * filter_gain >> 20; clamp -4096..4095'},
            'tone_scalar_controls': {'keys': [hex(k) for k in range(0x1f3a1, 0x1f3ab, 2)],
                                     'raw': [image.cfg_value(k, 2) for k in range(0x1f3a1, 0x1f3ab, 2)]},
            'films': films, 'curves': curves,
            'color_chrome': color_chrome_inputs(image),
            'reala_selective_colour': reala_selective_colour(image),
            'x70_reala_candidate': {'tone': x70_reala_tone_fit(curves[1]),
                                    'color_q10': reala['colour_matrix']['coefficients']['q10'],
                                    'chroma_q10_builder_order': reala['chroma_matrix']['coefficients']['q10_builder_order'],
                                    'luma_band_bounds': reala['luma_bands'][0]['boundaries']['raw'],
                                    'luma_band_corrections': reala['luma_bands'][0]['values']['corrections'],
                                    'luma_band_gain_inputs': reala['luma_bands'][0]['values']['gains_x256'],
                                    'omitted_stage': 'Active REALA selective-color group built by 0x3140958; see reala_selective_colour',
                                    'scope': 'Partial colour/tone candidate in X70 field shapes. Omits REALA selective color; X70 gains and differing disabled luma-band defaults still apply. Not an installed or camera-validated mod'},
            'table_hashes': {hex(a): {'size': n, 'sha256': sha(image.read(a, n))}
                             for a, n in [(0x1b98c84, 20), (0x1c77208, 34*76),
                                          (0x3672d48, 22), (0x1c8938c, 4),
                                          (0x36671d0, 5*22*4), (0x3666b40, 60*7*4),
                                          (0x3668450, 22*4), (0x3667ff0, 31*9*4),
                                          (0x365f4d8, 20*4), (0x365f538, 31*4*4),
                                          (0x365f528, 4*4), (0x365f858, 9*4),
                                          (0x365f880, 15*4), (0x365f8c0, 4),
                                          (0x36619e0, 20*4), (0x3661a30, 20*4),
                                          (0x3661a80, 20*4), (0x3661ad0, 20*4),
                                          (0x3662028, 4*4), (0x3662038, 4*4),
                                          (0x3662048, 4*4), (0x3662058, 4*4),
                                          (0x3661648, 23*10*4), (0x3661b20, 23*4*4),
                                          (0x3661278, 4), (0x36612c8, 4),
                                          (0x3661318, 20*4), (0x3661368, 20*4),
                                          (0x36613b8, 4*4), (0x36613c8, 4*4),
                                          (0x36653f8, 9), (0x36661f8, 9*264),
                                          (0x36658b0, 9*264), (0x3665420, 8*48),
                                          (0x36655a0, 4*24), (0x3665600, 4*24),
                                          (0x365fea0, 47*21*4), (0x3660e10, 47*6*4)]},
            'cfg_bytes_read': len(image.used_keys),
            'scope': 'Factory film-dependent colour/tone selectors and values for normal processing; '
                     'tone includes five kinds and seven remap slots, luma bands four branches; ordinary Color Chrome/FX Blue and REALA selective color each include nine control profiles. '
                     'Values precede WB, ISO/user gains, sensor calibration and hardware execution. '
                     'No firmware execution or camera writes.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT/'firmware/x100vi/1.31/original/FPUPDATE.DAT')
    parser.add_argument('--decoded', type=Path, default=ROOT/'.tools/x100vi-131-final')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    image = Image(args.source, args.decoded)
    result = recover(image)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('x') as f:
        json.dump(result, f, indent=2)
        f.write('\n')
    print(json.dumps({'output': str(args.output), 'films': len(result['films']),
                      'curves': len(result['curves']), 'cfg_bytes_read': result['cfg_bytes_read']}))


if __name__ == '__main__':
    main()
