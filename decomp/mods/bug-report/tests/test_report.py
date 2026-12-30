"""Production archive writer against a host storage adapter, checked by tarfile."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import json
from pathlib import Path
import subprocess
import sys
import tarfile
import unittest

import jsonschema

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

ROOT = Path(__file__).resolve().parents[4]
MOD = ROOT / 'decomp/mods/bug-report'
LIB = MOD.parent / 'lib'
SANITIZERS = '-fsanitize=address,undefined'
COMPILE_FLAGS = ('-std=gnu11', '-O1', '-g', SANITIZERS)
DEAD_STRIP = '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections'
SHARED_HEADER = HostHeader('x70mod.h', '#define X70_SHARED\n#define X70_SHARED_READ\n')
FEATURE_HEADER = HostHeader('fm_features.h', '#define FM_FEATURE(label)\n')


def _build_check(name: str, sources: tuple[Path, ...], includes: tuple[Path, ...],
                 flags: tuple[str, ...]) -> Path:
    objects = tuple(HostObject(source, (*COMPILE_FLAGS, *flags), (SHARED_HEADER, FEATURE_HEADER, *includes),
                               optional_warnings=False) for source in sources)
    return HostBuilder(ROOT, cc='cc').build_check(
        HostLink(name, objects, flags=(SANITIZERS, DEAD_STRIP)))


class ReportTests(unittest.TestCase):
    def test_zero_defaults_and_inherited_arrays_keep_the_same_json(self):
        settings_output = settings_generated()
        includes = (MOD / 'generated', settings_output, LIB / 'settings/include', LIB / 'json/include')
        sources = (MOD / 'generated/state.c', MOD / 'tests/state_codec.c', LIB / 'settings/json.c', LIB / 'json/json.c')
        exe = _build_check('bug-report-state-codec', sources, includes, ('-ffunction-sections',))
        rows=[json.loads(line) for line in subprocess.check_output([str(exe)],text=True).splitlines()]
        self.assertEqual(rows,[{},dict(ui_mode=3,settings=[dict(filename='MENU.TXT',status=-28)],
                                      active_callbacks=[dict(owner='menu'),{}]),
                                  dict(ui_mode=4,settings=[dict(status=0)])])

    def test_archive_and_failure(self):
        settings_output = settings_generated()
        out = MOD / 'out/tests'
        out.mkdir(parents=True, exist_ok=True)
        archive = out / 'report.tar'
        includes = (
            MOD.parent / 'include', LIB / 'log/include', LIB / 'microtar/include',
            settings_output, LIB / 'settings/include', LIB / 'json/include', LIB / 'spare-memory/include',
            LIB / 'tasks/include', LIB / 'critical-sections/include', LIB / 'memory/include',
            LIB / 'memory-guard/include', LIB / 'qrcode/include', LIB / 'timer-clock/include',
        )
        sources = (
            MOD / 'report.c', MOD / 'generated/manifest.c', MOD / 'tests/host.c', LIB / 'log/log.c',
            LIB / 'log/tests/host.c', LIB / 'microtar/microtar.c', LIB / 'settings/json.c', LIB / 'json/json.c',
        )
        # The archive uses the JSON writer; discard uncalled codecs whose
        # binding/action registries belong to other firmware libraries.
        flags = ('-DFM_LOG_HOST', '-ffunction-sections', '-Wno-pointer-to-int-cast')
        exe = _build_check('bug-report-archive', sources, includes, flags)
        result=subprocess.run([str(exe),'report.tar'],cwd=out,check=True,capture_output=True,text=True)
        bytes_written,total_bytes,writes,state_serializations=result.stdout.split()
        raw_archive=archive.read_bytes()
        self.assertEqual((int(bytes_written),int(total_bytes)),(len(raw_archive),len(raw_archive)))
        self.assertEqual(int(writes),(len(raw_archive)+32*1024-1)//(32*1024))
        self.assertEqual(int(state_serializations),1)
        with tarfile.open(archive) as tar:
            self.assertEqual(tar.getnames(),['screen.bmp','logs/ui.bin','live.bin','state.json','manifest.json'])
            live=tar.extractfile('live.bin').read()
            self.assertEqual(live,bytes([0xaa])*16384+bytes([0x55])*(262145-16384))
            self.assertEqual(json.load(tar.extractfile('state.json')),
                             dict(ui_mode=3,settings=[]))
            manifest=json.load(tar.extractfile('manifest.json'))
            jsonschema.validate(manifest,json.loads((MOD/'schemas/manifest.schema.json').read_text()))
            self.assertEqual(manifest['captured_at'],'2026-10-26T13:24:35')
            self.assertEqual(len(tar.extractfile('screen.bmp').read()),66+1440*480)
            self.assertEqual(manifest['commit'],'0123456789012345678901234567890123456789')
            for item in manifest['files']:
                if item.get('status',0):
                    self.assertNotIn(item['path'],tar.getnames());continue
                raw=tar.extractfile(item['path']).read()
                self.assertEqual(item['bytes'],len(raw))
                self.assertNotIn('crc32',item)

        subprocess.run([str(exe),'empty-clock.tar','no-clock'],cwd=out,check=True,capture_output=True)
        with tarfile.open(out/'empty-clock.tar') as tar:
            self.assertEqual(json.load(tar.extractfile('manifest.json'))['captured_at'],'')
