"""X70 1.10 mounted FAT32 caller with real RTOS queues, filesystem and SD IRQs.

Files are input sectors, not supplied filesystem results. The selected SDHC,
volume descriptor and single task are explicit upstream ABI, matching the
isolated stock filesystem driver tests. This does not run ROM boot/mount.
No firmware code, function returns, callbacks or kernel waits are substituted.
"""
import struct

import json
from tools.emulator.prepare.exr2 import NativeNode
from tools.emulator.prepare.card import CardFiles
from fujimod.emulator.media import format_card
from .arm_mmio import ArmMmioCaller
from .x70_110_sd import select_card


class X70StorageFixture:
    ABI = 0x03600000
    POOL = 0x43200000
    VOLUME = 0x03500000
    FILE_QUEUE = 0x69
    MEDIA_QUEUE = 0x1c
    PACKET = ABI + 0x2000
    PAYLOAD = ABI + 0x2100

    def __init__(self, harness, files, *, transfer_ticks=16, read_only=(), medium=None, next_free_cluster=None):
        if harness.board.profile.firmware_id != 'x70-110':
            raise ValueError('This mounted-volume ABI is for X70 1.10')
        self.h, self.board = harness, harness.board
        self.calls, self.commands, self.operations = [], [], []
        self.next_free_cluster = next_free_cluster
        if self.board._native is not None:
            raise ValueError('Declare the storage graph before any isolated CPU operation')
        # This caller runs real nested SD/timer IRQs, with the same active
        # bitmap arbitration selected by the stock board. The graph records it.
        self.board.irq_arbitration = 'active-bitmap'
        self.medium_input = format_card(files.items(), read_only=read_only) if medium is None else medium
        self.geometry = json.loads(self.medium_input.geometry())
        existing = [d for d in self.board.devices if d.model['kind']=='sd-host']
        if existing:
            raise ValueError('Storage fixture owns its one declared SD host')
        self.board.scene.setdefault('cards', {})['storage_card'] = dict(kind='sparse',
            options=dict(sectors=self.medium_input.sectors,max_dirty_sectors=1<<21),sectors=[])
        for lba, payload in self.medium_input.sparse_sectors().items():
            key = f'storage_sector_{lba}'
            self.board.assets[key]=payload
            self.board.scene['cards']['storage_card']['sectors'].append((lba,key))
        harness.attach(NativeNode('sd',dict(kind='sd-host',options=dict(protocol='sdhc',base=0xfff50000,
            transfer_ticks=transfer_ticks,clock_ticks=2,rca=0x1234,ram_bytes=len(self.board.ram)),
            card=dict(kind='retained',input='storage_card'),pins=None,present=True,protected=False,
            irq={'Core':{'core':0,'line':78}}),((0xfff50000,0xfff50040),(0xfff50100,0xfff50108))))
        timer = NativeNode('timers',dict(kind='exr2-system-timers',options=dict(main_targets=[0,1]),
            controllers=['irq0','irq1']),((0xfff91000,0xfff91040),))
        existing_timer = next((device for device in self.board.devices if device.name == timer.name), None)
        if existing_timer is None:
            harness.attach(timer)
        elif existing_timer.model != timer.model or existing_timer.windows != timer.windows:
            raise ValueError('Storage fixture requires the standard EXR II system timer')
        harness.attach(NativeNode('clocks',dict(kind='clocks',options=dict(output_settle_ticks=2,reset_ready=True)),
            ((0xfff88000,0xfff88088),(0xfff8941c,0xfff89420))))
        self.caller=ArmMmioCaller.from_harness(harness)
        self.card=CardFiles.for_board(self.board)
        self.board.transaction_limit = 100000
        self._kernel()
        self._volume()
        self._queues()
        self._clock()

    def inject_data_error(self, direction, *, sector=None, after_sectors=0, occurrences=1):
        """Declare a data CRC failure on the card's data lines."""
        self.board._native.card_data_fault(self.card.name, json.dumps(dict(
            direction=direction, sector=sector, after_sectors=after_sectors, occurrences=occurrences)))

    def fault_history(self):
        return self.card.state()['fault_history']

    def words(self, address, *values):
        self.board.write_memory(address, struct.pack('<'+'I'*len(values), *values))

    def u32(self, address):
        return int.from_bytes(self.board.read_memory(address, 4), 'little')

    def call(self, entry, args=(), *, limit=6000000):
        result = self.h.call(entry, args, max_instructions=limit, cpsr=0x53)
        self.calls.append(result)
        if not result['returned'] or result['failure']:
            raise AssertionError((hex(entry), result['failure'], result['registers']))
        return result['return_value']

    def _kernel(self):
        for entry in (0x40430, 0x43b78, 0x43f2c, 0x44b38, 0x47648, 0x43bd4, 0x48f00, 0x4b454, 0x4810c):
            self.call(entry)
        self.words(self.ABI, 4, 0)
        assert self.call(0x4d464, (1, self.ABI)) == 0
        for address, value in ((0xfff00374, 0x400600e0), (0xfff00378, 0x78),
                (0xfff00434, 1), (0xfff0042c, 0x4005db38),
                (0x4005db40, self.ABI+0x80), (self.ABI+0xa4, 1),
                (0xfff0030c, 0), (0xaf479c, 1)):
            self.words(address, value)
        self.call(0x44058, (self.u32(0xfff0031c), 0x4005db38))
        self.h.load_ram(((0x18, struct.pack('<I', 0xe59ff018)),
                         (0x38, struct.pack('<I', 0x40204))))
        self.caller.put(0xfff5002c,5,2)
        self.caller.put(0xfff50028,0xf00,2)
        for offset in (0x34,0x38):self.caller.put(0xfff50000+offset,0xee01,2)
        for offset in (0x36,0x3a):self.caller.put(0xfff50000+offset,0xffff,2)
        select_card(self.caller)
        self.caller.put(0xfff50030,0xffff,2)
        for offset,value in ((0x68,0),(0x108,0),(0x150,0),(0x190,0x20000000),(0xe8,0x4000),
                             (0x538,0x9b0eb4),(0x938,12),(0x88,0x4000)):
            self.caller.put(0xfffb3000+offset,value)

    def _volume(self):
        self.h.load_ram(((self.POOL,bytes(0x100000)),(self.VOLUME,bytes(0x17000))))
        # The declared mounted ABI has no cached directory from prior media.
        self.words(0xcc439c,0)
        v = self.geometry
        for address, value in ((0xc59208, 0), (0xc5920c, 1), (0xc59220, 1),
                (0xc5923c, 0x1234), (0xc59244, self.medium_input.sectors),
                (0xc65efc, 6), (0xc64c60, 0), (0xc9bde4, 6), (0xc64c54, self.POOL)):
            self.words(address, value)
        self.words(self.ABI+0x200, self.POOL, 0x100000, 0x1000, 16, 0, ord('C'), 0)
        assert self.call(0x99c9d0, (self.ABI+0x200, self.ABI+0x240, self.ABI+0x244)) == 0
        volume = bytearray(0xa4)
        struct.pack_into('<6I', volume, 0, 0, self.medium_input.sectors, 0, 0, 2, 0)
        struct.pack_into('<I', volume, 0x18, v['fat_sectors'])
        struct.pack_into('<HHH', volume, 0x1c, 512, 32, 0)
        struct.pack_into('<6I', volume, 0x24, v['partition_start'], v['fat_start'], 2, v['data_start'], v['clusters'], v['clusters']+1)
        def used_clusters(entries):
            return sum(1+used_clusters(entry['children']) if entry['kind']=='directory'
                       else (entry['bytes']+v['sectors_per_cluster']*512-1)//(v['sectors_per_cluster']*512)
                       for entry in entries)
        used = 1 + used_clusters(json.loads(self.medium_input.tree()))
        struct.pack_into('<II', volume, 0x3c, self.next_free_cluster if self.next_free_cluster is not None else used+2, v['clusters']-used)
        struct.pack_into('<H', volume, 0x48, v['sectors_per_cluster'])
        volume[0x4a:0x4c] = bytes((2, 2))
        struct.pack_into('<I', volume, 0x7c, 7)
        struct.pack_into('<HH', volume, 0x9c, 1, 6)
        self.h.load_ram(((self.u32(0xc591d8), volume),))
        assert self.call(0x9a1344, (0, self.u32(self.ABI+0x240), self.u32(self.ABI+0x244))) == 0
        self.words(0xc57efc, self.VOLUME)
        self.words(self.VOLUME+0x114, 0)
        self.words(self.VOLUME+0x16c70, 16)
        self.words(self.VOLUME+0x16bf8, v['sectors_per_cluster']*512)
        self.words(self.VOLUME+0x2600, 1)
        self.words(self.VOLUME+0x2210, 1)
        self.board.write_memory(self.VOLUME, b'DSCF')
        self.board.write_memory(0xb443c8, bytes.fromhex('43010000080000004201010007000000'))

    def _queues(self):
        self.call(0x9c29e4, (0x9c1050,))
        self.words(0xfff0037c, 0x40057c50)
        self.words(0xfff0038c, 0x4005d1b0)
        self.words(0xfff00380, self.FILE_QUEUE)
        self.words(0xfff00390, self.FILE_QUEUE)
        for index, queue in enumerate((self.FILE_QUEUE, self.MEDIA_QUEUE)):
            scratch = self.ABI+0x400+index*0x2000
            self.words(scratch, 0, 16, scratch+0x100)
            assert self.call(0x4d564, (queue, scratch)) == 0
            self.words(scratch, 0, 16, 128, scratch+0x200)
            assert self.call(0x4d78c, (queue, scratch)) == 0
            self.words(0xaf479c+(queue-1)*4, 1)
            self.words(0x40d69f04+queue*4, 128)
        self.words(self.ABI+0x1800, 0, 1, 1)
        assert self.call(0x4d370, (0x40, self.ABI+0x1800)) == 0

    def _clock(self):
        # Stock timer heap/IRQ. Period is an explicit virtual hardware input;
        # it permits genuine SD retry backoff and RTOS timeout expiration.
        self.call(0x44b38)
        self.words(self.ABI+0x1900, 0x40b28, 0, 15, 1, 1)
        assert self.call(0x429b4, (0x20, self.ABI+0x1900)) == 0
        assert self.call(0x42b00, (0x20,)) == 0
        self.caller.put(0xfff91000, 0)
        self.caller.put(0xfff91004, 1875)
        self.caller.put(0xfff91008, 0x23)

    def pending(self, queue):
        return self.u32(0x40057c50+(queue-1)*0x20+0x14)

    def pump(self, *, limit=1024):
        """Receive real packets and execute the stock media handler table.

        This is a bounded media-task caller, without the command task's
        multi-client selector scheduling. It supplies neither a result nor
        a callback: handlers generate both and drive the SD controller.
        """
        for _ in range(limit):
            if self.pending(self.MEDIA_QUEUE):
                queue = self.MEDIA_QUEUE
            elif self.pending(self.FILE_QUEUE):
                queue = self.FILE_QUEUE
            else:
                return
            # StorageCommand = HBB, size, pointer (three words).
            self.words(self.PACKET, 0, 80, self.PAYLOAD)
            assert self.call(0x9c2f3c, (queue, self.PACKET)) == 0
            command = self.u32(self.PACKET) & 0xffff
            self.commands.append((queue, command))
            operation = {0x2c06:'list',0x2c18:'read',0x2c19:'write'}.get(command)
            if operation:self.operations.append((operation, command))
            for index in range(64):
                code, handler = struct.unpack('<2I', self.board.read_memory(0xb443d8+index*8, 8))
                if code == command:
                    self.call(handler, (self.PACKET,))
                    break
                if not code:
                    raise AssertionError(f'Unknown media command {command:#x}')
            else:
                raise AssertionError('Unterminated stock media handler table')
        raise AssertionError('Storage task pump did not become idle')

    def replace_files(self, files, *, read_only=()):
        """Install external media while idle and rebuild the mounted ABI."""
        if self.card.state()['busy'] or self.pending(self.FILE_QUEUE) or self.pending(self.MEDIA_QUEUE):
            raise ValueError('Replace fixture media only after storage tasks drain')
        self.medium_input = format_card(files.items(), read_only=read_only)
        self.next_free_cluster = None
        self.geometry=json.loads(self.medium_input.geometry())
        self.board.native.card_insert('sd',self.medium_input,True,False)
        self._volume()

    def files(self):
        result={}
        def visit(entries):
            for entry in entries:
                if entry['kind']=='directory':visit(entry['children'])
                else:result[entry['path'].removeprefix('/')]=self.card.read(entry['path'])
        visit(self.card.tree()['entries'])
        return result

    def set_available(self, available):
        """Declare the upstream media service's mounted/removed state.

        The controller receives explicit external contacts. This isolated
        fixture has no GPIO/card-detect task; no file operation is substituted.
        """
        self.card.set_inserted(available)
        self.words(self.VOLUME+0x114, 0 if available else 0xffffffff)

    def read_file(self, path):
        """Observe completed disk sectors without changing guest/media state."""
        return self.card.read(path)
