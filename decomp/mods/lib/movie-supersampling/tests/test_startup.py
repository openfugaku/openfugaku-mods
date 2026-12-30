"""What movie-supersampling calls while the X-T4 starts must be in the main image.

Stock calls movie_state_set_size during startup, before it has loaded the unit that holds setp_effective_get. A camera
with Full HD stored hung at power-on when the hook called that function: the branch went into empty memory. The menu
asks FM_MovieSupersampling_isAvailable for the row at that time, too."""
import json
from pathlib import Path
import re
from tools import firmware_registry, stock_facts

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
SOURCE = (HERE.parent / 'xp4/supersampling.c').read_text()
FIRST_LOADED_LATER = 0x1e0f000      # the main image ends below this
AT_STARTUP = ('FM_MovieSupersamplingXp4_setSize', 'FM_MovieSupersamplingXp4_setRate', 'FM_MovieSupersampling_set',
              'FM_MovieSupersampling_isAvailable')
KEYWORDS = {'if', 'for', 'while', 'return', 'sizeof', 'switch'}


def _bodies():
    code = re.sub(r'/\*.*?\*/', '', SOURCE, flags=re.S)
    found = {}
    for match in re.finditer(r'^[\w(][^;{}\n]*?\b(\w+)\([^;{}]*\)\n\{\n(.*?)^\}', code, re.S | re.M):
        found[match[1]] = match[2]
    return found


def _reached(names):
    bodies, seen, waiting = _bodies(), set(), list(names)
    while waiting:
        name = waiting.pop()
        if name in seen:
            continue
        seen.add(name)
        waiting += [called for called in re.findall(r'\b(\w+)\(', bodies.get(name, '')) if called not in KEYWORDS]
    return seen - set(bodies)


def _addresses():
    facts = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
    return {name: row['address'] for name, row in facts.items()}


def test_the_functions_are_found():
    assert set(AT_STARTUP) <= set(_bodies())


def test_startup_calls_the_main_image_only():
    addresses, called = _addresses(), _reached(AT_STARTUP)
    assert {'uicom_map_setting_code', 'ui_setting_get_current_profile_value_forward'} == called
    for name in called:
        assert addresses[name] < FIRST_LOADED_LATER, name


def test_the_function_that_hung_a_camera_is_one_that_this_test_refuses():
    assert _addresses()['setp_effective_get'] >= FIRST_LOADED_LATER
