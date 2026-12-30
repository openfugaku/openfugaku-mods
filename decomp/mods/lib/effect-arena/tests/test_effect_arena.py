"""lib/effect-arena on the Rust CPU: reserved whole at a still run's first
take, returned when the run finishes, and never returned during a still run
or under a quarantine; slices, refusal of a slice another owner's abandoned
core-1 job may still write, and release once core 1 has returned from that
job (lib/core1-job's quarantine)."""
from pathlib import Path
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

COLOR, CLARITY, GRAIN, HALATION, NEGATIVE = 1, 2, 3, 4, 5
PLANE = ((306 * 204 + 15) & ~15) * 2           # X70_EFFECT_HALO_PLANE_BYTES
ACCUMULATORS = ((2 * 306 + 7) & ~7) * 4         # X70_EFFECT_HALO_ACCUMULATOR_BYTES
COLUMNS = 306 * 4                               # X70_EFFECT_HALO_COLUMNS_BYTES
HALO_CORE1 = 2 * PLANE + ACCUMULATORS           # X70_EFFECT_HALO_CORE1_BYTES
HALO_CORE1_OFFSET = (ACCUMULATORS + 2 * PLANE + COLUMNS + 31) & ~31
HALO_SPREAD = PLANE + ((COLUMNS + 31) & ~31)    # X70_EFFECT_HALO_SPREAD_BYTES
HALO_BYTES = HALO_CORE1_OFFSET + HALO_CORE1 + HALO_SPREAD
CHROME_OFFSET, CHROME_BYTES = 0, 2 * 9888
NEGATIVE_OFFSET, NEGATIVE_BYTES = CHROME_OFFSET + CHROME_BYTES, 2 * 9888
GRAIN_OFFSET, GRAIN_BYTES = NEGATIVE_OFFSET + NEGATIVE_BYTES, 2 * 8 * 9888
CLARITY_OFFSET, CLARITY_BYTES = HALO_CORE1_OFFSET, 108192
GRAIN_END = GRAIN_OFFSET + GRAIN_BYTES
CHROME_END = CHROME_OFFSET + CHROME_BYTES
NEGATIVE_END = NEGATIVE_OFFSET + NEGATIVE_BYTES
ARENA = HALO_BYTES                              # X70_EFFECT_ARENA_BYTES: HALATION's slice is the largest


class EffectArenaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/fixture')
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build)
        s, h = self.symbols, self.f.h
        self.s = s
        self.cache, self.logs = [], []
        # Line and bulk ranges (a bulk range walks only at 128 KiB or more, lib/caches) are recorded alike.
        if 'FM_Caches_transfer' in s:
            h.stub(s['FM_Caches_transfer'],
                   lambda c: self.cache.append(({0: 'clean', 1: 'invalidate', 2: 'clean_invalidate'}[c.arg(2)],
                                                c.arg(0), c.arg(1))) or 1,
                   label='Cache maintenance: recorded')
        h.stub(s['FM_Log_text'], lambda c: self.logs.append(c.arg(1)) or 0, label='Event log text: recorded')
        self.reserves, self.returns = [], []
        self.reserve_result = 0x08000020
        self.f.effect_arena_reserve = lambda c: self.reserves.append(c.arg(0)) or self.reserve_result
        self.f.effect_arena_unreserve = lambda c: self.returns.append(c.arg(0)) or 0
        self.call('finish', 0)                     # return the harness binding's arena
        self.reserves.clear(); self.returns.clear()
        self.assertEqual(self.call('take', GRAIN, GRAIN_OFFSET, GRAIN_BYTES), 0x08000020 + GRAIN_OFFSET)
        self.arena = self.get('x70_effect_arena')
        self.reserves.clear(); self.returns.clear(); self.cache.clear()
        self.counts = self.get('x70_effect_arena_acquired'), self.get('x70_effect_arena_returned')

    def test_the_first_take_reserves_the_whole_arena_once(self):
        self.call('finish', 0)
        self.reserves.clear()
        self.assertEqual(self.get('x70_effect_arena'), 0)
        self.assertEqual(self.call('take', COLOR, CHROME_OFFSET, CHROME_BYTES), self.arena + CHROME_OFFSET)
        self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), self.arena)
        self.assertEqual(self.reserves, [ARENA], 'one reservation per still run, of the whole arena')

    def test_returned_when_the_still_run_finishes(self):
        self.call('finish', 0)
        self.assertEqual(self.returns, [self.arena])
        self.assertEqual(self.get('x70_effect_arena'), 0)
        self.assertEqual((self.get('x70_effect_arena_acquired'), self.get('x70_effect_arena_returned')),
                         (self.counts[0], self.counts[1] + 1))
        self.call('finish', 0)
        self.assertEqual(self.returns, [self.arena], 'nothing held: nothing returned')
        # X-E2S kit 154c (2026-12-10): stock's continuous drive takes the block freed after a burst
        # frame, so CL frames 2-11 found no arena (HALATION status 7). Burst frames keep it.
        self.returns.clear()
        for _ in range(3):
            self.call('run_finished', 1)
            self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), self.arena)
        self.assertEqual((self.reserves, self.returns), ([ARENA], []), 'one reservation for the whole burst')
        self.call('run_finished', 0)
        self.assertEqual(self.returns, [self.arena], "a single shot's end returns it")

    def test_never_returned_during_a_still_run(self):
        self.call('finish', 1)
        self.assertEqual((self.returns, self.get('x70_effect_arena')), ([], self.arena))
        self.call('finish', 0)
        self.assertEqual(self.returns, [self.arena])

    def test_never_returned_while_a_stalled_job_may_write_it(self):
        self.call('quarantine', HALATION, HALO_CORE1_OFFSET, HALO_CORE1, 0)
        self.call('finish', 0)
        self.assertEqual(self.returns, [])
        self.assertEqual(self.call('take', GRAIN, GRAIN_OFFSET, GRAIN_BYTES), self.arena + GRAIN_OFFSET)
        self.assertEqual(self.reserves, [], 'the next still run keeps the held arena')
        self.call('returned', 0)
        self.call('finish', 0)
        self.assertEqual(self.returns, [self.arena])

    def test_a_failed_reservation_refuses_the_takes_and_logs_once(self):
        self.call('finish', 0)
        self.reserve_result = 0
        self.assertEqual(self.call('take', GRAIN, GRAIN_OFFSET, GRAIN_BYTES), 0)
        self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), 0)
        self.assertEqual(self.get('x70_effect_arena'), 0)
        self.assertEqual(self.get('x70_effect_arena_failed'), 2)
        self.assertEqual(self.logs, [ARENA])
        self.reserve_result = 0x08000020
        self.assertEqual(self.call('take', GRAIN, GRAIN_OFFSET, GRAIN_BYTES), self.arena + GRAIN_OFFSET,
                         'the next still run reserves again')

    def call(self, name, *args):
        return self.f.call(self.s['fixture_' + name], args)

    def get(self, name):
        return self.f.get(self.s[name])

    def test_a_take_is_the_slice_cleaned_and_invalidated(self):
        self.assertEqual(self.call('take', GRAIN, GRAIN_OFFSET, GRAIN_BYTES), self.arena + GRAIN_OFFSET)
        self.assertEqual(self.cache, [('clean_invalidate', self.arena + GRAIN_OFFSET, GRAIN_BYTES)])

    def test_a_slice_outside_the_arena_is_refused(self):
        self.assertEqual(self.call('take', GRAIN, 0xffffff00, 0x200), 0)

    def test_an_abandoned_job_refuses_overlapping_slices_until_core1_returns(self):
        """HALATION's core 1 may still write its outputs (HALO_CORE1_OFFSET..):
        CLARITY's slice shares them and is refused; GRAIN EFFECT's does not;
        HALATION keeps its own. After core 1 returns, CLARITY gets it."""
        self.call('quarantine', HALATION, HALO_CORE1_OFFSET, HALO_CORE1, 0)
        self.assertEqual(self.get('x70_effect_arena_quarantines'), 1)
        self.assertEqual(self.call('take', CLARITY, CLARITY_OFFSET, CLARITY_BYTES), 0)
        self.assertEqual((self.get('x70_effect_arena_refusals'), self.get('x70_effect_arena_refused_owner'),
                          self.get('x70_effect_arena_refused_by')), (1, CLARITY, HALATION))
        self.assertEqual(self.call('take', GRAIN, GRAIN_OFFSET, GRAIN_BYTES), self.arena + GRAIN_OFFSET)
        self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), self.arena, 'the owner keeps its slice')
        self.assertEqual(self.call('take', CLARITY, CLARITY_OFFSET, CLARITY_BYTES), 0, 'still outstanding')
        self.call('returned', 0)
        self.assertEqual(self.call('take', CLARITY, CLARITY_OFFSET, CLARITY_BYTES), self.arena + CLARITY_OFFSET)
        self.assertEqual(self.get('x70_effect_arena_releases'), 1)
        self.assertEqual(self.call('stalled', 0), 0, "the owner's core-1 state is released too")
        self.assertEqual(self.get('x70_effect_arena_refusals'), 2)

    def test_owners_release_independently(self):
        self.call('quarantine', HALATION, HALO_CORE1_OFFSET, HALO_CORE1, 0)
        self.call('quarantine', GRAIN, GRAIN_OFFSET, GRAIN_BYTES, 1)
        self.assertEqual(self.call('take', CLARITY, CLARITY_OFFSET, CLARITY_BYTES), 0)
        self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), 0, "GRAIN's bands lie in HALATION's slice")
        self.call('returned', 0)
        self.assertEqual(self.call('take', CLARITY, CLARITY_OFFSET, CLARITY_BYTES), self.arena + CLARITY_OFFSET)
        self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), 0, 'GRAIN still outstanding')
        self.call('returned', 1)
        self.assertEqual(self.call('take', HALATION, 0, HALO_BYTES), self.arena)
        self.assertEqual(self.get('x70_effect_arena_releases'), 2)

    def test_a_quarantine_without_a_core1_state_is_never_released(self):
        self.call('quarantine', HALATION, HALO_CORE1_OFFSET, HALO_CORE1, 2)
        for _ in range(2):
            self.assertEqual(self.call('take', CLARITY, CLARITY_OFFSET, CLARITY_BYTES), 0)
        self.assertEqual(self.get('x70_effect_arena_releases'), 0)

    def test_a_repeated_quarantine_is_recorded_once(self):
        for _ in range(3):
            self.call('quarantine', HALATION, HALO_CORE1_OFFSET, HALO_CORE1, 0)
        self.assertEqual(self.get('x70_effect_arena_quarantines'), 1)

    def test_returned_by_still_run_ends_and_mode_changes_only(self):
        with (self.build/'mods.elf').open('rb') as stream:
            symbols = {sym.name: sym['st_value'] for sym in
                       ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        def within(name, array):
            return symbols['__start_' + array] <= symbols[name] < symbols['__stop_' + array]
        for event, handler in (('FM_StillRunFinished', 'still_run_finished'),
                               ('FM_CameraStateChanged', 'fm_on_work_FM_CameraStateChanged_return_work')):
            self.assertTrue(within('fm_on_%s_%s' % (event, handler), 'fm_ev_' + event), event)
        self.assertTrue(within('return_work', 'fm_work'))
        manifest = modtest.load_manifest(self.build)
        self.assertFalse([subscriber for subscriber in manifest['subscribers']
                          if subscriber['mod'] == 'lib-effect-arena'
                          and subscriber['event'] == 'FM_SettingsChanged'],
                         'settings never hold the arena')


if __name__ == '__main__':
    unittest.main()
