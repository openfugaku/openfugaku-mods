"""Menu font: the first X70 ISO caption the target repeats with its record. Help footer: the value-list border call."""
import importlib.util
from pathlib import Path

import pytest

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

_SPEC = importlib.util.spec_from_file_location('menu_text_generate', Path(__file__).parents[1] / 'generate.py')
generate = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(generate)


class _Captions:
    def __init__(self, found):
        self.found, self.asked = found, []

    def match(self, resource, *, record=False):
        self.asked.append((resource, record))
        if resource not in self.found:
            raise ValueError(f'Caption {resource:#x} has no target copy with its catalog record')
        return self.found[resource], dict(reference=resource, copies=[self.found[resource]])


def test_card_row_iso_wins():
    captions = _Captions({0x522: 0x4e1, 0x26f: 0x231})
    assert generate.menu_font(captions)[0] == 0x4e1
    assert captions.asked == [(0x522, True)]


def test_body_without_card_rows_uses_the_shooting_menu_row_iso():
    # X20 1.03 carries no 340-advance ISO caption; its SHOOTING MENU ISO row is 0x560.
    captions = _Captions({0x26f: 0x560})
    assert generate.menu_font(captions)[0] == 0x560
    assert captions.asked == [(0x522, True), (0x26f, True)]


def test_no_menu_font_refuses_as_missing_input():
    with pytest.raises(StockInputError, match='No stock menu font caption'):
        generate.menu_font(_Captions({}))


# The BACK EXIT footer is the border call the selection panel reaches for the
# event its one constant-event caller passes. Synthetic panels keep the shape:
# a compare tree on the event, one border call per case.
FOOTER_CAPTION = (0x42, 0x41, 0x43, 0x4b)


def _panel(cases, callers, *, shared_border=False):
    from tools.bringup.locators.synthetic_arm32 import Program
    program = Program()
    program.function('border')
    program.bx_lr()
    program.function('panel')
    program.push('r4', 'fp', 'lr')
    program.mov('r4', 'r0')
    for event, _ in cases:
        program.cmp('r4', event)
        program.b(f'case_{event:x}', 'eq')
    program.b('done')
    for event, text in cases:
        program.label(f'case_{event:x}')
        if text is None:
            program.mov('r0', 'r1')
        else:
            program.movw('r0', text)
        program.bl('border')
        program.b('done')
    program.label('done')
    if shared_border:
        program.movw('r0', 0x5e)
        program.bl('border')
    program.pop('r4', 'fp', 'pc')
    for number, event in enumerate(callers):
        program.function(f'caller{number}')
        program.push('r4', 'lr')
        if event is not None:
            program.mov('r0', event)
        program.mov('r2', 1)
        program.bl('panel')
        program.pop('r4', 'pc')
    return program


def _footer(program):
    labels = program.labels
    return generate.footer_call(program.image(), labels['panel'], labels['border'])


def test_footer_is_the_border_call_for_the_constant_callers_event():
    # X20 1.03 numbers the value-list event 0x26; its 0x107 border shares the footer caption.
    program = _panel(((0x25, 0x107), (0x26, 0x760), (0x43, 0x5e)), (0x26, None))
    proof = _footer(program)
    assert (proof['text'], proof['event'], proof['caller']) == (0x760, 0x26, program.labels['caller0'])


def test_two_constant_event_callers_refuse():
    with pytest.raises(ValueError, match='2 constant-event calls among 2 callers'):
        _footer(_panel(((0x25, 0x107), (0x26, 0x760)), (0x26, 0x25)))


def test_no_constant_event_caller_refuses():
    with pytest.raises(ValueError, match='0 constant-event calls'):
        _footer(_panel(((0x25, 0x107), (0x26, 0x760)), (None, None)))


def test_an_event_reaching_two_border_calls_refuses():
    with pytest.raises(ValueError, match='reaches 2 border calls for event 0x26'):
        _footer(_panel(((0x25, 0x107), (0x26, 0x760)), (0x26,), shared_border=True))


def test_a_border_call_without_a_constant_text_refuses():
    with pytest.raises(ValueError, match='no constant text ID'):
        _footer(_panel(((0x25, 0x107), (0x26, None)), (0x26,)))


class _Families:
    NAMES = dict(overlay_draw_selection_panel='panel', overlay_draw_resource_border='border')

    def __init__(self, programs):
        self.programs = programs

    def find(self, name, firmware):
        return [dict(family=name)]

    def members(self, family, firmware):
        address = self.programs[firmware].labels[self.NAMES[family]]
        return [dict(key=dict(unit='main', address=address))]


def _help_footer(monkeypatch, reference_text, target_caption):
    from types import SimpleNamespace
    from decomp.mods.lib.resources import stock_text
    programs = {'x70-110': _panel(((0x28, 0x2ab), (0x29, reference_text)), (0x29, None)),
                'x20-103': _panel(((0x25, 0x107), (0x26, 0x760)), (0x26, None))}
    reference, target = programs['x70-110'].image('x70-110'), programs['x20-103'].image('x20-103')
    reference.families = _Families(programs)
    captions = SimpleNamespace(raw={0x107: FOOTER_CAPTION, 0x760: target_caption}, base=0, table=0,
                               ref_raw={0x2ab: FOOTER_CAPTION, generate.HELP_FOOTER: FOOTER_CAPTION},
                               ref_base=0, ref_table=0)
    monkeypatch.setattr(stock_text, '_text', lambda raw, base, table, value: raw.get(value))
    return generate.help_footer(target, reference, captions)


def test_help_footer_reads_the_target_branch(monkeypatch):
    footer, proof = _help_footer(monkeypatch, generate.HELP_FOOTER, FOOTER_CAPTION)
    assert footer == 0x760
    assert (proof['sites']['reference']['event'], proof['sites']['target']['event']) == (0x29, 0x26)


def test_help_footer_refuses_a_reference_that_is_not_the_x70_footer(monkeypatch):
    with pytest.raises(ValueError, match='Reference selection panel footer is 0x2ab, not 0x814'):
        _help_footer(monkeypatch, 0x2ab, FOOTER_CAPTION)


def test_help_footer_refuses_a_target_caption_that_differs(monkeypatch):
    with pytest.raises(ValueError, match='footer 0x760 caption differs'):
        _help_footer(monkeypatch, generate.HELP_FOOTER, (0x42,))
