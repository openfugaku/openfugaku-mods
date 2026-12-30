"""Bounded type-5 update payload namespaces; never choose an unknown device."""
from .image import extent, sha
from .locate import VECTOR, call_target, mov_half, words


def locate_payloads(data):
    # Type 5 repeats its complete outer model header for each device. Verify
    # the common 512-byte model field and the complementary flash header.
    if len(data) < 0x268 or words(data,0,1)[0] != 0xfffffffa:
        return []
    signature = data[:0x204]
    starts, at = [], data.find(signature)
    while at >= 0:
        if (at+0x268 <= len(data) and words(data,at+0x268,4) ==
                (0xffffffff,0,0x55555555,0xaaaaaaaa)):
            starts.append(at)
        at = data.find(signature,at+4)
    result = []
    for n, start in enumerate(starts):
        end = starts[n+1] if n+1 < len(starts) else len(data)
        device = words(data,start+0x214,1)[0] ^ 0xffffffff
        if not 0 < device < 256 or data.find(VECTOR,start+0x268,end) < 0:
            raise ValueError('Unrecognized bounded type-5 device payload')
        result.append(dict(device_selector=device,dat_start=start,dat_end=end,
                           payload_sha256=sha(extent(data,start,end-start))))
    if len({p['device_selector'] for p in result}) != len(result):
        raise ValueError('Repeated type-5 update device selector')
    return result


def stock_table_read(data, mapping):
    start, size = mapping['loader_dat'], mapping['loader_size']
    code = extent(data,start,size)
    matches = []
    for at in range(0,len(code)-36,4):
        w = words(code,at,9)
        try:
            flash = mov_half(w[0],0,False) | mov_half(w[1],0,True) << 16
            destination = mov_half(w[4],0,False) | mov_half(w[5],0,True) << 16
            translate = call_target(at+8,w[2])
            copy = call_target(at+32,w[8])
        except ValueError:
            continue
        if (flash != mapping['table_dat']-mapping['flash_dat_bias'] or
            destination != mapping['table_address'] or w[3] != 0xe1a01000 or
            w[6:8] != (0xe3a02b01,0xe3a03000)):
            continue
        body = words(code,translate,6)
        if (body[:2] != (0xe52db004,0xe28db000) or body[2] & 0xfffff000 != 0xe2800000
                or body[3:] != (0xe24bd000,0xe49db004,0xe12fff1e)):
            continue
        rotate, value = ((body[2] >> 8) & 15)*2, body[2] & 255
        aperture = ((value >> rotate) | (value << (32-rotate))) & 0xffffffff
        matches.append(dict(address=at,flash_offset=flash,destination=destination,size=0x400,
                            flash_address_translation=translate,copy=copy,
                            source_aperture=aperture,source_address=(aperture+flash)&0xffffffff,
                            translation_instructions=code[translate:translate+24].hex(),
                            instructions=code[at:at+36].hex()))
    if len(matches) != 1:
        raise ValueError('Multiple payloads require a unique stock table-read proof for each namespace')
    return matches[0]
