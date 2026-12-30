"""The two Snap Focus enrollments in the existing ring assignment list."""
from importlib import import_module
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.menu_labels import open_value
from .controls import RING_SETTING, _ring, _ring_key, _wait

_snap = import_module('decomp.mods.snap-focus.walkthroughs.distance')
_bindings = import_module('decomp.mods.snap-focus.walkthroughs.bindings')


def _action(name):
    @walkthrough('Control ring: ' + ('SNAP FOCUS' if name == 'snap_focus' else 'MF SNAP FOCUS'))
    def ring(camera, guide):
        camera.set_focus_mode('mf')
        _snap._select(camera, guide, 3 if name == 'snap_focus' else 2)
        camera.return_to_shooting()
        open_value(camera, RING_SETTING)
        key = _ring_key(camera, name)
        setting = camera.inventory.native_settings[camera.symbols['bindings_ring_native']]
        with guide.step('Choose ' + ('SNAP FOCUS' if name == 'snap_focus' else 'MF SNAP FOCUS')):
            camera.until('down', lambda menu: menu['selected_item']['value'] == key, len(setting['keys']))
        camera.press('menu')
        def verify(camera, guide):
            _snap._show_indicators(camera, guide)
            if name == 'snap_focus':
                count = _snap._counter(camera, 0x28) + _snap._counter(camera, 0x2c)
                with guide.step('Turn the ring to focus at 1.5m'):
                    _ring(camera, guide, lambda: _snap._counter(camera, 0x28) +
                          _snap._counter(camera, 0x2c) == count + 1)
                    _snap._badge(camera, 3, fired=True)
                _wait(camera, lambda: _bindings.reached(camera, -57), 'Ring trigger did not reach 1.5m')
            else:
                before = camera.word('snap_target')
                with guide.step('Turn the ring to choose the next distance'):
                    _ring(camera, guide, lambda: camera.word('snap_target') != before)
                target = _snap._signed(camera, camera.symbols['snap_target'])
                index = next(i for i, (_, pulses, _) in enumerate(_snap.DISTANCES) if i and pulses == target)
                _snap._verify(camera, guide, index, target)
        camera.verify_option('bindings_ring_native', setting['keys'].index(key), verify)
    ring.walkthrough_factory = True
    return ring


trigger = _action('snap_focus')
distance = _action('snap_focus_distance')
