"""X70 1.10 headroom: small host walks and locked runtime heap snapshots.

The main/graphics host decoders are offline validation references, never a camera fallback.
"""
from datetime import datetime, timezone
import hashlib
import struct
import secrets

RAM_END = 0x20000000
MAX_NODES = 8192
PAGE = 4096


class MetadataError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise MetadataError(message)


def physical(address):
    require(0 <= address <= 0xffffffff, 'Invalid address')
    return address & 0x3fffffff


class Reader:
    def __init__(self, read):
        self.device_read = read
        self.pages, self.observed = {}, {}

    async def prefetch(self, address, size):
        require(address % PAGE == 0 and size % PAGE == 0 and 0 < address < address+size <= RAM_END,
                'Prefetch outside DRAM')
        for start in range(address, address+size, 0x40000):
            count = min(0x40000, address+size-start)
            require(len(self.pages)+count//PAGE <= 2048, 'Metadata page budget exceeded')
            raw = await self.device_read(start | 0x40000000, count)
            require(len(raw) == count, 'Short metadata read')
            for offset in range(0, count, PAGE):
                self.pages[start+offset] = raw[offset:offset+PAGE]

    async def raw(self, address, size):
        address = physical(address)
        require(0 < address and 0 < size <= 0x100000 and address+size <= RAM_END,
                'Metadata read outside DRAM')
        result = bytearray()
        cursor = address
        while cursor < address+size:
            page = cursor & ~(PAGE-1)
            if page not in self.pages:
                await self.prefetch(page, PAGE)
            count = min(address+size-cursor, PAGE-(cursor-page))
            result.extend(self.pages[page][cursor-page:cursor-page+count])
            cursor += count
        result = bytes(result)
        self.observed[address, size] = result
        return result

    async def words(self, address, count=1):
        return struct.unpack('<'+str(count)+'I', await self.raw(address, count*4))

    async def word(self, address):
        return (await self.words(address))[0]

    async def confirm(self, second=None):
        second = second if second is not None else Reader(self.device_read)
        for (address, size), raw in self.observed.items():
            require(await second.raw(address, size) == raw, 'Allocator metadata changed during collection')
        digest = hashlib.sha256()
        for (address, size), raw in sorted(self.observed.items()):
            digest.update(struct.pack('<2I', address, size)+raw)
        return dict(metadata_sha256=digest.hexdigest(), metadata_bytes=sum(len(x) for x in self.observed.values()))


def metrics(total, free, **extra):
    require(0 <= sum(free) <= total and all(n > 0 for n in free), 'Impossible free capacity')
    return dict(total_bytes=total, free_bytes=sum(free), largest_free_block=max(free, default=0),
                free_block_count=len(free), **extra)


def inactive(**extra):
    return dict(status='inactive', total_bytes=None, free_bytes=None, largest_free_block=None,
                free_block_count=None, **extra)


def spans_disjoint(spans, low, high):
    previous = low
    for start, size in sorted(spans):
        require(size > 0 and previous <= start and start+size <= high, 'Overlapping or out-of-range blocks')
        previous = start+size


async def main_malloc(r):
    arena, begin, limit = 0xbd8c58, 0xdd86a0, 0xf58680
    brk = await r.word(0xb650ec)
    brk = physical(brk)
    require(begin <= brk <= limit, 'Main heap break outside stock bounds')
    words = await r.words(arena, 259)
    top = physical(words[2])
    require(begin <= top < brk, 'Main heap has no initialized top chunk')
    top_size = (await r.word(top+4)) & ~7
    require(top_size >= 16 and top+top_size <= brk, 'Invalid main top chunk')
    free, spans, visited = [], [], set()
    for index in range(1, 128):
        sentinel = arena+index*8
        current, last = physical(words[index*2+2]), physical(words[index*2+3])
        previous = sentinel
        while current != sentinel:
            require(current not in visited and len(visited) < MAX_NODES, 'Cyclic/oversized main free list')
            require(begin <= current <= brk-16 and current % 8 == 0, 'Main free pointer outside heap')
            visited.add(current)
            _, flags, following, backward = await r.words(current, 4)
            size = flags & ~7
            require(size >= 16 and current+size <= brk and physical(backward) == previous,
                    'Invalid main free chunk links/size')
            require(not (await r.word(current+size+4)) & 1, 'Main bin contains an in-use chunk')
            free.append(size); spans.append((current, size))
            previous, current = current, physical(following)
        require(previous == last, 'Main bin tail disagrees')
    spans.append((top, top_size))
    spans_disjoint(spans, begin, brk)
    tail = limit-brk
    free.append(top_size+tail if top+top_size == brk else top_size)
    extents = spans[:-1]+[(top, free[-1])]
    if tail and top+top_size != brk:
        free.append(tail)
        extents.append((brk, tail))
    return metrics(limit-begin, free, committed_bytes=brk-begin, uncommitted_tail_bytes=tail,
                   top_bytes=top_size, break_address=hex(brk),
                   free_extents=[dict(address=hex(base), bytes=size) for base, size in sorted(extents)],
                   metric_basis='Chunk spans including headers; uncommitted sbrk tail joins the top only when adjacent. Not a maximum malloc request; page rounding and minimum top reserve still apply.')


async def graphics(r):
    initialized, capacity = await r.words(0xcd08e0, 2)
    if not initialized:
        return inactive(declared_capacity_bytes=0x500000)
    require(capacity == 0x500000, 'Unexpected graphics heap capacity')
    sentinel, pool = 0xcd08e8, 0xce4904
    current, last = [physical(n) for n in await r.words(sentinel, 2)]
    previous, seen, free, spans = sentinel, set(), [], []
    while current != sentinel:
        require(pool <= current < pool+1024*32 and (current-pool) % 32 == 0,
                'Graphics node outside descriptor pool')
        require(current not in seen, 'Cyclic graphics chunk list')
        seen.add(current)
        w = await r.words(current, 8)
        require(physical(w[1]) == previous and w[7] in (0, 1), 'Invalid graphics chunk links/state')
        base, size = physical(w[5]), w[6]
        if size:
            spans.append((base, size))
            if w[7] == 1:
                free.append(size)
        previous, current = current, physical(w[0])
    require(previous == last, 'Graphics list tail disagrees')
    spans_disjoint(spans, 0x3147000, 0x3147000+capacity)
    require(sum(n for _, n in spans) == capacity, 'Graphics chunks do not cover capacity')
    return metrics(capacity, free, metric_basis='Free physical chunk spans before alignment padding')


async def graphics_descriptors(r, large):
    sentinel, pool, count, stride = ((0xce48f8, 0xce4904, 1024, 32) if large else
                                    (0xcd08d0, 0xcd08f4, 4096, 20))
    if not await r.word(0xcd08e0):
        return inactive(declared_capacity_bytes=count*stride)
    current, last = [physical(n) for n in await r.words(sentinel, 2)]
    previous, seen = sentinel, set()
    while current != sentinel:
        require(pool <= current < pool+count*stride and (current-pool) % stride == 0,
                'Graphics free descriptor outside its pool')
        require(current not in seen, 'Cyclic descriptor list')
        seen.add(current)
        following, backward = await r.words(current, 2)
        require(physical(backward) == previous, 'Descriptor back-link disagrees')
        previous, current = current, physical(following)
    require(previous == last, 'Descriptor tail disagrees')
    return metrics(count*stride, [stride]*len(seen), block_bytes=stride,
                   metric_basis='Fixed descriptor slots; adjacent slots cannot satisfy a larger allocation')


async def font(r):
    handle = physical(await r.word(0x18494f0))
    if not handle:
        return inactive(declared_capacity_bytes=0xae000)
    require(handle == 0x25fe000, 'Font heap is not at its declared base')
    header = await r.words(handle, 14)
    require(await r.raw(handle, 8) == await r.raw(0x1b41318, 8), 'Font heap magic differs')
    offset, capacity = header[2], header[4]
    require(capacity == 0xae000 and header[8] == capacity, 'Invalid font heap capacity')
    head, seen, free, spans = offset, set(), [], []
    while True:
        require(0x38 <= offset <= capacity-12 and offset % 8 == 0 and offset not in seen,
                'Invalid/cyclic font free block')
        seen.add(offset)
        size, _, following = await r.words(handle+offset, 3)
        require(size % 8 == 0 and offset+8+size <= capacity, 'Invalid font free size')
        if size:
            free.append(size); spans.append((offset, size+8))
        offset = following
        if offset == head:
            break
        require(len(seen) < MAX_NODES, 'Font free-list limit exceeded')
    spans_disjoint(spans, 0x38, capacity)
    return metrics(capacity, free, metric_basis='Free payload bytes; eight-byte block headers and heap header excluded from free bytes')


async def feature(r, secondary):
    units, base, first, last = await r.words(0x1520aa0+16*secondary, 4)
    if not units:
        return inactive()
    base, first, last = map(physical, (base, first, last))
    total = units*8
    require(32 <= total <= 0x1000000 and base+total <= RAM_END and first == base and
            last == base+total-8, 'Invalid feature heap bounds')
    current, seen, free, spans = first, set(), [], []
    while True:
        require(base <= current <= last and current % 8 == base % 8 and current not in seen,
                'Invalid/cyclic feature free node')
        seen.add(current)
        following, size = await r.words(current, 2)
        if size:
            require(size % 8 == 0, 'Unaligned feature free size')
            free.append(size); spans.append((current, size+8))
        current = physical(following)
        if current == first:
            break
        require(len(seen) < MAX_NODES, 'Feature node limit exceeded')
    spans_disjoint(spans, base, base+total)
    return metrics(total, free, metric_basis='Free payload bytes; eight-byte block headers and sentinels excluded')


async def network(r):
    large, small, used, capacity = await r.words(0x197e6f4, 4)
    if not capacity:
        return inactive(declared_capacity_bytes=0x322280)
    require(capacity <= 0x600000 and capacity % 4 == 0 and used*4 <= capacity, 'Invalid network heap capacity')
    base, seen, free, spans = 0x1d000000, set(), [], []
    for head in (large, small):
        current = physical(head)
        while current:
            require(base+4 <= current < base+capacity and current % 4 == 0 and current not in seen,
                    'Invalid/cyclic network free pointer')
            seen.add(current)
            words, following = await r.words(current-4, 2)
            require(0 < words < capacity//4, 'Invalid network free length')
            free.append(words*4); spans.append((current-4, words*4+4))
            current = physical(following)
            require(len(seen) < MAX_NODES, 'Network node limit exceeded')
    spans_disjoint(spans, base, base+capacity)
    return metrics(capacity, free, allocated_span_bytes=used*4,
                   metric_basis='Network/NetX are aliases of one heap. Free payload bytes exclude the four-byte block header.')


async def dispatch(r, task):
    arena, table, count = ((0xd6a6a0, 0xd6a0fc, 120) if task else (0xd12120, 0xd115c4, 240))
    cursor = physical(await r.word(0xbe07e8+(8 if task else 4)))
    total = 0x57800
    if not cursor:
        return inactive(declared_capacity_bytes=total)
    require(arena <= cursor <= arena+total, 'Dispatch arena cursor outside bounds')
    free, spans = [], []
    for i in range(count):
        base, size, active = await r.words(table+i*12, 3)
        if not base:
            require(not size and not active, 'Empty dispatch slot has metadata')
            continue
        base = physical(base)
        require(active in (0, 1), 'Invalid dispatch allocation state')
        spans.append((base, size))
        if not active:
            free.append(size)
    spans_disjoint(spans, arena, cursor)
    if cursor < arena+total:
        free.append(arena+total-cursor)
    return metrics(total, free, unassigned_tail_bytes=arena+total-cursor,
                   metric_basis='Inactive slots are reusable only by the same task/channel with the same size; not a general coalescing heap')


async def fixed(r, core, index):
    controls, configs = ((0x5d1b0, 0x5f578) if core == 0 else (0xed190, 0xef558))
    attributes, size, begin, end, exists = await r.words(configs+index*20, 5)
    if not exists:
        return dict(status='disabled', **metrics(0, []))
    begin, end = physical(begin), physical(end)
    require(0 < size <= 0x1000000 and begin < end <= RAM_END and (end-begin) % size == 0,
            'Invalid kernel fixed-pool configuration')
    require((end-begin)//size <= MAX_NODES, 'Fixed-pool block budget exceeded')
    _, _, config, cursor, recycled = await r.words(controls+index*20, 5)
    require(physical(config) == configs+index*20, 'Kernel pool configuration pointer differs')
    cursor, recycled = physical(cursor), physical(recycled)
    require(begin <= cursor <= end and (cursor-begin) % size == 0, 'Invalid fixed-pool cursor')
    count, seen = (end-cursor)//size, set()
    while recycled:
        require(begin <= recycled < cursor and (recycled-begin) % size == 0 and recycled not in seen,
                'Invalid/cyclic recycled fixed block')
        seen.add(recycled); count += 1
        recycled = physical(await r.word(recycled))
        require(len(seen) < MAX_NODES, 'Fixed-pool node limit exceeded')
    return metrics(end-begin, [size]*count, block_bytes=size, attributes=hex(attributes),
                   metric_basis='Fixed blocks; largest allocation is one block regardless of adjacent free blocks')


async def socket_receive(r):
    w = await r.words(0x1951038, 33)
    base, capacity, count = w[:3]
    if not base or not capacity:
        return inactive()
    base = physical(base)
    require(count <= 10 and capacity <= 0x1000000 and base+capacity <= RAM_END, 'Invalid socket receive arena')
    spans = [(physical(w[4+i*3]), w[5+i*3]) for i in range(count)]
    spans_disjoint(spans, base, base+capacity)
    free, cursor = [], base
    for address, size in sorted(spans):
        if address > cursor:
            free.append(address-cursor)
        cursor = address+size
    if cursor < base+capacity:
        free.append(base+capacity-cursor)
    return metrics(capacity, free, allocation_slots_remaining=10-count,
                   metric_basis='Unoccupied byte gaps; no further allocation when all ten descriptor slots are used')


async def ui_objects(r, bank):
    stride, count = 0xd4, 128
    base = 0x184c160+0x48+20+bank*count*stride
    free, cold = 0, 0
    for i in range(count):
        handle, _, _, state = await r.words(base+i*stride+4, 4)
        require(state in (0, 1, 2, 3), 'Invalid UI object allocation state')
        if state == 2:
            free += 1
            cold += handle == 0
    return metrics(count*stride, [stride]*free, immediately_unused_slots=cold,
                   metric_basis='Reclaimable fixed UI object slots; retained handles are cleared by stock reuse. Not a general byte heap.')


async def movie(r):
    begin, end, head, _, _, count = await r.words(0x18da248+0xb44, 6)
    if not begin and not end:
        return inactive()
    begin, end, current = physical(begin), physical(end)+1, physical(head)
    require(begin < end <= RAM_END and count <= MAX_NODES, 'Invalid movie allocation arena')
    spans, seen, previous = [], set(), 0
    while current:
        require(begin <= current <= end-64 and current not in seen, 'Invalid/cyclic movie allocation node')
        seen.add(current)
        w = await r.words(current, 16)
        require(physical(w[11]) == previous, 'Movie allocation back-link disagrees')
        spans.append((current, current+64))
        for index in range(3):
            address, size = physical(w[2+index*3]), w[3+index*3]
            if size:
                require(begin <= address < address+size <= end, 'Movie buffer outside arena')
                spans.append((address, address+size))
        previous, current = current, physical(w[10])
        require(len(seen) <= MAX_NODES, 'Movie node budget exceeded')
    require(len(seen) == count, 'Movie allocation count disagrees')
    free, cursor = [], begin
    for low, high in sorted(spans):
        if low > cursor:
            free.append(low-cursor)
        cursor = max(cursor, high)
    if cursor < end:
        free.append(end-cursor)
    return metrics(end-begin, free,
                   metric_basis='Gaps outside all listed MOV node headers and reserved buffer spans; ring order, atom reservation and alignment further restrict allocation')


async def collect_small_pools(read):
    """Two observations of bounded metadata, without stopping or calling firmware."""
    started = datetime.now(timezone.utc).isoformat()
    pools, observations = {}, {}
    reader = Reader(read)
    # Batch known contiguous metadata arrays instead of issuing one USB
    # transaction for each page. Only decoded fields enter the comparison.
    arrays = ((0x184c000, 0x85000), (0x5d000, 0x4000), (0xed000, 0x4000))
    for address, size in arrays:
        await reader.prefetch(address, size)
    async def capture(name, decoder, *args):
        reader.observed = {}
        try:
            result = await decoder(reader, *args)
            observations[name] = dict(reader.observed)
            pools[name] = dict(status='observed') | result
        except MetadataError as error:
            pools[name] = dict(status='unavailable', reason=str(error), total_bytes=None, free_bytes=None,
                               largest_free_block=None, free_block_count=None)
    for name, decoder, args in (
        ('font', font, ()), ('face_primary', feature, (False,)), ('face_secondary', feature, (True,)),
        ('network_netx', network, ()), ('task_stacks', dispatch, (True,)),
        ('channel_buffers', dispatch, (False,)), ('socket_receive', socket_receive, ()),
        ('movie', movie, ())):
        await capture(name, decoder, *args)
    for core, address in ((0, 0x4db78), (1, 0xddb3c)):
        count = await reader.word(address)
        if count > 122:
            pools[f'kernel{core}_fixed_pools'] = dict(status='unavailable', reason='Pool count exceeds stock table',
                total_bytes=None, free_bytes=None, largest_free_block=None, free_block_count=None)
            continue
        for index in range(count):
            await capture(f'kernel{core}_fixed_{index+1}', fixed, core, index)
    for bank in range(20):
        await capture(f'ui_objects_{bank}', ui_objects, bank)
    second = Reader(read)
    for address, size in arrays:
        await second.prefetch(address, size)
    for name, sample in observations.items():
        reader.observed = sample
        try:
            pools[name].update(await reader.confirm(second))
        except MetadataError as error:
            pools[name] = dict(status='unavailable', reason=str(error), total_bytes=None, free_bytes=None,
                               largest_free_block=None, free_block_count=None)
    return dict(started_utc=started, finished_utc=datetime.now(timezone.utc).isoformat(), pools=pools,
                transport_bytes=(len(reader.pages)+len(second.pages))*PAGE,
                limits='Small pools are read-only uncached USB RAM observations, no writes/guest calls/locks/cache flushes. Dirty CPU-cache metadata may not be visible. Metadata is compared twice; matching observations are not atomic and cannot exclude ABA changes. Main/graphics pools are merged from separately timed stock-lock runtime snapshots. Pools must not be summed. Free spans have allocator-specific header/alignment/slot restrictions. Inactive or changing/invalid metadata has null metrics.')


RUNTIME_BYTES = 108
RUNTIME_POOLS = ('main_malloc', 'graphics_5mib', 'graphics_allocation_descriptors', 'graphics_chunk_descriptors')


def decode_runtime(raw, token):
    if len(raw) != RUNTIME_BYTES:
        raise RuntimeError('Incomplete runtime heap result; lock release unconfirmed')
    abi, received, complete, released = struct.unpack_from('<3Ii', raw)
    if (abi, received, complete, released) != (1, token, 1, 0):
        raise RuntimeError('Runtime heap receipt invalid; lock release unconfirmed')
    result = {}
    for index, name in enumerate(RUNTIME_POOLS):
        status, total, free, largest, count = struct.unpack_from('<i4I', raw, 16+index*20)
        require(free <= total and largest <= free and bool(count) == bool(free), 'Invalid guest heap metrics')
        record = dict(status='observed', total_bytes=total, free_bytes=free,
                      largest_free_block=largest, free_block_count=count, source='guest_stock_lock',
                      stock_lock='0x43 (recursive main malloc)' if index == 0 else '0x5d (graphics heap)')
        if status:
            record.update(status='inactive' if status == 1 else 'unavailable', guest_status=status,
                          total_bytes=None, free_bytes=None, largest_free_block=None, free_block_count=None)
        result[name] = record
    committed, tail, ceiling = struct.unpack_from('<3I', raw, 96)
    result['main_malloc'].update(committed_bytes=committed, uncommitted_tail_bytes=tail, top_bytes=ceiling,
        metric_basis='Chunk spans including headers and extendible sbrk tail; not a maximum malloc request')
    result['graphics_5mib']['metric_basis'] = 'Free physical chunk spans before alignment padding'
    for name in RUNTIME_POOLS[2:]:
        result[name]['metric_basis'] = 'Fixed descriptor slots; largest request is one slot'
    return result


async def runtime_pools(manifest, read, call):
    from tools.x70_session import symbol
    token = secrets.randbits(32)
    entry = symbol(manifest, 'x70_heap_headroom_collect')
    address = symbol(manifest, 'x70_heap_headroom', load=True) | 0x40000000
    await call(entry, token)
    return decode_runtime(await read(address, RUNTIME_BYTES), token)


async def collect_runtime(lease, snapshot, phase):
    """Call the cache-qualified prepared image once; retain it on uncertain release."""
    started = datetime.now(timezone.utc).isoformat()
    await lease.check_lease()
    lease.headroom_locks_unconfirmed = True
    async def call(entry, argument):
        lease.extra_callbacks.add(entry)
        try:
            await lease.query(entry, argument, void=True)
        finally:
            lease.extra_callbacks.discard(entry)
    pools = await runtime_pools(lease.rebuilt, lease.read, call)
    lease.headroom_locks_unconfirmed = False
    finished = datetime.now(timezone.utc).isoformat()
    for pool in pools.values():
        pool.update(started_utc=started, finished_utc=finished, phase=phase,
                    runtime_already_allocated=True)
    snapshot['pools'].update(pools)
