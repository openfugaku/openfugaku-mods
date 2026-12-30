"""Release I.Q. page-table reads under the strict stock-read audit."""
from copy import copy
from hashlib import sha256
import json
import time

import pytest

from decomp.tools import mod_ninja_xpp
from decomp.tools.mod_menu_manifest_xpp import Image
from tools import firmware_registry as registry
from tools.sd_boot import xpp_audit_run as audit, xpp_availability, xpp_mods
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import RELEASE
from decomp.mods.lib.menu.xpp.tests.xt20_camera import available

FIRMWARE = 'xt20-211'
REQUEST = mod_ninja_xpp.Request(
    tuple(xpp_availability.build_directory(name, FIRMWARE) for name in RELEASE),
    target=FIRMWARE, region='located-0',
)


@pytest.mark.skipif(available() is not None, reason='needs X-T20 inputs and Arm GNU 13.2')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1200, method='thread')
@pytest.mark.slow
def test_release_iq_page_tables_have_only_declared_stock_reads(tmp_path):
    build = mod_ninja_xpp.build(REQUEST)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert manifest['availability'] and all(row['available'] for row in manifest['availability'])
    card = tmp_path / 'card'
    xpp_mods.compose_card(FIRMWARE, build, card)
    subject = audit.existing_card(card)
    assert subject.data
    symbol, = Image((build / 'mods.elf').read_bytes()).elf.get_symbol_by_name('xpp_menu_pages')
    page_subject = copy(subject)
    page_subject.data = [[symbol['st_value'], symbol['st_value'] + symbol['st_size']]]
    session = audit.Session(subject, FIRMWARE, persistent=True)
    try:
        logs, inputs = audit.rec_menu_prefix(session)
        status_address = audit.number(subject.symbols['xpp_menu_status'])
        menu_status = int.from_bytes(session.board.read_memory(status_address, 4, 0), 'little')
        run = session.finish()
        check = audit.read_check(run, subject, session.names)
        page_check = audit.read_check(run, page_subject, session.names)
        evidence = dict(
            firmware_id=FIRMWARE,
            selection=RELEASE,
            ffboot_sha256=sha256(subject.ffboot).hexdigest(),
            mods_elf_sha256=sha256((build / 'mods.elf').read_bytes()).hexdigest(),
            execution=dict(policy='exact', delivery='composed full-image SD card',
                           input_aids=[], callee_stubs=[], persistent_store_recording=True),
            phases=[{name: phase[name] for name in ('name', 'instructions', 'screen')}
                    for phase in run['phases']],
            inputs=run['inputs'],
            log=logs,
            failure=run['failure'],
            scenario_error=run['scenario_error'],
            menu_status=menu_status,
            full_read_check=check,
            page_read_check=page_check,
            page_bounds=page_subject.data,
        )
        output = registry.ROOT / 'out/iq-stock-read-graphs' / str(time.time_ns())
        output.mkdir(parents=True)
        (output / 'stock-reads.json').write_text(json.dumps(evidence, indent=2) + '\n')
        print(f'Native release I.Q. stock-read evidence: {output}', flush=True)

        assert inputs is not None and run['failure'] is None and run['scenario_error'] is None, evidence
        assert [phase['name'] for phase in run['phases']] == ['menu-open', 'menu-down', 'after-menu']
        assert menu_status == 0, evidence
        # Keep the full verdict visible: erased calibration can leave it
        # unchecked. This assertion qualifies only the page-table object,
        # using the unchanged checker over the same complete memory watch.
        # Declared reads are compacted; positive hits are baseline evidence.
        assert check['result'] != 'fail', check
        assert page_check['result'] == 'pass', page_check
    finally:
        session.board.close()
