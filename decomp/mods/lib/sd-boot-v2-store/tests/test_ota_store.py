"""The committed atomic store over a real host file system and SHA-256."""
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
SETTINGS = COMPONENT.parent / "settings"
DOCUMENTS = COMPONENT.parent / "sd-boot-v2-documents"
BUILD = COMPONENT / "build/tests"

SCENARIOS = (
    "names",
    "firmware_folder",
    "xh2s_identity",
    "choice",
    "manifest_recovery",
    "commit_layout",
    "commit_missing",
    "commit_torn",
    "commit_tie",
    "commit_duplicate",
    "replace_recover",
    "replace_failure",
    "download_resume",
    "download_bad_hash",
    "download_conflict",
    "download_restart",
    "download_complete_partial",
    "sweep_roots",
    "sweep_torn",
    "sweep_missing",
    "bounds",
    "state_boot",
    "state_torn",
    "state_reuse_confirmed",
    "state_reuse_timed",
    "running_store_healthy_boot",
    "state_abandoned",
    "state_skip_other",
    "stage2_chain",
    "stage2_promote",
    "stage2_exhausted",
)


def compile_driver():
    settings_output = settings_generated()
    BUILD.mkdir(parents=True, exist_ok=True)
    executable = BUILD / "ota-store-host"
    sources = (
        COMPONENT / "ota_store.c",
        COMPONENT / "running_store.c",
        COMPONENT.parent / "boot-message/boot_message.c",
        SETTINGS / "json.c", SETTINGS.parent / "json/json.c",
        settings_output / 'actions.c',
        settings_output / 'bindings.c',
        *sorted((DOCUMENTS / "generated").glob("*.generated.c")),
        COMPONENT / "tests/host.c",
    )
    subprocess.run(
        [
            os.environ.get("CC") or shutil.which("cc"),
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-misleading-indentation",
            "-Wno-unused-function",
            "-Wno-format-truncation",
            "-O2",
            "-fsanitize=address,undefined",
            "-I",
            str(COMPONENT / "include"),
            "-I",
            str(COMPONENT.parent / "boot-message/include"),
            "-I",
            str(settings_output), '-I', str(SETTINGS / "include"), "-I", str(SETTINGS.parent / "json/include"),
            "-I",
            str(DOCUMENTS / "include"),
            "-I",
            str(DOCUMENTS / "generated"),
            *[str(source) for source in sources],
            "-o",
            str(executable),
        ],
        check=True,
    )
    return executable


class OtaStoreTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.executable = compile_driver()

    def run_scenario(self, scenario):
        with tempfile.TemporaryDirectory(prefix="ota-store-") as directory:
            result = subprocess.run(
                [str(self.executable), scenario, directory],
                text=True,
                capture_output=True,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), f"PASS {scenario}")

    def test_store_names_and_hashes(self):
        self.run_scenario("names")

    def test_manifest_choice_and_recovery(self):
        for scenario in ("firmware_folder", "xh2s_identity", "choice", "manifest_recovery"):
            with self.subTest(scenario=scenario):
                self.run_scenario(scenario)

    def test_manifest_commit_writes_the_older_slot(self):
        for scenario in ("commit_layout", "commit_missing", "commit_torn", "commit_tie"):
            with self.subTest(scenario=scenario):
                self.run_scenario(scenario)

    def test_manifest_commit_rejects_duplicate_paths(self):
        self.run_scenario("commit_duplicate")

    def test_interrupted_replace_recovers_before_read(self):
        self.run_scenario("replace_recover")

    def test_replace_failure_keeps_the_target(self):
        self.run_scenario("replace_failure")

    def test_interrupted_download_resumes_and_checks_the_hash(self):
        for scenario in (
            "download_resume",
            "download_bad_hash",
            "download_conflict",
            "download_restart",
            "download_complete_partial",
        ):
            with self.subTest(scenario=scenario):
                self.run_scenario(scenario)

    def test_sweep_uses_every_firmware_manifest_and_pending_hashes(self):
        self.run_scenario("sweep_roots")

    def test_sweep_stops_on_an_unparseable_manifest(self):
        self.run_scenario("sweep_torn")

    def test_sweep_without_a_card_layout_is_a_no_op(self):
        self.run_scenario("sweep_missing")

    def test_bounded_buffers_refuse_truncation(self):
        self.run_scenario("bounds")

    def test_release_attempts_and_confirmation(self):
        for scenario in ("state_boot", "state_torn", "state_reuse_confirmed",
                         "state_reuse_timed", "state_abandoned", "state_skip_other"):
            with self.subTest(scenario=scenario):
                self.run_scenario(scenario)

    def test_stage2_chaining_and_promotion(self):
        for scenario in ("stage2_chain", "stage2_promote", "stage2_exhausted"):
            with self.subTest(scenario=scenario):
                self.run_scenario(scenario)


if __name__ == "__main__":
    unittest.main()
