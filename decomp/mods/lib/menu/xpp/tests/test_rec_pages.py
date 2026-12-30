"""A page of the mods below a list of the shooting or movie menu carries a screen number of that menu, on every body
that sets XPP_REC_PAGE_INDEX: SAVE DATA SETTING's number there froze an X-S10 (2026-12-26). And stock's code treats
that number as a plain list."""
import json
from pathlib import Path
import re
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
MODS = XPP.parents[2]
ROOT = XPP.parents[4]
SWITCHES = ('BKT', 'SHOOTING', 'CONNECTION', 'MOVIE_POSITION', 'LAYOUT')


def defines(body):
    values = dict(json.loads((MODS / f'targets/{body}.json').read_text()).get('defines', {}))
    header = MODS / f'targets/{body}.h'
    if header.exists():
        values.update(re.findall(r'^#define (XPP_\w+) (\S+)', header.read_text(), re.MULTILINE))
    return values


def bodies():
    names = {path.stem for path in (MODS / 'targets').glob('*.json')}
    return sorted(name for name in names if 'XPP_REC_PAGE_INDEX' in defines(name))


@pytest.mark.parametrize('body', bodies())
def test_pages_below_a_shooting_menu_list_are_shooting_menu_pages(body):
    facts = defines(body)
    text = ''.join(f'#define XPP_MENU_{name} 1\n' for name in SWITCHES if f'XPP_MENU_{name}' in facts)
    text += f'#define XPP_REC_PAGE_INDEX {facts["XPP_REC_PAGE_INDEX"]}\n'
    includes = (HostHeader('body.h', text), HostHeader('xpp_menu_header.h', ''), XPP / 'include')
    flags = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-include', 'body.h')
    objects = (HostObject(XPP / 'tests/host/rec_list_check.c', flags, includes, optional_warnings=False),)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(f'xpp-rec-list-{body}', objects))
    subprocess.run([executable], check=True, timeout=10)


# Bodies whose number is known to have a picture of its own. No harm of it is known. Remove the body with a new number:
# the test then passes and says so.
KNOWN = {'gfx100s-213': "0x80 is MOUNT ADAPTOR SETTING there too, and stock draws picture 0x152 for this number alone",
         'xt4-212': "0x77 is MOUNT ADAPTOR SETTING there, and stock draws picture 0x14b for this number"}


@pytest.mark.parametrize('body', [
    pytest.param(body, marks=[pytest.mark.xfail(reason=KNOWN[body], strict=True)] if body in KNOWN else [])
    for body in bodies()])
def test_the_number_is_a_plain_list_of_the_shooting_menu(body):
    """Stock's own tables and code decide it, not a constant of ours. MOUNT ADAPTOR SETTING's number is one of the
    shooting menu, but on the X-S10 it has a picture and code of its own (lib/menu/xpp README)."""
    from decomp.tools.menu_page_screens import stock_tables
    stock = stock_tables(body)
    image = next(address for address, name in stock.names.items() if name == 'RECMENU_IMAGE_TBL')
    number = int(defines(body)['XPP_REC_PAGE_INDEX'].rstrip('u'), 0)
    assert stock.code.painter, "stock's screen painter was not recognised: the number is not checked"
    assert stock.refuses(number, image) is None


@pytest.mark.parametrize('body', [name for name in bodies() if 'XPP_REC_PAGE_INDEX_SHOOTING' in defines(name)])
def test_the_number_below_shooting_setting_is_one_of_its_pages(body):
    from decomp.tools.menu_page_screens import stock_tables
    stock = stock_tables(body)
    shooting = next(address for address, name in stock.names.items() if name == 'RECMENU_REC_TBL')
    number = int(defines(body)['XPP_REC_PAGE_INDEX_SHOOTING'].rstrip('u'), 0)
    assert shooting in stock.owners[number], {stock.name(tab) for tab in stock.owners[number]}


def test_the_check_covers_the_xs10_and_the_gfx100s():
    assert {'xs10-311', 'gfx100s-213', 'xt4-212'} <= set(bodies())
