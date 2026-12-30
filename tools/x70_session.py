"""Shared host protocol for normal ff80 REC sessions and RustBoard rehearsals.

Stock settings entries and the shared x70_file protocol are described by the placed manifest.
No USB connection or camera action happens on import.
"""
import re
import struct
import time
import subprocess
from pathlib import Path
from datetime import datetime, timezone

CREC=0x15e4ebc+2*70


def execution_lock_path():
    """All worktrees share the primary checkout's camera execution lock."""
    rows=subprocess.check_output(['git','worktree','list','--porcelain'],
        cwd=Path(__file__).resolve().parents[1],text=True).splitlines()
    primary=next(row.removeprefix('worktree ') for row in rows if row.startswith('worktree '))
    return Path(primary)/'.tools/rec-execution-probe.lock'


def symbol(manifest, name, load=False):
    s = next(s for s in manifest['symbols'] if s['name'] == name)
    return int(s['load_address' if load else 'address'], 16)


def session_symbol(name):
    return 'x70_'+name if name == 'file' or name.startswith('file_') else 'film_probe_'+name


async def no_operation(*args):
    pass


class Files:
    """Shared card-file protocol; buffer capacity comes from manifest."""
    NAMES=('file_state', 'file_status', 'file_handle', 'file_bytes', 'file_ops', 'file_enqueue_status', 'file_path', 'file_buf',
           'file_source')

    def __init__(self, manifest, write, read, call, sync=no_operation, ready=lambda: True):
        self.manifest = manifest
        self.a = {n: symbol(manifest, session_symbol(n), load=True) for n in self.NAMES}
        self.entries = {'file': symbol(manifest, 'x70_file')}
        self._write, self._read, self._call, self.sync = write, read, call, sync
        self.ready = ready
        self.FILE_CHUNK = next(s['size'] for s in manifest['symbols'] if s['name'] == 'x70_file_buf')

    async def word(self, name):
        return struct.unpack('<I', ((await self._read(self.a[name], 4))))[0]

    async def put(self, name, raw):
        (await self._write(self.a[name], raw))
        if ((await self._read(self.a[name], len(raw)))) != raw:
            raise RuntimeError(f'{session_symbol(name)} write did not verify')

    async def _file(self, op, size=0, sleep=no_operation):
        if (await self.word('file_state')) == 1:
            raise RuntimeError('Previous card request remains pending; no new request submitted')
        ((await self._call(self.entries['file'], op | size << 8)))
        if (await self.word('file_enqueue_status')):
            raise RuntimeError('Card request refused because a previous request is pending')
        while (await self.word('file_state')) == 1:
            (await sleep(0.02))  # Explicit emulator progress pump; camera default is event-only.
        state, status = (await self.word('file_state')), struct.unpack('<i', struct.pack('<I', (await self.word('file_status'))))[0]
        return state == 2, status

    async def fetch(self, path, sleep=no_operation, limit=None):
        """Card file through the stock storage requests, in chunks: the whole
        file, or its first `limit` bytes. `path` is 'X:\\DCIM\\...'; the
        camera's current drive replaces byte 0."""
        raw = path.encode('ascii') + b'\0'
        if len(raw) > 48:
            raise ValueError('path too long')
        (await self.put('file_path', raw))
        (await self.sync())
        ok, status = (await self._file(1, sleep=sleep))
        if not ok:
            raise FileNotFoundError(f'{path}: open status {status}')
        data = bytearray()
        try:
            while True:
                ok, status = (await self._file(2, self.FILE_CHUNK, sleep=sleep))
                if not ok:
                    raise RuntimeError(f'{path}: read status {status} after {len(data)} bytes')
                n = struct.unpack('<i', struct.pack('<I', (await self.word('file_bytes'))))[0]
                if n <= 0:
                    break
                data += ((await self._read(self.a['file_buf'], n)))
                if n < self.FILE_CHUNK or (limit is not None and len(data) >= limit):
                    break
        except BaseException:
            # A timed-out storage request still owns its callback/buffer.
            # Do not enqueue abort into that pending operation or free it.
            if self.ready() and (await self.word('file_state')) != 1:
                (await self._file(4, sleep=sleep))
            raise
        (await self._file(3, sleep=sleep))
        return bytes(data if limit is None else data[:limit])

    async def rewrite(self, path, data, upload):
        """Update an existing card file from offset zero, retaining its directory entry.
        Each piece is uploaded over USB into the stock service buffer
        (fujicam.x70_upload.UploadBuffer) and written to the card from there (session-io
        op 6 with x70_file_source). Returns the seconds spent per step, summed over pieces."""
        rewrite_abi = symbol(self.manifest, 'x70_file_rewrite_abi', load=True)
        if (await self._read(rewrite_abi, 4)) != struct.pack('<I', 1):
            raise RuntimeError('Require the tested in-place rewrite ABI before opening the target')
        timing = dict(open=0.0, check=0.0, send=0.0, verify=0.0, card=0.0, close=0.0, pieces=0)
        started = time.monotonic()
        await self.put('file_path', path.encode('ascii') + b'\0')
        await self.sync()
        ok, status = await self._file(5)
        timing['open'] = time.monotonic() - started
        if not ok:
            raise RuntimeError(f'{path}: update-open/seek status {status}')
        good = False
        data = memoryview(data).cast('B')
        try:
            for at in range(0, len(data), upload.limit):
                piece = data[at:at + upload.limit]
                source = await upload.upload(piece)
                for step in ('check', 'send', 'verify'):
                    timing[step] += upload.timing[step]
                started = time.monotonic()
                await self.put('file_source', struct.pack('<I', source))
                ok, status = await self._file(6, len(piece))
                written = await self.word('file_bytes')
                timing['card'] += time.monotonic() - started
                timing['pieces'] += 1
                if not ok or written != len(piece):
                    raise RuntimeError(f'{path} at {at:#x}: status {status}, wrote {written} of {len(piece)}')
            good = True
        finally:
            if self.ready():
                started = time.monotonic()
                await self.put('file_source', struct.pack('<I', 0))
                ok, status = await self._file(3 if good else 4)
                timing['close'] = time.monotonic() - started
                if good and not ok:
                    raise RuntimeError(f'{path}: close status {status}')
        return {k: round(v, 2) if isinstance(v, float) else v for k, v in timing.items()}

    async def restore(self, path, data, sleep=no_operation):
        """Restore exact bytes, or remove the path when its prior value was absent.

        The caller must first quiesce every other card writer. Failed or pending
        requests are left for the runtime recovery path, never overwritten.
        """
        async def exists():
            rows = await self.list(path, sleep=sleep)
            name = path.rsplit('\\', 1)[-1].upper()
            matches = [row for row in rows if row['name'].upper() == name]
            if len(matches) > 1:
                raise RuntimeError(f'{path}: ambiguous directory entry')
            return matches[0] if matches else None
        if data is None:
            if await exists():
                await self.remove(path, sleep=sleep)
            if await exists():
                raise RuntimeError(f'{path}: deletion did not verify')
            return
        data = bytes(data)
        if not data:
            # The close-with-truncate command refuses a zero limit.
            await self.restore(path, None, sleep=sleep)
        await self.put('file_path', path.encode('ascii') + b'\0')
        await self.sync()
        ok, status = await self._file(9, sleep=sleep)
        if not ok:
            raise RuntimeError(f'{path}: create status {status}')
        good = False
        try:
            for at in range(0, len(data), self.FILE_CHUNK):
                piece = data[at:at + self.FILE_CHUNK]
                await self.put('file_buf', piece)
                ok, status = await self._file(6, len(piece), sleep=sleep)
                written = await self.word('file_bytes')
                if not ok or written != len(piece):
                    raise RuntimeError(f'{path} at {at:#x}: status {status}, wrote {written} of {len(piece)}')
            if data:
                await self.put('file_buf', struct.pack('<I', len(data)))
            ok, status = await self._file(12 if data else 3, sleep=sleep)
            if not ok:
                raise RuntimeError(f'{path}: close status {status}')
            good = True
        finally:
            if not good and self.ready() and await self.word('file_state') != 1:
                await self._file(4, sleep=sleep)
        row = await exists()
        if row is None or row['bytes'] != len(data) or (data and await self.fetch(path, sleep=sleep) != data):
            raise RuntimeError(f'{path}: restored bytes did not verify')

    async def list(self, pattern, skip=0, sleep=no_operation):
        """One page of {bytes, name} entries; skip counts matching files."""
        api = symbol(self.manifest, 'x70_file_api', load=True)
        header = await self._read(api, 8)
        magic, version = struct.unpack('<2I', header) if len(header) == 8 else (0, 0)
        if magic != 0x314c4946 or not 2 <= version <= 3:
            raise RuntimeError('Folder listing requires file-service ABI 2 or 3')
        if type(skip) is not int or not 0 <= skip <= 0xffffff:
            raise ValueError('invalid folder listing skip count')
        if (not re.fullmatch(r'[A-Z]:\\(?:[A-Za-z0-9._-]+\\)*[A-Za-z0-9._*?-]{1,12}', pattern)
                or any(part in ('.', '..') for part in pattern.split('\\'))):
            raise ValueError('invalid camera folder pattern')
        raw = pattern.encode('ascii') + b'\0'
        if len(raw) > 48:
            raise ValueError('path too long')
        if await self.word('file_state') == 1:
            raise RuntimeError('Previous card request remains pending; no new request submitted')
        if await self.word('file_handle') != 0xffffffff:
            raise RuntimeError('Another camera file is open')
        await self.put('file_path', raw)
        await self.sync()
        ok, status = await self._file(8, skip, sleep=sleep)
        if not ok:
            raise OSError(f'{pattern}: list status {status}')
        count = await self.word('file_bytes')
        if count > self.FILE_CHUNK or count % 24:
            raise RuntimeError('Invalid folder listing byte count')
        if not count:
            return []
        data = await self._read(self.a['file_buf'], count)
        if len(data) != count:
            raise RuntimeError('Incomplete folder listing')
        entries = []
        for offset in range(0, count, 24):
            size, raw_name = struct.unpack_from('<I20s', data, offset)
            name, separator, padding = raw_name.partition(b'\0')
            if (not separator or any(padding)
                    or not re.fullmatch(rb'[\x20-\x7e]{1,19}', name)
                    or re.search(rb'[\\/:]', name) or name in (b'.', b'..')):
                raise RuntimeError('Invalid folder listing name')
            entries.append(dict(bytes=size, name=name.decode('ascii')))
        return entries

    async def remove(self, path, sleep=no_operation):
        raw=path.encode('ascii')+b'\0'
        if len(raw)>48:raise ValueError('path too long')
        (await self.put('file_path',raw));(await self.sync())
        ok,status=(await self._file(7,sleep=sleep))
        if not ok:raise OSError(f'{path}: remove status {status}')


