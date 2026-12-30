"""X70 1.10 E0 upload into an explicitly owned runtime allocation.

The stock 0x760001 handler takes its destination from service_buffer. Borrow
that data pointer while the exclusive ff80 session uploads, then restore it
before any mod code or hooks run. No instruction or configuration is patched.
"""
from datetime import datetime, timezone
from hashlib import sha256
import struct
import time

from fujimod import usb

from tools import firmware_registry as registry

BUFFER = 0x015223b4
PIECE = 0x10000
# Matching decomp definitions, including their literal pools. D0 receives its
# command into service_payload_buffer, independently of service_buffer.
CODE = ((0x10ad3b4, 0x98), (0x10ad4c8, 0x8c),
        (0x10acccc, 0x130), (0x10ae390, 0xec))


def padded_size(size):
    if type(size) is not int or size <= 0:
        raise ValueError('Upload size must be positive')
    return usb.OwnedUpload.padded_size(size, PIECE)


def expected_code(profile):
    if profile.entry['id'] != 'x70-110':
        raise ValueError('Runtime bulk upload requires X70 1.10')
    manifest = registry.mapped_manifest(profile.entry)
    for address, size in CODE:
        section = next(s for s in manifest['sections']
                       if s['address'] <= address and address + size <= s['address'] + s['size'])
        raw = (registry.ROOT / section['file']).read_bytes()
        offset = address - section['address']
        yield address, raw[offset:offset + size]


class RuntimeUpload:
    def __init__(self, lease):
        self.lease = lease
        self.borrowed = False
        self.original = None
        self.destinations = ()

    async def qualify(self, profile):
        checks = []
        for address, expected in expected_code(profile):
            if await self.lease.read(address | 0x40000000, len(expected)) != expected:
                raise RuntimeError(f'Runtime upload instruction mismatch at {address:#x}')
            checks.append(dict(address=hex(address), size=len(expected),
                               sha256=sha256(expected).hexdigest()))
        self.lease.r['bulk_upload_checks'] = checks
        self.lease.save()

    def permits(self, address, raw):
        return (self.borrowed and address == BUFFER and len(raw) == 4
                and raw in (self.original, *self.destinations))

    async def restore(self):
        if not self.borrowed:
            return
        if self.lease.session.state != usb.SessionState.Ready:
            raise RuntimeError('Bulk upload completion unknown; retain allocation and destination')
        # Use the cached alias: this is the word the stock CPU0 handler reads.
        pointer = await self.lease.read(BUFFER, 4)
        if pointer not in (self.original, *self.destinations):
            raise RuntimeError('Bulk upload destination ownership lost; no repair or free')
        if pointer != self.original:
            await self.lease.write(BUFFER, self.original)
        self.borrowed = False
        self.lease.r['bulk_upload']['pointer_restored'] = True
        self.lease.save()

    async def upload(self, address, raw, allocation_end):
        raw = bytes(raw)
        count = padded_size(len(raw))
        # The tail workaround sends whole 64 KiB pieces. Padding must belong to
        # this allocation too, rather than overwriting the next heap chunk.
        if (address % 32 or not self.lease.write_allowed(address, bytes(count))
                or address + count > allocation_end):
            raise RuntimeError('Bulk upload padding is outside the owned allocation')
        arguments = await self.lease.read(BUFFER, 20)
        capacity = int.from_bytes(arguments[16:20], 'little')
        chunk_size = capacity - capacity % PIECE
        if chunk_size < PIECE:
            raise RuntimeError('Stock upload capacity is smaller than one upload piece')
        self.original = arguments[:4]
        if not 0x40000000 <= int.from_bytes(self.original, 'little') < 0x60000000:
            raise RuntimeError('Stock upload buffer is outside uncached DRAM')
        self.destinations = tuple(struct.pack('<I', address + offset | 0x40000000)
                                  for offset in range(0, len(raw), chunk_size))
        self.lease.r['bulk_upload'] = dict(destination=hex(address | 0x40000000),
            original_pointer=self.original.hex(), bytes=len(raw), padded_bytes=count,
            sha256=sha256(raw).hexdigest(), capacity=capacity, chunk_size=chunk_size,
            chunks=[dict(offset=offset, address=hex(address + offset | 0x40000000),
                         bytes=min(chunk_size, len(raw) - offset))
                    for offset in range(0, len(raw), chunk_size)], pointer_restored=False)
        self.borrowed = True
        self.lease.save()
        if not all(self.lease.write_allowed(BUFFER, value)
                   for value in (self.original, *self.destinations)):
            raise RuntimeError('Bulk upload pointer is outside the lease write policy')
        for destination in self.destinations:
            for step, value in (('borrow', destination), ('restore', self.original)):
                self.lease.r.setdefault('ram_writes', []).append(dict(address=hex(BUFFER), size=4,
                    sha256=sha256(value).hexdigest(), step=step,
                    attempted_utc=datetime.now(timezone.utc).isoformat()))
        self.lease.save()
        image = usb.OwnedUpload(address | 0x40000000, allocation_end - address,
                                address | 0x40000000, raw, PIECE, 32)
        started = time.monotonic()
        await self.lease.session.upload_owned_chunks(image, BUFFER,
            int.from_bytes(self.original, 'little'), 4, BUFFER + 16, capacity)
        self.borrowed = False
        self.lease.r['bulk_upload'].update(pointer_restored=True,
            transfer_seconds=time.monotonic() - started)
        self.lease.save()
