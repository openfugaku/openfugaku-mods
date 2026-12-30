"""Where a runtime mod build goes in an EXR II camera's memory: a stock heap block, or the low-DRAM gap."""
from tools.fujicam.x70_runtime_upload import padded_size
from tools.runtime_install.body_facts import facts as body_facts

ALIGN = 32                        # region base alignment mod.py requires
# Largest region the placer takes from the stock heap. The X70's heap ends at
# 0xf586a0 (sbrk bound); with the camera in REC its break was 0xe23000, leaving
# about 0x135000 bytes, and other stock modes may need more. 0x80000 keeps over
# 0xb0000 of that for stock. A larger runtime build needs a placement that does
# not use malloc.
MAX_ALLOCATION = 0x80000
FIRST_PASS_HEADROOM = 0x800


def fixed_region(manifest):
    """(base, size) of the build target's fixed code region outside the heap."""
    return body_facts(manifest['target']).fixed_region


def allocation_size(manifest):
    """Bytes the placer allocates for the region (before alignment slack):
    Reserve section-alignment padding that can grow when relinking at a
    different ALIGN-aligned base. Large regions use the surveyed DRAM gap."""
    used = int(manifest['region'].get('used', manifest['region']['size']), 16)
    alignment = manifest['region']['alignment']
    if alignment < ALIGN or alignment & (alignment-1):
        raise RuntimeError('Invalid runtime region alignment')
    # The first link pass places every input section before the final layout
    # is known and can need more than `used` (0x1636c used needed > 0x16380
    # at 0xe06220 for menu-touch); keep headroom for it.
    size = padded_size(used+FIRST_PASS_HEADROOM+alignment-1)
    if size > fixed_region(manifest)[1]:
        raise RuntimeError(f'region uses {used:#x} bytes; runtime placement needs {size:#x}, '
                           f'exceeding the low-DRAM capacity {fixed_region(manifest)[1]:#x}')
    return size


def placement_kind(size, manifest=None):
    # Packs contain absolute resident imports. Keep their runtime in the
    # qualified fixed gap, even when it would otherwise fit the stock heap.
    if manifest and manifest.get('extensions'):
        if (int(manifest['regions'][0]['address'], 16) != fixed_region(manifest)[0]
                or not 0 < size <= fixed_region(manifest)[1]):
            raise RuntimeError('Extension runtime requires its linked low-DRAM placement; '
                               'the pack has no resident-import relocation metadata')
        return 'low-dram'
    return 'low-dram' if size > MAX_ALLOCATION else 'heap'
