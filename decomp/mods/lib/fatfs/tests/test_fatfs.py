"""FatFs and the atomic store on images made by hdiutil/newfs_msdos."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())


COMPONENT = Path(__file__).resolve().parents[1]
LIBS = COMPONENT.parent
DOCUMENTS = LIBS / 'sd-boot-v2-documents'
BUILD = COMPONENT / 'build/tests'

OTA_SCENARIOS = (
    'names', 'choice', 'manifest_recovery', 'commit_layout', 'commit_missing',
    'commit_torn', 'commit_tie', 'commit_duplicate', 'replace_recover',
    'replace_failure', 'download_resume', 'download_bad_hash',
    'download_conflict', 'download_restart', 'download_complete_partial',
    'sweep_roots', 'sweep_torn', 'sweep_missing', 'bounds', 'state_boot',
    'state_torn', 'state_skip_other', 'stage2_chain', 'stage2_promote',
    'stage2_exhausted', 'running_store_healthy_boot',
)


def compiler():
    found = os.environ.get('CC') or shutil.which('cc')
    if not found:
        raise unittest.SkipTest('a C compiler is required')
    return found


def common_arguments():
    settings_output = settings_generated()
    return [
        '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-Wno-misleading-indentation', '-Wno-unused-function',
        '-Wno-format-truncation', '-O2', '-fsanitize=address,undefined',
        '-I', str(COMPONENT / 'include'),
        '-I', str(COMPONENT / 'private'),
        '-I', str(LIBS / 'fatfs-store/include'),
        '-I', str(LIBS / 'sd-boot-v2-store/include'),
        '-I', str(LIBS / 'boot-message/include'),
        '-I', str(DOCUMENTS / 'include'),
        '-I', str(DOCUMENTS / 'generated'),
        '-I', str(settings_output), '-I', str(LIBS / 'settings/include'), "-I", str(LIBS / 'json/include'),
    ]


def compile_driver(output, extra):
    BUILD.mkdir(parents=True, exist_ok=True)
    command = [compiler(), *common_arguments(), *map(str, extra),
               '-o', str(output)]
    subprocess.run(command, check=True)
    return output


def compile_fatfs_driver():
    settings_output = settings_generated()
    return compile_driver(BUILD / 'fatfs-host', (
        COMPONENT / 'upstream/ff.c',
        COMPONENT / 'diskio.c',
        COMPONENT / 'fatfs.c',
        LIBS / 'fatfs-store/store.c',
        LIBS / 'sd-boot-v2-store/ota_store.c',
        LIBS / 'boot-message/boot_message.c',
        *sorted((DOCUMENTS / 'generated').glob('*.generated.c')),
        LIBS / 'settings/json.c', LIBS / 'json/json.c',
        settings_output / 'actions.c',
        settings_output / 'bindings.c',
        COMPONENT / 'tests/host.c',
    ))


def compile_ota_driver():
    settings_output = settings_generated()
    host = LIBS / 'sd-boot-v2-store/tests/host.c'
    source = host.read_text()
    source = source.replace('#include <dirent.h>\n', '', 1)
    start = source.index('struct host {')
    finish = source.index('struct sha256 {')
    source = (source[:start]
              + (COMPONENT / 'tests/ota_host_file_ops.inc').read_text()
              + '\n' + source[finish:])
    old_store = '''static void default_store(void)
{
    store.files = &file_ops;
    store.sha256 = &sha_ops;
    store.base = host.root;
    store.firmware = "X70-110";
}'''
    new_store = '''static void default_store(void)
{
    store.files = &file_ops;
    store.sha256 = &sha_ops;
    store.base = "";
    store.firmware = "X70-110";
}'''
    if old_store not in source:
        raise RuntimeError('ota-store host default_store changed')
    source = source.replace(old_store, new_store, 1)
    old_running_store = '&sha_ops, host.root, "X70-110")'
    if old_running_store not in source:
        raise RuntimeError('ota-store host running store changed')
    source = source.replace(old_running_store, '&sha_ops, "", "X70-110")')
    start = source.index('int main(int argc')
    source = (source[:start]
              + (COMPONENT / 'tests/ota_host_main.inc').read_text())
    generated = BUILD / 'fatfs-ota-host.c'
    BUILD.mkdir(parents=True, exist_ok=True)
    generated.write_text('#include "x70_fatfs.h"\n#include "x70_fatfs_store.h"\n'
                         + source)
    return compile_driver(BUILD / 'fatfs-ota-host', (
        COMPONENT / 'upstream/ff.c',
        COMPONENT / 'diskio.c',
        COMPONENT / 'fatfs.c',
        LIBS / 'fatfs-store/store.c',
        LIBS / 'sd-boot-v2-store/ota_store.c',
        LIBS / 'sd-boot-v2-store/running_store.c',
        LIBS / 'boot-message/boot_message.c',
        *sorted((DOCUMENTS / 'generated').glob('*.generated.c')),
        LIBS / 'settings/json.c', LIBS / 'json/json.c',
        settings_output / 'actions.c',
        settings_output / 'bindings.c',
        generated,
    ))


def compile_fuzz_driver():
    return compile_driver(BUILD / 'fatfs-fuzz', (
        COMPONENT / 'upstream/ff.c',
        COMPONENT / 'diskio.c',
        COMPONENT / 'fatfs.c',
        COMPONENT / 'tests/fuzz.c',
    ))


def create_image(path, size='64m', cluster_sectors=None):
    hdiutil = shutil.which('hdiutil')
    if not hdiutil:
        raise unittest.SkipTest('hdiutil is required for mounted FAT32 scenarios')
    command = [
        hdiutil, 'create', '-quiet', '-size', size, '-fs', 'MS-DOS FAT32',
        '-layout', 'NONE', '-volname', 'FATFSTEST',
    ]
    if cluster_sectors:
        command += ['-fsargs', f'-c {cluster_sectors}']
    subprocess.run([*command, str(path)], check=True)
    return hdiutil


def clone_image(source, target):
    result = subprocess.run(['cp', '-c', str(source), str(target)],
                            capture_output=True)
    if result.returncode:
        shutil.copyfile(source, target)


class FatFsImageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fatfs_driver = compile_fatfs_driver()
        cls.ota_driver = compile_ota_driver()
        cls.temp = tempfile.TemporaryDirectory(prefix='fatfs-image-')
        cls.images = {}
        for name, size, cluster_sectors in (
                ('one-sector', '64m', None), ('two-sector', '80m', 2)):
            image = Path(cls.temp.name) / f'{name}.dmg'
            create_image(image, size, cluster_sectors)
            cls.images[name] = image

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def image(self, base, name):
        image = Path(self.temp.name) / f'{base}-{name}.dmg'
        clone_image(self.images[base], image)
        return image

    def run_fatfs_driver(self, image):
        result = subprocess.run([str(self.fatfs_driver), str(image)],
                                text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('PASS fatfs fragments=3 directories=2', result.stdout)

    def run_ota_scenario(self, image, scenario):
        result = subprocess.run([str(self.ota_driver), scenario, str(image)],
                                text=True, capture_output=True)
        self.assertEqual(result.returncode, 0,
                         f'{scenario}:\n{result.stdout}{result.stderr}')
        self.assertEqual(result.stdout.strip(), f'PASS {scenario}')

    def test_fatfs_and_atomic_store_on_fat32_image(self):
        for base in self.images:
            with self.subTest(image=base, program='fatfs'):
                self.run_fatfs_driver(self.image(base, 'fatfs'))
            for scenario in OTA_SCENARIOS:
                with self.subTest(image=base, scenario=scenario):
                    self.run_ota_scenario(self.image(base, scenario), scenario)


# Volume shapes: 40 MiB fills up and wraps allocation; the others vary the
# cluster size.
FUZZ_IMAGES = (('full', '40m', None), ('one-sector', '64m', None),
               ('two-sector', '80m', 2), ('eight-sector', '300m', 8))
FUZZ_SEEDS = int(os.environ.get('FUJIMOD_FATFS_FUZZ_SEEDS', '12'))
FUZZ_OPERATIONS = int(os.environ.get('FUJIMOD_FATFS_FUZZ_OPERATIONS', '400'))


class FatFsFuzzTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.driver = compile_fuzz_driver()
        cls.temp = tempfile.TemporaryDirectory(prefix='fatfs-fuzz-')
        cls.images = {}
        for name, size, cluster_sectors in FUZZ_IMAGES:
            image = Path(cls.temp.name) / f'{name}.dmg'
            create_image(image, size, cluster_sectors)
            cls.images[name] = image

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_random_operations_match_the_model_and_fsck(self):
        fsck = shutil.which('fsck_msdos')
        if not fsck:
            raise unittest.SkipTest('fsck_msdos is required')
        for name, base in self.images.items():
            for seed in range(FUZZ_SEEDS):
                with self.subTest(image=name, seed=seed):
                    image = Path(self.temp.name) / f'{name}-{seed}.dmg'
                    clone_image(base, image)
                    run = subprocess.run([str(self.driver), str(image), str(seed),
                                          str(FUZZ_OPERATIONS)], text=True, capture_output=True)
                    self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                    checked = subprocess.run([fsck, '-n', str(image)], text=True,
                                             capture_output=True)
                    self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
                    image.unlink()


if __name__ == '__main__':
    unittest.main()