class Probe(Files):
    """Settings/photo session built on the shared file protocol."""
    NAMES=Files.NAMES+('last_directory','last_file','set_calls')
    def __init__(self, manifest, write, read, call, sync=no_operation, ready=lambda: True):
        super().__init__(manifest,write,read,call,sync,ready)
        self.entries.update({n:symbol(manifest,'film_probe_'+n) for n in ('set','last_file_query')})

    async def set_setting(self, setting, code):
        """Stock ui_apply_setting(setting, code), as a menu selection ends."""
        ((await self._call(self.entries['set'], setting | code << 16)))

    async def last_photo(self):
        """(directory, file) numbers of the camera's last photo."""
        ((await self._call(self.entries['last_file_query'], 0)))
        return (await self.word('last_directory')), (await self.word('last_file'))




async def shutter(keys, sleep, before_full=None):
    """Camera-qualified timing, releasing held buttons when a callback fails."""
    (await keys.emit('S1', 'ON', allow_side_effects=True))
    try:
        (await sleep(1.2))
        if before_full is not None:(await before_full())
        try:
            (await keys.emit('S2', 'ON', allow_side_effects=True))
            (await sleep(0.3))
        finally:
            (await keys.emit('S2', 'OFF', allow_side_effects=True))
    finally:
        (await keys.emit('S1', 'OFF', allow_side_effects=True))


