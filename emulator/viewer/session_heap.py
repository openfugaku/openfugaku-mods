"""Check mod-owned allocations across Focalized UI sessions."""
from collections import Counter
from copy import deepcopy
from struct import Struct

UNPRESENTED_QUIET_FRAMES = 5
OSD_SLOT = Struct('<II')  # FM_OSDCaptureSlot: frame pointer and capacity on ARM32.
OSD_SLOT_COUNT = 3
RESIDENT_ENTRY = Struct('<III')  # struct resident_entry: key, age and nodes on ARM32.
RESIDENT_ENTRY_COUNT = 3  # RESIDENT_ENTRIES


class SessionHeap:
    def __init__(self, camera):
        self.camera = camera
        self.live = {}
        self.owners = {}
        self.candidate = None
        self.baseline = None
        self.awaiting_close = False
        self.close_frames = 0
        self.footer_frame_seen = False
        self.keep_warm = None
        self.warm_mounted = None
        self.checks = []
        self.reopened_unsettled = 0
        # A closed warm app can lay out changed content without presenting
        # it; such a layout settles after this many quiet stock frames.
        self.unpresented = None
        # The app's mounted state as last reported; a session that opens
        # with the app unloaded has the unloaded state as its baseline.
        self.mounted = False
        # The first session mounts the app's own caches (graphics buffers,
        # toolkit, glyphs); they stay resident for the app's lifetime even
        # when the close unloads it. Such a session's opening state has no
        # reference yet, so its close establishes the unloaded one.
        self.mount_generation = 0
        self.baseline_mount_generation = None
        # The UI closes either unloaded or kept warm (FUJIMOD style); each
        # state has its own resident set. A close compares with a baseline
        # in the same state: its own opening one, or the first such close.
        self.baseline_warm = None
        self.overlay_shown = False
        self.baseline_overlay = False
        # Focal's shooting layer can keep the display after a close. Stock
        # then composes no frame of its own, so its frame-complete observers
        # (the footer's included) do not run: Focal's presented frames are
        # the frames after close.
        self.shooting_layer = False
        self.references = {}
        # Blocks a close added that may be work the menu started for a mod
        # (a read the chosen setting begins): a leak only if still held when
        # the next session opens or the walkthrough ends.
        self.pending = {}
        self.pending_message = None
        # Focal's resident toolkit and Clay storage come from spare memory,
        # or the stock heap when spare memory is full. The same buffer may
        # move pools when another pass releases spare memory, so compare it
        # by its rounded request rather than the pool that served it.
        self.focal_reserve = None
        inventory = getattr(camera, 'inventory', None)
        if inventory is not None:
            for row in inventory.manifest['symbols']:
                if row['name'] == 'FM_FocalHost__reserve':
                    self.focal_reserve = (int(row['address'], 0), int(row['size']))
                    break

    def snapshot(self):
        return dict(live=dict(self.live), owners=dict(self.owners),
                    candidate=deepcopy(self.candidate),
                    baseline=None if self.baseline is None else dict(self.baseline),
                    awaiting_close=self.awaiting_close, close_frames=self.close_frames,
                    footer_frame_seen=self.footer_frame_seen, keep_warm=self.keep_warm, warm_mounted=self.warm_mounted,
                    reopened_unsettled=self.reopened_unsettled, unpresented=self.unpresented,
                    mounted=self.mounted, mount_generation=self.mount_generation,
                    baseline_mount_generation=self.baseline_mount_generation,
                    baseline_warm=self.baseline_warm, overlay_shown=self.overlay_shown,
                    baseline_overlay=self.baseline_overlay, shooting_layer=self.shooting_layer,
                    references={state: dict(value) for state, value in self.references.items()},
                    pending=dict(self.pending), pending_message=self.pending_message)

    def restore(self, snapshot):
        self.live = dict(snapshot['live'])
        self.owners = dict(snapshot['owners'])
        self.candidate = deepcopy(snapshot['candidate'])
        self.baseline = None if snapshot['baseline'] is None else dict(snapshot['baseline'])
        self.awaiting_close = snapshot['awaiting_close']
        self.close_frames = snapshot['close_frames']
        self.footer_frame_seen = snapshot['footer_frame_seen']
        self.keep_warm = snapshot['keep_warm']
        self.warm_mounted = snapshot['warm_mounted']
        self.reopened_unsettled = snapshot['reopened_unsettled']
        self.unpresented = snapshot['unpresented']
        self.mounted = snapshot['mounted']
        self.mount_generation = snapshot['mount_generation']
        self.baseline_mount_generation = snapshot['baseline_mount_generation']
        self.baseline_warm = snapshot['baseline_warm']
        self.overlay_shown = snapshot['overlay_shown']
        self.baseline_overlay = snapshot['baseline_overlay']
        self.shooting_layer = snapshot['shooting_layer']
        self.references = {state: dict(value) for state, value in snapshot['references'].items()}
        self.pending = dict(snapshot['pending'])
        self.pending_message = snapshot['pending_message']

    def _menu_allocations(self):
        """Exclude only buffers still owned by the shooting display, an active effect or a chosen setting."""
        if not self.live:
            return {}
        symbols = getattr(self.camera, 'symbols', {})
        owned = set()
        capture_client = symbols.get('FM_osdCaptureClient')
        capture_slots = symbols.get('FM_osdCaptureSlots')
        if capture_client and capture_slots and self.camera.word(capture_client):
            slots = OSD_SLOT.iter_unpack(self.camera.board.read_memory(
                capture_slots, OSD_SLOT.size * OSD_SLOT_COUNT, 0))
            frames = {pointer for pointer, capacity in slots if pointer and capacity}
            if len(frames) == OSD_SLOT_COUNT:
                owned.update(('heap', pointer) for pointer in frames)
        tables = symbols.get('halation_tables')
        ready = symbols.get('halation_ready')
        if tables and ready and self.camera.word(ready):
            owned.add(('spare', self.camera.word(tables) & 0x3fffffff))
        # Film grain builds its LARGE store when LARGE is chosen and holds it
        # while LARGE stays chosen (lib/grain store.c).
        store = symbols.get('grain_store_buffer')
        if store and self.camera.word(store):
            owned.add(('spare', self.camera.word(store) & 0x3fffffff))
        # Film tables keep the chosen film's computed tables between stills,
        # built where the film changes (lib/film-tables still/resident.c).
        entries = symbols.get('resident_entries')
        if entries:
            stored = RESIDENT_ENTRY.iter_unpack(self.camera.board.read_memory(
                entries, RESIDENT_ENTRY.size * RESIDENT_ENTRY_COUNT, 0))
            owned.update(('spare', nodes & 0x3fffffff) for _, _, nodes in stored if nodes)
        return {key: value for key, value in self.live.items() if key not in owned}

    def _entry_state(self):
        return self._menu_allocations(), self.mounted, self.mount_generation, self.overlay_shown

    def observe(self, event):
        operation = event['operation']
        args = event['args']
        if event['kind'] == 'enter':
            if operation == 'candidate' and self.baseline is None:
                self.candidate = self._entry_state()
            elif operation == 'transition' and args[0] == 1 and self.awaiting_close:
                # Reopening before cleanup finished is ordinary use: keep the
                # first session's baseline and check at the next settled close.
                self.awaiting_close = False
                self.reopened_unsettled += 1
            elif operation == 'transition' and args[0] == 1 and self.baseline is None:
                self.finish_pending()
                # The app may mount after entry begins but before the session
                # opens. Classify the allocation snapshot as it was taken.
                entry = self.candidate if self.candidate is not None else self._entry_state()
                (self.baseline, self.baseline_warm,
                 self.baseline_mount_generation, self.baseline_overlay) = entry
                self.candidate = None
            elif operation in ('free', 'release', 'graphics_free', 'direct_free') and args[0]:
                pool = 'spare' if operation == 'release' else 'graphics' if operation == 'graphics_free' else 'heap'
                key = (pool, args[0] & 0x3fffffff if pool == 'spare' else args[0])
                self.live.pop(key, None)
                self.owners.pop(key, None)
                if self.pending.pop(key, None) is not None and not self.pending:
                    self.pending_message = None
            return
        if operation == 'candidate' and self.baseline is None:
            self.candidate = None
        elif operation == 'transition' and args[0] == 0 and self.baseline is not None:
            self.awaiting_close = True
            self.close_frames = 0
            self.footer_frame_seen = False
            self.keep_warm = None
            self.warm_mounted = None
            self.unpresented = None
        elif operation == 'overlay_shown':
            self.overlay_shown = bool(event['result'])
        elif operation == 'shooting_layer':
            self.shooting_layer = bool(event['result'])
        elif operation == 'warm_policy':
            self.keep_warm = bool(event['result'])
        elif operation == 'warm_mounted':
            mounted = bool(event['result'])
            if mounted and not self.mounted:
                self.mount_generation += 1
            self.warm_mounted = self.mounted = mounted
        elif operation == 'stock_frame' and self.awaiting_close:
            self.close_frames += 1
            self._check_if_settled()
        elif operation == 'footer_frame' and self.awaiting_close:
            # The footer releases its cache in a frame after the closed UI
            # stops wanting it, retrying while the compositor still shows it.
            if self._footer_released():
                self._check_if_settled()
        elif operation == 'warm_frame' and self.awaiting_close:
            if self.shooting_layer:
                self.close_frames += 1
                self._footer_released()
            self._check_if_settled()
        elif operation in ('allocate', 'allocate_zeroed', 'reserve', 'reserve_cached', 'graphics_allocate',
                           'direct_allocate', 'direct_zeroed', 'direct_reallocate'):
            address = event['result']
            if not address:
                return
            pool = 'spare' if operation.startswith('reserve') else 'graphics' if operation == 'graphics_allocate' else 'heap'
            if operation == 'direct_reallocate' and args[0]:
                self.live.pop(('heap', args[0]), None)
                self.owners.pop(('heap', args[0]), None)
            if pool == 'spare':
                address &= 0x3fffffff
            size = (args[0] * args[1] if operation in ('allocate_zeroed', 'direct_zeroed')
                    else args[1] if operation == 'direct_reallocate' else args[0])
            if operation == 'reserve_cached':
                size = (size + 31) & ~31
            site = event['pc'] if operation.startswith(('graphics_', 'direct_')) else event['return_pc'] - 4
            key = (pool, address)
            self.live[key] = (size, site)
            if owner := event.get('owner'):
                self.owners[key] = owner
            else:
                self.owners.pop(key, None)

    def _footer_released(self):
        footer = getattr(self.camera, 'symbols', {}).get('note_shown_cache')
        if footer is None or footer not in self.owners.values():
            self.footer_frame_seen = True
        return self.footer_frame_seen

    def finish_pending(self):
        """Fail for blocks a close added that are still held."""
        if self.pending:
            message, self.pending, self.pending_message = self.pending_message, {}, None
            raise AssertionError(message)

    def finish_unsettled(self):
        """Report retained allocation sites when close cannot settle."""
        if self.awaiting_close:
            if self.camera.guide is not None:
                self.camera.guide.report['session_heap_unsettled'] = dict(
                    stock_frames=self.close_frames, footer_frame_seen=self.footer_frame_seen,
                    keep_warm=self.keep_warm, warm_mounted=self.warm_mounted)
            self._check()

    def finish_closed(self):
        """Compare a close whose session has already returned to stock unmounted.

        The unmount releases the session's allocations synchronously. A static
        shooting display need not emit another stock frame for the close to be
        complete, so waiting for one would never settle.
        """
        if self.awaiting_close and not self.warm_mounted:
            self._check()

    def _check_if_settled(self):
        if not self.close_frames or self.keep_warm is None:
            return
        # A menu command can open an independently owned overlay as it closes
        # the menu. Compare the same strict baseline after that overlay leaves,
        # rather than counting its live records and asset work as menu leaks.
        if self.overlay_shown and not self.baseline_overlay:
            return
        if 'note_frame_complete' in getattr(self.camera, 'symbols', {}) and not self.footer_frame_seen:
            return
        if self._warm_settled():
            self._check()

    def _warm_settled(self):
        if not self.keep_warm:
            return True
        symbols = self.camera.symbols
        status = symbols['FM_FocalHostStatus']
        laid_out, requested, presented = (self.camera.word(status + offset) for offset in (0, 4, 8))
        if not (self.warm_mounted and requested and laid_out == requested):
            return False
        if presented == laid_out:
            return True
        if self.unpresented is None or self.unpresented[0] != laid_out:
            self.unpresented = (laid_out, self.close_frames)
        return self.close_frames - self.unpresented[1] >= UNPRESENTED_QUIET_FRAMES

    def _check(self):
        # The shooting layer keeps or mounts the app as the warm policy does;
        # its mount can be reported before or after the close settles.
        warm = bool(self.keep_warm and self.warm_mounted or self.shooting_layer and self.mounted)
        after = self._menu_allocations()
        reference = self.references.get(warm)
        # A stock dialog can unmount the warm app and the close can mount
        # a new one. The opening snapshot belongs to the retired instance.
        same_mount = not warm or self.baseline_mount_generation == self.mount_generation
        before = self.baseline if self.baseline_warm == warm and same_mount else reference
        self.references.setdefault(warm, dict(after))
        if (before is not None and before is self.baseline and not warm
                and self.baseline_mount_generation == 0 and self._mount_observed()
                and reference is None):
            before = None
        if before is None:
            self.checks.append(dict(after_count=len(after), after_bytes=sum(x[0] for x in after.values()),
                                    warm=warm, compared=False))
            if self.camera.guide is not None:
                self.camera.guide.report['session_heap_checks'] = self.checks
            self.baseline = None
            self.candidate = None
            self.awaiting_close = False
            self.reopened_unsettled = 0
            return
        # Live view draws the build identity whenever the closed UI returns
        # to it, and a turned dial draws its indicator there, so those caches'
        # storage belongs to the state after close.
        symbols = getattr(self.camera, 'symbols', {})
        live = {symbols[name] for name in ('note_kept_cache', 'indicator_cache') if name in symbols}
        if live:
            after = {key: value for key, value in after.items()
                     if key in before or self.owners.get(key) not in live}
        def groups(allocations):
            counts = Counter()
            for (pool, _), (size, site) in allocations.items():
                if self._focal_storage(site):
                    counts[('focal-runtime', (size + 31) & ~31, 0)] += 1
                else:
                    counts[(pool, size, site)] += 1
            return counts
        def sites(counts):
            return [dict(pool=pool, site='resident' if pool == 'focal-runtime' else hex(site),
                         count=count, bytes=size * count)
                    for (pool, size, site), count in sorted(counts.items())]
        prior, current = groups(before), groups(after)
        added, removed = current - prior, prior - current
        summary = dict(before_count=len(before), before_bytes=sum(x[0] for x in before.values()),
                       after_count=len(after), after_bytes=sum(x[0] for x in after.values()),
                       before_sites=sites(prior), after_sites=sites(current),
                       freed_sites=sites(removed), reopened_unsettled=self.reopened_unsettled,
                       warm=warm, compared=True)
        self.checks.append(summary)
        if self.camera.guide is not None:
            self.camera.guide.report['session_heap_checks'] = self.checks
        self.baseline = None
        self.candidate = None
        self.awaiting_close = False
        self.reopened_unsettled = 0
        if added:
            def describe(counts, include_owners=False):
                rows = []
                for (pool, size, site), count in sorted(counts.items()):
                    owners = sorted({self.owners[key] for key, value in after.items()
                                     if include_owners and key[0] == pool and value == (size, site)
                                     and key in self.owners})
                    suffix = ''.join(f' cache {owner:#x}' for owner in owners)
                    rows.append(f'{count} x {size} bytes at {site:#x} ({pool})' + suffix)
                return ', '.join(rows) or 'none'
            remaining = Counter(added)
            for key, (size, site) in after.items():
                group = ('focal-runtime', (size + 31) & ~31, 0) if self._focal_storage(site) else (key[0], size, site)
                if key not in before and remaining[group] > 0:
                    remaining[group] -= 1
                    self.pending[key] = (size, site)
            summary['pending'] = sites(added)
            self.pending_message = (f'Focalized UI session changed mod allocation baseline: '
                                    f'{summary}; leaking sites: {describe(added, True)}')

    def _mount_observed(self):
        """Whether this build reports the app's mounted state."""
        return getattr(self.camera, 'symbols', {}).get('Focalized_sessionMounted') is not None

    def _focal_storage(self, site):
        """Whether `site` calls FM_FocalHost__reserve, whose two buffers stay resident."""
        if self.focal_reserve is None:
            return False
        start, size = self.focal_reserve
        return start <= site < start + size
