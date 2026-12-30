"""Stock task affinity underpinning the renderer's CPU0 cache ownership."""
import hashlib
import struct

from elftools.elf.elffile import ELFFile

from tools import firmware_registry
from tools.focalized_ui.host_status import host_status_addresses


def test_renderer_tasks_share_cpu0():
    entry = firmware_registry.load('x70-110')
    assert entry['source']['sha256'] == (
        '7dd5b358a66f38d1fc7dad899a77d35fe4e6ed0edd0ed1d04fbca512d5dc8fd6')
    address, size = 0xaf479c, 0x70 * 4
    with (firmware_registry.path(entry, 'mapped') / 'x70-110.elf').open('rb') as stream:
        elf = ELFFile(stream)
        segment = next(segment for segment in elf.iter_segments()
                       if segment['p_vaddr'] <= address and
                       address + size <= segment['p_vaddr'] + segment['p_filesz'])
        offset = address - segment['p_vaddr']
        table = segment.data()[offset:offset + size]
    assert hashlib.sha256(table).hexdigest() == (
        '630a264f1f2b4287d88f5e4c5b1781335567fc81b4b6c1e63b52b9002e4acb33')
    interfaces = struct.unpack('<112I', table)
    # dispatch_create_task 0x9c3b74 selects kernel table interface-1.
    # Wrapper initialization 0x9c377c maps interfaces 1/2 to kernel0/kernel1.
    for task in (0x01, 0x21, 0x49, 0x47, 0x48, 0x6f):
        assert interfaces[task - 1] == 1, f'task {task:#x} moved off CPU0'
    assert interfaces[0x6d - 1] == 1  # idle0
    assert interfaces[0x6e - 1] == 2  # idle1
