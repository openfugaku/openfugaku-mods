"""Prepared stock still-film oracle shared by every photo in a context."""
from __future__ import annotations

import functools
import struct

from tools.bringup.film_observation_inputs import layout as calibration_layout
from tools.bringup.still_film_inputs import layout as native_layout
from tools.emulator.prepare.harness import FirmwareHarness
from tools.emulator.prepare.routine_profile import prepare
from tools.film_sim_recipes import film_index
from tools.walkthroughs.films.observe import recipe_words


_ORACLES = {}


@functools.lru_cache(None)
def x100vi_hs_tables(firmware_id):
    """(first gain_source, ratio, split) of lib/films' X100VI highlight/shadow rows, read from the
    X100VI original the way its generator builds film_hs_ratio and film_hs_split for the firmware."""
    from decomp.mods.lib.films import generate as films
    from tools.extract_x100vi_film_engine import recover, x100vi_source
    from tools.extract_x100vi_film_params import FILM_MAP
    image = x100vi_source()[0]
    _, _, ratio, split, _ = films.hs_tables(
        image, [FILM_MAP.get(e, 0) for e in films.X100VI_ENUMS] + [films.HS_STOCK_COLOR, films.HS_STOCK_MONO],
        films.hs_toe(firmware_id, image, recover(image)))
    return films.GAIN_X100VI_ROW, ratio, split


def _scale(out, ratio, steps):
    return min(0x1fff, max(0, (out * (4096 + (ratio - 1024) * steps) + 2048) >> 12))


def x100vi_hs_gain(neutral, ratio, split, highlight, shadow):
    """lib/films x100vi_hs (hs_scale.c film_hs_base, film_hs_scale): PROVIA's neutral controls to
    the row's own, then HIGHLIGHT and SHADOW in half steps along the row's anchors."""
    out = []
    for i, value in enumerate(neutral):
        value = _scale(value, ratio[3][i], 4)
        steps = shadow if i < split else highlight
        if steps > 4:
            value = _scale(_scale(value, ratio[1][i], 4), ratio[2][i], steps - 4)
        elif steps:
            value = _scale(value, ratio[steps > 0][i], abs(steps))
        out.append(value)
    return out


def hs_slot(word):
    """lib/films film_hs_slot: the DR slot of the pass, from its options."""
    dr = word(0x158)
    return 0 if word(0x1a0) == 2 and word(0x230) else 3 if 2 <= dr <= 4 else 2 if dr == 1 else 1


