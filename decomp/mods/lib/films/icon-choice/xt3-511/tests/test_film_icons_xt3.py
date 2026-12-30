"""X-T3 FILM ICONS pack switch (film_icons.c), compiled for the host with fake icon tables: a selection
stores the data pointer of the 63 film icon records and nothing else, STOCK restores every record, a
pack that lacks an entry keeps the record, and the SETTINGS.JSN section maps its enum to the packs."""
import subprocess
from pathlib import Path

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[4]
INCLUDES = ['lib/films/icon-choice/xt3-511/tests/include', 'include', 'lib/films/xt3-icons/include', 'lib/films/xt3-packs/include', 'lib/settings/include', 'lib/json/include', 'lib/xpp-icons/include', 'lib/xpp-settings/include',
            'lib/settings', 'lib/settings/generated', 'lib/event/include']


def test_pack_switch_stores_only_the_data_words():
    includes = tuple(MODS / name for name in INCLUDES)
    flags = ('-std=gnu99', '-Wall', '-Werror', '-Wno-unused-function')
    objects = (
        HostObject(HERE / 'harness.c', flags, includes, optional_warnings=False),
        HostObject(HERE / 'fake_tables.c', flags, includes, optional_warnings=False),
        HostObject(MODS / 'lib/json/json.c', (*flags, '-Wno-misleading-indentation'),
                   includes, optional_warnings=False),
    )
    program = HostBuilder(MODS.parents[1]).build_check(HostLink('xt3-film-icons', objects))
    result = subprocess.run([str(program)], capture_output=True, text=True)
    assert result.stdout.strip().endswith('OK'), result.stdout
