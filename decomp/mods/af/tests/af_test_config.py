"""Pinned A1+A2 verdict defaults and explicit stock-equivalence settings."""
import struct

from elftools.elf.elffile import ELFFile

PROVIDERS = 'lib-focus/exr2/af-'


def is_af(owner):
    """Whether a build's component is af or a part of lib/focus/exr2 that steers autofocus."""
    return owner == 'af' or owner.startswith(PROVIDERS)


def event_counters(directory):
    """Address ranges of the per-subscription call counters an event delivery increments."""
    with (directory / 'mods.elf').open('rb') as stream:
        return [(s['st_value'], s['st_value'] + s['st_size'])
                for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                if s.name.startswith('fm_on_counters_FM_FocusAf')]

# Full ABI order/default contract: only A1, stock_policy and fb1c changed.
VERDICT_DEFAULTS = {
    'multi_frame_pdaf': 0,
    'contrast_processing': 0,
    'contrast_search': 0,
    'stock_policy': 1,
    'failure_fallback': 0,
    'anchor_recovery': 0,
    'diagnostic_sweep': 0,
    'pd_frames': 3,
    'contrast_window': 3,
    'peak_fit_samples': 3,
    'drop_percent': 10,
    'drop_samples': 2,
    'policy_e02d': -1,
    'policy_e040': -1,
    'policy_e041': -1,
    'fallback_target': 0,
    'anchor_steps': 2,
    'anchor_near_pulses': 71,
    'sweep_step_pulses': 20,
    'sweep_frames': 3,
    'anchor_center_pulses': -9,
    'anchor_min_move_pulses': 24,
    'anchor_restrict_scan': 1,
    'anchor_scan_lo_pulses': -130,
    'anchor_scan_hi_pulses': 215,
    'contrast_plane': 0,
    'contrast_flicker_percent': 10,
    'contrast_noise_percent': 200,
    'contrast_prior_lines': 3,
    'contrast_prior_min_shift': 64,
    'contrast_prior_max_shift': 4000,
    'contrast_prior_spread': 256,
    'contrast_prior_radius': 100,
    'contrast_min_rise_percent': 100,
    'pd_pair_policy': 0,
    'policy_fb1c': 0,
    'pd_estimate_recovery': 1,
    'contrast_dark_mix': 0,
    'pd_target_protection': 0,
    'policy_e160': -1,
    'policy_e161': -1,
    'policy_e162': -1,
    'policy_e163': -1,
    'policy_e164': -1,
    'policy_e165': -1,
    'policy_e03a': -1,
    'policy_e043': -1,
    'remeasure_dark_margin': 200,
    'xe2_focus': 0,
    'pd_far_correction': 0,
    'pd_far_gain': 600,
    'pd_far_threshold': 250,
    'scan_limit': 0,
    'scan_near_limit_pulses': 206,
}

ALL_OFF = {
    name: 0 for name in (
        'multi_frame_pdaf', 'contrast_processing', 'contrast_search',
        'stock_policy', 'failure_fallback', 'anchor_recovery',
        'diagnostic_sweep', 'pd_pair_policy', 'pd_estimate_recovery',
        'contrast_dark_mix', 'pd_target_protection',
        'xe2_focus', 'pd_far_correction', 'scan_limit',
    )
}
ALL_OFF.update({name: -1 for name in VERDICT_DEFAULTS if name.startswith('policy_')})


def schema(harness, manifest):
    """Read named fields from built C, rather than assuming append offsets."""
    symbol = next(s for s in manifest['symbols'] if s['name'] == 'af_schema')
    raw = harness.read(int(symbol['address'], 16), symbol['size'])
    fields = {}
    for key, low, high, initial, offset, rule in struct.iter_unpack('<IiiiIi', raw):
        name = harness.read(key, 64).split(b'\0', 1)[0].decode('ascii')
        fields[name] = dict(offset=offset, initial=initial, low=low, high=high, rule=rule)
    return fields


def set_fields(harness, manifest, target, values):
    """Explicit test inputs; candidate callers still execute ARM af_setup."""
    symbol = next(s for s in manifest['symbols'] if s['name'] == target)
    base = int(symbol['address'], 16) & ~0x40000000
    fields = schema(harness, manifest)
    for name, value in values.items():
        harness.replace_payload(base + fields[name]['offset'], struct.pack('<i', value),
                                reason='Explicit AF test configuration: ' + name)
