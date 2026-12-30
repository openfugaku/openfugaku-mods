"""The X-Processor 4 display libraries read each body's frame size, pixmap policy and
unbind call site as target facts (XP4_GL_*), not per-body #if blocks: every fact the
sources name is defined for every body that builds them, as a 32-bit number, and the
shared sources name no body.
"""
import json
import re
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[3]
ROOT = MODS.parents[1]
LIB = MODS / 'lib'
SESSION = LIB / 'xpp-gl-session/xt3-511'
PUBLISH = LIB / 'xpp-osd-publish'
GL = LIB / 'xpp-gl'
FACT = re.compile(r'\bXP4_GL_[A-Z0-9_]*[A-Z0-9]\b')
HEADER_DEFINE = re.compile(r'^#define\s+(XP4_GL_\w+)\s+(\S+)', re.M)
BODIES = sorted(json.loads((SESSION / 'lib.json').read_text())['targets'])
PUBLISH_BODIES = sorted(json.loads((PUBLISH / 'lib.json').read_text())['xp4']['target_sources'])


def code(path):
    return re.sub(r'/\*.*?\*/', '', path.read_text(encoding='utf-8'), flags=re.S)


def session_sources():
    return [SESSION / name for name in json.loads((SESSION / 'lib.json').read_text())['sources']]


def publish_sources(body):
    xp4 = json.loads((PUBLISH / 'lib.json').read_text())['xp4']
    return [PUBLISH / name for name in xp4['sources'] + xp4['target_sources'].get(body, [])]


def used_facts(body):
    sources = session_sources() + [PUBLISH / 'xp4/xp4_internal.h']
    if body in PUBLISH_BODIES:
        sources += publish_sources(body)
    return {name for path in sources for name in FACT.findall(code(path))}


def defined_facts(body):
    target = json.loads((MODS / f'targets/{body}.json').read_text())
    if 'header' in target:
        text = (ROOT / target['header']).read_text(encoding='utf-8')
        return {name: int(value.rstrip('uU'), 0) for name, value in HEADER_DEFINE.findall(text)}
    return {name: int(str(value), 0) for name, value in target.get('defines', {}).items()
            if name.startswith('XP4_GL_')}


def test_the_display_bodies():
    assert BODIES == ['xe4-201', 'xs10-311', 'xt3-511', 'xt30-201', 'xt4-212']
    assert PUBLISH_BODIES == ['xe4-201', 'xs10-311', 'xt3-511', 'xt30-201', 'xt4-212']


@pytest.mark.parametrize('body', BODIES)
def test_each_fact_a_body_uses_is_defined_for_it(body):
    used, defined = used_facts(body), defined_facts(body)
    assert used, body
    assert sorted(used - set(defined)) == []
    assert all(0 <= value <= 0xffffffff for value in defined.values())
    assert defined['XP4_GL_FRAME_WIDTH'] % 4 == 0
    assert defined['XP4_GL_PIXMAP_WIDTH'] >= defined['XP4_GL_FRAME_WIDTH']


def test_shared_sources_name_no_body():
    """Body selection is the sources lists and the facts, never a body flag."""
    shared = session_sources() + [GL / 'xp4/gl.c', PUBLISH / 'xp4/publish.c', PUBLISH / 'xp4/xp4_internal.h']
    flags = re.compile(r'\bFOCAL_TARGET_\w+')
    assert [path.name for path in shared if flags.search(path.read_text(encoding='utf-8'))] == []
