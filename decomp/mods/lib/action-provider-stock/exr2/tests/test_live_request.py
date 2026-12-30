"""Only one function asks stock for a change the way its open menu does.

Stock answers that request (ui_request_execution_1e_with_value with origin
0xf000) by drawing the screen its menu cursor is in, which may be a menu that
closed long ago. FM_StockAction_liveRequest clears such a cursor first; a sender
beside it would leave Focal's close waiting for the shooting display (-215).
INTERVAL TIMER SHOOTING's START passes the cursor's menu on too.
"""
import re
from pathlib import Path

MODS = Path(__file__).resolve().parents[4]
SENDER = 'lib/action-provider-stock/exr2/live_request.c'
# The Fn button's cycle passes the button's role as the origin, for which stock
# does not read the cursor.
FN_CYCLE = ('focalized-ui/direct_actions_x70_110.c', '(int)role')
REQUEST = re.compile(r'\bui_request_execution_1e_with_value\s*\(([^;{]*)\)\s*;')


def requests(text):
    """The origin argument of each call; prototypes have typed parameters."""
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    origins = (call.split(',')[-1].strip() for call in REQUEST.findall(text))
    return [origin for origin in origins if not re.match(r'(unsigned |int |uint32_t )', origin)]


def senders():
    found = []
    for root in ('lib', 'focalized-ui'):
        for path in sorted((MODS / root).rglob('*.c')):
            name = path.relative_to(MODS).as_posix()
            if '/tests/' in name:
                continue
            found += [(name, origin) for origin in requests(path.read_text(errors='replace'))]
    return found


def test_a_call_is_told_from_a_prototype():
    assert requests('ui_request_execution_1e_with_value(a, b,\n  0xf000);') == ['0xf000']
    assert requests('void ui_request_execution_1e_with_value(int a, int b, int origin);') == []


def test_one_sender_makes_requests_from_a_menu():
    found = senders()
    assert [name for name, _ in found].count(SENDER) == 1
    assert sorted(found) == sorted([(SENDER, 'FM_STOCK_ACTION_LIVE_APPLY_ORIGIN'), FN_CYCLE])


RECORD_SELECTOR = re.compile(r'\bui_record_request_2_1f_\w+\(\)')


def test_interval_start_clears_a_closed_menus_cursor():
    """The record selectors read the cursor's menu: Q's close, which runs with Q's cursor active, and START."""
    text = (MODS / 'focalized-ui/direct_actions_x70_110.c').read_text()
    functions = {match[1]: match[2] for match in
                 re.finditer(r'^int (\w+)\([^)]*\)\n\{(.*?)^\}', text, flags=re.S | re.M)}
    assert {name for name, body in functions.items() if RECORD_SELECTOR.search(body)} == {
        'Focalized_directQClose', 'Focalized_directIntervalStart'}
    start = functions['Focalized_directIntervalStart']
    clear = start.index('FM_StockAction_forgetClosedMenu();')
    assert clear < start.index('menu_cursor_set_node(') < RECORD_SELECTOR.search(start).start()
