"""X-S10 3.11: I.Q. > HIGH ISO NR in the Focal menu. The picker lists the stock -4..+4 values and the mod's LUMA NR
OFF and COLOR NR LOW (keys 10 and 11); each is applied through the keypad and read back from the mod's own state
(nr_xp4_enabled, nr_xp4_value).

The X-S10 compiles the X-E4's Focal page, and its navigation is the X-E4's (`emulator.viewer.xs10_311.focal_nav`), so
the X-E4 guide's steps and checks run here. The dial is turned to M first: the X-S10 boots at AUTO, where stock
disables HIGH ISO NR (M is the position the body's still setup uses).

The X-T3's second guide (the extras on a CUSTOM SETTING slot page) has no X-S10 counterpart: the X-S10 has no
custom-setting editor table carrying NR (the X-T3's C_SAVE_PARAM_NR_TBL)."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.noise-reduction.walkthroughs.bodies.xe4_menu')


@walkthrough('Choose HIGH ISO NR on the X-S10', role='test')
def noise_reduction_row(camera, guide):
    if camera.control_position('mode_dial') != 'M':
        camera.set_mode_dial('M')
    shared.noise_reduction_row(camera, guide)
