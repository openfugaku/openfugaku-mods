"""MATTE stays available on the X-E5 although lib/playback-large-photo needs a provider on every platform.

MATTE asks for large photos in playback (matte/scaled.c), so lib/playback-large-photo is in its closure on every body.
The interface needs a platform provider, and with only the X-T4's the X-E5's bundle lost MATTE ("mod matte has no xp5
provider for lib/playback-large-photo"). The X-Processor 5 provider does nothing, as the interface allows: no X-Processor 5
body scales a still inside its own memory, so MATTE never asks there.
"""
from pathlib import Path

from decomp.tools import mod_aarch64, mod_layers

MODS = Path(__file__).resolve().parents[3]


def test_matte_has_every_provider_on_the_xe5():
    tree = mod_aarch64._layer_tree(MODS)
    bindings = mod_layers.target_bindings(tree, tree.components['matte'], 'xe5-112')
    assert 'lib/playback-large-photo' not in bindings['missing']
    assert bindings['providers']['lib/playback-large-photo'] == ['lib/playback-large-photo/xp5']


def test_no_xp5_body_scales_a_still_in_its_own_memory():
    facts = (MODS / 'lib/picture-shape/xp5/include/target/fm_picture_canvas_facts.h').read_text()
    assert '#define FM_PICTURE_CANVAS_SCALES 0' in facts
