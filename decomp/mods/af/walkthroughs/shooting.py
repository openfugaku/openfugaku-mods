"""Normal AF-S operation with actual preboot AF settings and saved photos.

AF declares no Menu/Q/Fn UI, so these behavioral guides have no option or
screen enrollment. They do not claim optical focus accuracy or an estimated
recovery unless native execution actually takes that branch. The default
scene does not guarantee a failed first phase reading; targeted recovery
needs a separately declared, physically consistent AF scene fixture.
"""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.stock_settings import value


PATH = 'FUJIMOD/AF.JSN'
DISABLED = b'{"experimental":{"pd_estimate_recovery":0,"stock_policy":0}}\n'
INVALID = b'{"experimental":{"pd_estimate_recovery":0,"unknown_key":1}}\n'


def config(camera):
    """Compiler-owned schema names/offsets and actual effective guest values."""
    symbol = next(s for s in camera.inventory.manifest['symbols'] if s['name'] == 'af_schema')
    raw = camera.board.read_memory(camera.symbols['af_schema'], symbol['size'], 0)
    result = {}
    for pointer, low, high, initial, offset, rule in struct.iter_unpack('<IiiiIi', raw):
        name = bytes(camera.board.read_memory(pointer, 64, 0)).split(b'\0', 1)[0].decode()
        value = int.from_bytes(camera.board.read_memory(camera.symbols['af_effective']+offset, 4, 0), 'little', signed=True)
        result[name] = dict(value=value, initial=initial)
    assert result, 'No compiled AF configuration schema'
    return result


def _load(camera, *, invalid=False):
    # ARM32 x70_settings_file has eight pointer/int words before io; loads
    # and errors are words5/7 of x70_settings_io (x70_settings.h).
    base = camera.symbols['af_settings']+32
    camera.wait_until(lambda: camera.word(base+5*4) > 0, 'AF settings load')
    if invalid:
        assert camera.word(base+7*4) > 0, 'Invalid AF file was not rejected'
        applied = int.from_bytes(camera.board.read_memory(base+10*4, 4, 0), 'little', signed=True)
        assert applied < 0, 'Rejected AF file was applied'
    return config(camera)


# s54_s1_hybrid_state: upper/lower focus limits at +0xd0/+0xd2, drive target
# +0xd8 (decomp/mods/lib/focus/exr2/af-inputs/include/x70_af_stock.h), published
# by stock per press. The symbol sits elsewhere on each body (X70 0x162dacc,
# X100T 0x1635170), so this is an offset from its located address.
HYBRID_LIMITS = 0xd0


def _bounds(camera):
    """Every mod-written S1 target passed the shared stock-limit bound."""
    raw = bytes(camera.board.read_memory(camera.symbols['af_target_bound'], 20, 0))
    checks, clamped, rejected, last_input, last_clamped = struct.unpack('<3I2i', raw)
    upper, lower = struct.unpack('<hh', bytes(camera.board.read_memory(
        camera.symbols['s54_s1_hybrid_state'] + HYBRID_LIMITS, 4, 0)))
    return dict(checks=checks, clamped=clamped, rejected=rejected, last_input=last_input,
                last_clamped=last_clamped, upper=upper, lower=lower)


