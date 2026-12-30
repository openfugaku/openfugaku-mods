"""Generate the selected body's stock caption IDs used as native text metrics."""
from hashlib import sha256
import json
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, ROOT, run_generator

# Stock captions measured for row metrics, by X70 1.10 text ID. The menu font
# is the first ISO caption whose catalog record (advance and variants) the
# target repeats: the custom-setting card row ISO (0x522), else, on a body
# without card rows (X20), the SHOOTING MENU row ISO (0x26f). The list font is
# DATE/TIME.
MENU_FONTS = (0x522, 0x26f)
LIST_FONT = 0x87c
# BACK EXIT key-hint footer, X70 1.10 text 0x814: the border call the stock
# selection panel reaches for the value-list event. Bodies number that event
# differently (X70 0x29, X20 0x26, X30 0x24); it is the constant event the
# panel's one constant-event caller passes (X70 overlay_draw_value_list_panel).
# The footer's caption bytes repeat in other border calls (X70 0x2ab, 0x121),
# so the footer is the one border call reachable with that event, and its
# caption must equal the reference footer's.
HELP_FOOTER = 0x814
HELP_FUNCTIONS = ('overlay_draw_selection_panel', 'overlay_draw_resource_border')


def _paired(reference, firmware_id, name):
    """The target body's corpus pair of one named X70 function: (unit, entry)."""
    rows = reference.families.find(name, firmware=reference.entry['id'])
    if len(rows) != 1:
        raise ValueError(f'{name}: {len(rows)} reference functions')
    members = reference.families.members(rows[0]['family'], firmware=firmware_id)
    if len(members) != 1:
        raise ValueError(f'{name}: {len(members)} paired {firmware_id} functions')
    return members[0]['key']['unit'], members[0]['key']['address']


def footer_event(view, panel):
    """(event, caller, site) of the one direct panel call whose r0 is a constant on every path."""
    from tools.bringup.locators.known_arguments import reached_calls
    callers = sorted({view.function_at(site)[0] for site in view.direct_call_sites(panel)})
    found = [(call.registers['r0'], caller, site)
             for caller in callers
             for site, call in sorted(reached_calls(view, caller, {}, {panel}).items())
             if isinstance(call.registers.get('r0'), int)]
    if len(found) != 1:
        raise ValueError(f'Selection panel {panel:#x} has {len(found)} constant-event calls '
                         f'among {len(callers)} callers')
    return found[0]


def footer_call(view, panel, border):
    """Proof of the one border call the panel reaches with its constant caller's event."""
    from tools.bringup.locators.known_arguments import reached_calls
    event, caller, site = footer_event(view, panel)
    reached = reached_calls(view, panel, {'r0': event}, {border})
    if len(reached) != 1:
        raise ValueError(f'Selection panel {panel:#x} reaches {len(reached)} border calls for event {event:#x}')
    call = next(iter(reached.values()))
    text = call.registers.get('r0')
    if not isinstance(text, int):
        raise ValueError(f'Selection panel border call {call.site:#x} has no constant text ID')
    return dict(text=text, event=event, caller=caller, caller_site=site, panel=panel, border=border,
                border_site=call.site, decision=call.decision)


def help_footer(target, reference, captions):
    """Target footer ID: the border call the paired panel reaches for its value-list event."""
    from decomp.mods.lib.resources import stock_text
    sites = {}
    for firmware, view in (('reference', reference), ('target', target)):
        (unit, panel), (border_unit, border) = (_paired(reference, view.entry['id'], name) for name in HELP_FUNCTIONS)
        if unit != border_unit:
            raise ValueError(f'{firmware} selection panel and border call are in different units')
        sites[firmware] = dict(unit=unit, **footer_call(view.in_unit(unit), panel, border))
    if sites['reference']['text'] != HELP_FOOTER:
        raise ValueError(f'Reference selection panel footer is {sites["reference"]["text"]:#x}, '
                         f'not {HELP_FOOTER:#x}')
    footer = sites['target']['text']
    if (stock_text._text(captions.raw, captions.base, captions.table, footer)
            != stock_text._text(captions.ref_raw, captions.ref_base, captions.ref_table, HELP_FOOTER)):
        raise ValueError(f'Selection panel footer {footer:#x} caption differs from the reference')
    return footer, dict(text=HELP_FOOTER, sites=sites)


def menu_font(captions):
    """(target ID, proof) of the first MENU_FONTS caption the target repeats with its record."""
    refused = []
    for resource in MENU_FONTS:
        try:
            return captions.match(resource, record=True)
        except ValueError as error:
            refused.append(str(error))
    raise StockInputError('No stock menu font caption: ' + '; '.join(refused))


def generate(out, firmware_id):
    from tools.bringup.locators.corpus import Corpus
    from decomp.mods.lib.resources import stock_text
    stock = StockInputs(firmware_id)
    target = Corpus(firmware_id)
    reference = (target if firmware_id == stock_text.REFERENCE
                 else Corpus(stock_text.REFERENCE, families=target.families))
    captions = stock_text.Captions(target, reference)
    menu_font_id, menu_font_proof = menu_font(captions)
    list_font, list_proof = captions.match(LIST_FONT)
    try:
        help_footer_id, help_footer_proof = help_footer(target, reference, captions)
    except ValueError as error:
        raise StockInputError(f'{firmware_id}: BACK EXIT help footer unavailable: {error}') from error
    out.mkdir(parents=True, exist_ok=True)
    (out / 'menu_text_target.h').write_text(
        '/* Generated from the selected body\'s language table. */\n'
        '#ifndef FUJIMOD_MENU_TEXT_TARGET_H\n#define FUJIMOD_MENU_TEXT_TARGET_H\n'
        f'#define MENU_TEXT_STOCK_MENU_FONT {menu_font_id:#x}u\n'
        f'#define MENU_TEXT_STOCK_LIST_FONT {list_font:#x}u\n'
        f'#define MENU_TEXT_STOCK_HELP_FOOTER {help_footer_id:#x}u\n'
        '#endif\n')
    (out / 'menu_text_target.json').write_text(json.dumps(dict(
        firmware=firmware_id, menu_font=menu_font_proof, list_font=list_proof, help_footer=help_footer_proof,
        **captions.proof()), indent=2) + '\n')
    from tools.bringup.locators import corpus, firmware_image, inline_switch, known_arguments, menu_captions
    for module in (stock_text, corpus, firmware_image, inline_switch, known_arguments, menu_captions):
        source = Path(module.__file__).resolve()
        stock.inputs[str(source.relative_to(ROOT))] = sha256(source.read_bytes()).hexdigest()
    return stock.inputs


if __name__ == '__main__':
    run_generator(generate)