async def menu_cycle(io, record):
    """Stock menu exit hands settings to capture; never enters a picker."""
    (await io.keys('EXE_M'))
    for _ in range(6):
        (await io.sleep(1.0))
        if int.from_bytes((await io.read(CREC,4)),'little') in (4,5):break
        (await io.keys('DISP_B'))
    record.setdefault('menu_cycles', []).append(dict(at=datetime.now(timezone.utc).isoformat(),
        crec=int.from_bytes((await io.read(CREC,4)),'little')))


def use_bulk_reader(lease, bulk):
    """Uncached DRAM only, at most 1 MiB; preserve the prior reader as fallback."""
    slow_read=lease.read
    async def read_callback(address, size):
        return await bulk.read(address, size) if 1073741824 <= address and address + size <= 1610612736 and (0 < size <= min(1048576, bulk.capacity)) else await slow_read(address, size)
    lease.read=read_callback
    return lease.read


def card_lifecycle(manifest):
    """Shared session-io/cardio state addresses from the checked placed manifest."""
    symbols = {s['name']: s for s in manifest['symbols']}
    result = {}
    for name in ('file_state', 'file_handle', 'file_ops', 'raf_job'):
        symbol = symbols.get(session_symbol(name))
        if symbol:
            address = int(symbol['load_address'], 16)
            region = manifest['regions'][0]
            base = int(region['address'], 16)
            if symbol['size'] < 4 or not base <= address <= base + region['size'] - 4:
                raise RuntimeError('Card lifecycle state is outside the saved image')
            result[name] = address
    return result