def _shoot(camera, guide, *, disabled=False):
    with guide.step('Set the focus switch to AF-S'):
        camera.set_focus_mode('afs')
        # ui_input_settings.focus_mode is +0x54 on X70 but +0x50 on this body;
        # read it through the body's generated field layout, not a stock offset.
        assert value(camera, 'focus_mode') in range(1,5)
    press = camera.word('af_remeasure')
    decisions = camera.word(camera.symbols['af_pd_estimate']+4)
    estimates = camera.word(camera.symbols['af_pd_estimate']+8)
    bounds = _bounds(camera)
    with guide.step('Half-press the shutter'):
        camera.half_press_shutter()
    with guide.step('Press the shutter to take a photo'):
        photo = camera.take_photo()
        assert photo['path'] and photo['bytes'] > 0
        assert len(photo['dimensions']) == 2 and all(value > 0 for value in photo['dimensions'])
    assert camera.word('af_remeasure') > press, 'Native AF-S did not execute the S1 policy hook'
    assert camera.word(camera.symbols['af_remeasure']+4) == (0 if disabled else 1)
    if disabled:
        assert camera.word(camera.symbols['af_pd_estimate']+4) == decisions
        assert camera.word(camera.symbols['af_pd_estimate']+8) == estimates
    else:
        assert camera.word(camera.symbols['af_pd_estimate']+4) > decisions, 'Native phase decision did not reach recovery policy'
    after = _bounds(camera)
    issued = camera.word(camera.symbols['af_pd_estimate']+8) - estimates
    # An estimate is issued only through the bound; with no estimate the
    # bound is not consulted at all (stock owns the press).
    assert after['checks'] - bounds['checks'] >= issued
    if issued:
        assert after['lower'] <= after['upper'], 'Stock published no focus interval'
        target = int.from_bytes(camera.board.read_memory(camera.symbols['af_pd_estimate']+20, 4, 0), 'little', signed=True)
        # Command frame differs from the limit frame by the stock cfg offset (<= 21 pulses).
        assert after['lower'] - 32 <= target <= after['upper'] + 32, (target, after)
    with guide.step('Press PLAY to view the photo'):
        playback = camera.enter_playback(photo)
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == tuple(photo['dimensions'])
    with guide.step('Press DISP/BACK to show photo information'):
        information = camera.show_photo_information()
        assert information['info_display'] is True
        assert information['path'] == photo['path']
        assert tuple(information['dimensions']) == tuple(photo['dimensions'])
    with guide.step('Half-press the shutter to return to shooting'):
        camera.half_press_shutter()
        camera.return_to_shooting()
        assert camera.session.state['ui']['mode'] == 3
    camera.guide.report['af_behavior'] = dict(
        configuration={key: value['value'] for key, value in config(camera).items()},
        photo=photo, s1_policy_presses=camera.word('af_remeasure')-press,
        estimate_decisions=camera.word(camera.symbols['af_pd_estimate']+4)-decisions,
        estimates=camera.word(camera.symbols['af_pd_estimate']+8)-estimates,
        target_bound={key: after[key] - bounds[key] if key in ('checks', 'clamped', 'rejected') else after[key]
                      for key in after},
        limits='An observed estimate count of zero does not demonstrate recovery after a failed phase reading; optical focus accuracy is not measured.')


@walkthrough('Use the default AF-S recovery configuration')
def defaults(camera, guide):
    values = _load(camera)
    assert all(field['value'] == field['initial'] for field in values.values())
    assert values['pd_estimate_recovery']['value'] == values['stock_policy']['value'] == 1
    _shoot(camera, guide)


@card_files({PATH: DISABLED})
@walkthrough('Disable the adopted AF changes before boot')
def disabled(camera, guide):
    assert camera.card_file(PATH) == DISABLED
    values = _load(camera)
    assert values['pd_estimate_recovery']['value'] == values['stock_policy']['value'] == 0
    assert all(field['value'] == field['initial'] for key, field in values.items()
               if key not in ('pd_estimate_recovery', 'stock_policy'))
    _shoot(camera, guide, disabled=True)


@card_files({PATH: INVALID})
@walkthrough('Retain the AF defaults when a settings file is invalid')
def invalid_file(camera, guide):
    assert camera.card_file(PATH) == INVALID
    values = _load(camera, invalid=True)
    assert all(field['value'] == field['initial'] for field in values.values())
    _shoot(camera, guide)


SPEED = (b'{"experimental":{"pd_far_correction":1,"pd_far_gain":600,"pd_far_threshold":250,'
         b'"scan_limit":1,"scan_near_limit_pulses":206}}\n')


@card_files({PATH: SPEED})
@walkthrough('Enable the AF speed options before boot')
def speed_options(camera, guide):
    assert camera.card_file(PATH) == SPEED
    values = _load(camera)
    expected = dict(pd_far_correction=1, pd_far_gain=600, pd_far_threshold=250,
                    scan_limit=1, scan_near_limit_pulses=206)
    assert {key: values[key]['value'] for key in expected} == expected
    assert all(field['value'] == field['initial'] for key, field in values.items() if key not in expected)
    # af_pd_far.decisions counts every S1 decision the correction hook saw.
    decisions = camera.word(camera.symbols['af_pd_far'])
    _shoot(camera, guide)
    assert camera.word(camera.symbols['af_pd_far']) > decisions, 'pd_far_correction hook did not run'