class StillOracle:
    """One prepared harness and checkpoint per firmware/profile/calibration."""

    def __init__(self, camera, calibration):
        firmware = self.firmware = camera.catalog.firmware_id
        self.profile = camera.catalog.stock_routine_profile
        self.native = native_layout(firmware)
        self.calibration = calibration_layout(firmware)
        self.cfg_pointer = camera.word(self.calibration.cfg_pointer)
        self.entries = self.native.entries
        harness = FirmwareHarness(
            profile=self.profile,
            sections=tuple(row['name'] for row in prepare(self.profile).sections),
            ram_fixture=((self.calibration.cfg_pointer, struct.pack('<I', self.cfg_pointer)),
                         (self.cfg_pointer, calibration)),
            fetch_guard=True)
        try:
            self.source = harness.alloc(self.native.snapshot_bytes)
            self.output = harness.alloc(0x100)
            harness.board.native  # Assemble the graph before the checkpoint.
            self.checkpoint = harness.board.native.checkpoint()
        except BaseException:
            harness.board.close()
            raise
        self.harness = harness
        self.last_results = []

    @classmethod
    def for_context(cls, camera, calibration):
        profile = camera.catalog.stock_routine_profile
        routine = prepare(profile)
        selected = getattr(profile, 'profile_file', None) or routine.identity.get('configuration_id')
        key = (routine.firmware_id, routine.update_sha256, routine.rom_sha256,
               selected, getattr(profile, 'overlays', ()),
               camera.word(calibration_layout(camera.catalog.firmware_id).cfg_pointer),
               calibration)
        oracle = _ORACLES.get(key)
        if oracle is None:
            oracle = _ORACLES[key] = cls(camera, calibration)
        return oracle

    def expected_words(self, expected, *, selected, options):
        """Restore the prepared state and run the stock still routine sequence."""
        self.harness.reset()
        self.harness.board.native.restore_checkpoint(self.checkpoint)
        self.harness.write(self.source, options)
        results = []
        try:
            if selected >= 14:
                def lookup(context):
                    context.write(context.arg(0), struct.pack('<4Q',
                        *(value & 0xffff for value in expected['chroma'])))
                    context.ret()
                self.harness.observe(self.calibration.chroma_lookup, lookup,
                                     label='Expected recipe chroma lookup')

            def call(address, args):
                result = self.harness.call(address, args, max_instructions=100_000)
                results.append(result)
                assert result['returned'] and result['failure'] is None, result

            call(self.entries['scan_compute_base_coefficients'], (self.output, self.source))
            values = struct.unpack('<4h', self.harness.read(self.output + 2, 8))
            groups = dict(expected)
            if selected < 14:
                call(self.entries['scan_compute_configuration_matrix'], (self.output, self.source))
                groups['matrix'] = list(struct.unpack('<9h', self.harness.read(self.output + 2, 18)))
                call(self.entries['scan_compute_paired_coefficients'], (self.source, self.output))
                groups['bounds'] = list(self.harness.read(self.output + 0x5c, 4))
                bands = struct.unpack('<10h', self.harness.read(self.output + 0x60, 20))
                groups['corrections'], groups['gains'] = list(bands[0::2]), list(bands[1::2])
                call(self.entries['scan_compute_blended_curve'],
                     (self.source, self.output, self.output + 0x20, self.output + 0x60, self.output + 0x62))
                groups['segments'] = list(self.harness.read(self.output, 9))
                groups['points'] = list(struct.unpack('<28H', self.harness.read(self.output + 0x20, 56)))
            words = recipe_words(groups, chroma=[values[i] for i in (0, 2, 1, 3)])

            if selected >= 14:
                gain_source = expected['gain_source']
                if gain_source == 0xff:
                    def unity_gain(context):
                        context.write(context.arg(1), struct.pack('<22H', *([512] * 22)))
                        context.ret()
                    self.harness.observe(self.entries['scan_compute_export_value'], unity_gain,
                                         label='Expected unity brightness-gain lookup')
                elif gain_source >= x100vi_hs_tables(self.firmware)[0]:
                    first, ratio, split = x100vi_hs_tables(self.firmware)
                    word = lambda offset: struct.unpack_from('<I', options, offset)[0]
                    slot = hs_slot(word)
                    neutral_options = bytearray(options)
                    struct.pack_into('<2I', neutral_options, 0xfc, 2, 2)
                    self.harness.write(self.source, bytes(neutral_options))
                    call(self.entries['scan_compute_export_value'], (self.source, self.output + 0x80))
                    self.harness.write(self.source, options)
                    gain = x100vi_hs_gain(struct.unpack('<22H', self.harness.read(self.output + 0x80, 44)),
                                          ratio[gain_source - first][slot], split[slot],
                                          4 - 2 * word(0xfc), 4 - 2 * word(0x100))

                    def x100vi_gain(context):
                        context.write(context.arg(1), struct.pack('<22H', *gain))
                        context.ret()
                    self.harness.observe(self.entries['scan_compute_export_value'], x100vi_gain,
                                         label='Expected X100VI highlight/shadow gain')
                elif gain_source:
                    self.harness.write(self.source + 0x108,
                                       struct.pack('<I', film_index(gain_source - 1)))
            call(self.entries['scan_serialize_configuration48'], (self.source, self.output))
            words.update({0x304 + i * 4: value for i, value in enumerate(
                struct.unpack('<11I', self.harness.read(self.output, 44)))})
            self.last_results = results
            return words
        except BaseException:
            self.close()
            raise

    def close(self):
        self.harness.board.close()
        for key, value in tuple(_ORACLES.items()):
            if value is self:
                del _ORACLES[key]