async def require_card_idle(manifest, read):
    addresses = card_lifecycle(manifest)
    for _ in range(2):
        for name in ('file_state', 'raf_job'):
            if name in addresses and int.from_bytes((await read(addresses[name] | 0x40000000, 4)), 'little') == 1:
                raise RuntimeError('Card callback remains pending; retain the installed region and retry after completion')
    return addresses


async def close_owned_card(lease):
    """Abort-close only the completed file handle owned by this verified mod image."""
    manifest = lease.rebuilt or lease.manifest
    addresses = (await require_card_idle(manifest, lease.read))
    if not {'file_state', 'file_handle', 'file_ops'} <= addresses.keys():
        return
    handle = int.from_bytes((await lease.read(addresses['file_handle'] | 0x40000000, 4)), 'little', signed=True)
    ops = int.from_bytes((await lease.read(addresses['file_ops'] | 0x40000000, 4)), 'little')
    if handle < 0 or not ops:
        return
    async def call(address, argument):
        (await lease.check_lease())
        if not lease.region_base <= address < lease.region_base + lease.runtime['code_size']:
            raise RuntimeError('Card close callback is outside the verified image')
        lease.extra_callbacks.add(address)
        try:
            (await lease.query(address, argument, void=True))
        finally:
            lease.extra_callbacks.discard(address)
    async def read_callback_2(a, n):
        return await lease.read(a | 1073741824, n)
    protocol = Probe(manifest, lease.write, read_callback_2, call,
                     ready=lambda: lease.camera.ready and not (lease.query_pending or lease.worker_pending))
    ok, status = (await protocol._file(4))
    lease.r['card_cleanup'] = dict(handle=handle, status=status, complete=ok)
    lease.save()
    if not ok or int.from_bytes((await lease.read(addresses['file_handle'] | 0x40000000, 4)), 'little', signed=True) >= 0:
        raise RuntimeError('Previous calibration file handle did not close; retain its region')
    (await require_card_idle(manifest, lease.read))
