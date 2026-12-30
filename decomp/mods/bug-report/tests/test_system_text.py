"""The X-Processor 4 report names the build it comes from, and says what it does not have (system_text.c)."""
import json
from pathlib import Path
import re
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
JSON = MOD.parent / 'lib/json'
FLAGS = ('-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation')
COMMIT = '0123456789abcdef0123456789abcdef01234567'


@pytest.fixture(scope='module')
def written():
    includes = (MOD, JSON / 'include')
    program = HostBuilder(ROOT, cc='cc').build_check(HostLink('bug-report-system-text', tuple(
        HostObject(source, FLAGS, includes, optional_warnings=False)
        for source in (MOD / 'tests/system_text_check.c', MOD / 'system_text.c', JSON / 'json.c'))))
    return lambda *arguments: subprocess.run([str(program), *arguments], check=True, capture_output=True,
                                             text=True).stdout


def test_the_identity_is_the_builds(written):
    for name in ('manifest', 'state'):
        document = json.loads(written(name))
        assert {key: document[key] for key in ('firmware', 'camera', 'firmware_version', 'mod_version', 'build',
                                               'commit', 'dirty')} == dict(
            firmware='xs10-311', camera='X-S10', firmware_version='3.11', mod_version='1.2.3',
            build='1.2.3-0123456', commit=COMMIT, dirty=True)


def test_a_build_without_a_commit_says_so(written):
    assert json.loads(written('manifest', 'none'))['commit'] == 'not recorded in this build'


def test_the_shared_code_names_no_body():
    for name in ('ui.c', 'system_text.c'):
        source = (MOD / name).read_text()
        strings = re.findall(r'"(?:[^"\\\n]|\\.)*"', source.split('\n#else\n\n#include "fm_event.h"')[0])
        assert not [text for text in strings if re.search(r'x-?[tsepg]\w*[0-9]|x-?h[0-9]|lBlanc|f6073482', text, re.I)]


def test_the_manifest_lists_what_is_there_and_what_is_not(written):
    manifest = json.loads(written('manifest'))
    assert manifest['format_version'] == 1 and manifest['report_number'] == 7 and manifest['picture'] == 'complete'
    assert manifest['files'] == [dict(path='screen.bmp', bytes=691266, status=0),
                                 dict(path='state.json', bytes=12, status=0)]
    assert manifest['unavailable'] == [dict(path='tasks-threadx.txt', reason='not available on this camera')]


def test_the_state_leaves_unknown_values_null(written):
    unknown = json.loads(written('state'))
    assert [unknown[key] for key in ('uptime_ms', 'screen_age_ms', 'ui_requests', 'stock_heap_room')] == [None] * 4
    assert unknown['menu'] == dict(open=0, table=None, row=None, mod_status=0)
    known = json.loads(written('state', 'recorded', 'all'))
    assert (known['uptime_ms'], known['screen_age_ms'], known['stock_heap_room']) == (4000000000, 16, 1973996)
    assert known['ui_requests'] == ['0x00000000', '0x80000001']
    assert known['menu'] == dict(open=1, table='0x01500770', row=2, mod_status=0)


def test_every_task_is_in_the_table(written):
    title, headings, *rows, total = written('tasks').splitlines()
    assert title == 'THREADX SMP TASKS, X-S10 3.11' and headings.split()[:4] == ['NAME', 'STATE', 'PRI', 'CORE']
    assert len(rows) == 145 and total == '145 of 145 tasks'
    fields = [row.split() for row in rows]
    assert [row[0] for row in fields[:4]] == ['task0', '?', 'ask2', 'task3']
    assert fields[3][1:] == ['suspended', '3', '0', '0x01a00003', '0x01b00003', '0x01c00003']
    assert {row[0]: row[3] for row in fields if row[3] != '-'} == {'task3': '0', 'task5': '1', 'task144': '2'}
    assert fields[14][1] == '14'    # a state ThreadX does not name


def test_a_table_that_does_not_fit_says_how_many_are_missing(written):
    text = written('small')
    listed, total = re.fullmatch(r'(\d+) of (\d+) tasks', text.splitlines()[-1]).groups()
    assert len(text) < 1024 and int(listed) == len(text.splitlines()) - 3 and total == '145'


def test_the_picture_is_the_frame(written):
    same, scaled = written('picture').splitlines()
    assert same == 'f800 07e0 001f ffff'
    assert scaled == '0 2 12 14'    # every second pixel of rows six words apart
