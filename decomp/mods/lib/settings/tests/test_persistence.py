"""Real shared-document code, with declared asynchronous storage substitutes."""
import json
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from elftools.elf.elffile import ELFFile
import pytest

from decomp.mods.lib.settings import ctest_generators
from tools.ctest.ninja import HostBuilder, HostGeneratedSource, HostGenerator, HostLink, HostObject

COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[3]
PLATFORM = (COMPONENT / "camera/card.c", COMPONENT / "camera/storage.c")
GATE = COMPONENT / 'exr2/gate.c'
A7_GATE = COMPONENT / 'xpp/gate.c'
XP5 = COMPONENT / 'xp5'
XP5_FLUSH = (XP5 / 'located/flush.c', XP5 / 'power-off/power_off.c',
             COMPONENT.parent / 'restart/xp5/settings-flush/settings_flush.c')


def with_a7(objects, flags, *, everywhere=()):
    """The same program over X-Processor Pro's gate: `flags` reach the
    settings sources, `everywhere` every source."""
    settings = {COMPONENT / 'settings.c', *PLATFORM, GATE}
    return tuple(
        HostObject(A7_GATE if item.source == GATE else item.source,
                   (*item.flags, *everywhere, *(flags if item.source in settings else ())),
                   item.includes, optional_warnings=False)
        for item in objects)


@pytest.mark.cpu_slots(1)
class PersistenceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        libraries = COMPONENT.parent
        script = COMPONENT / 'generate.py'
        catalog = COMPONENT / 'tests/host/action-catalog.json'
        outputs, inputs = ctest_generators.plan(script, None)
        generated = HostGenerator(
            script, None, outputs, (Path(ctest_generators.__file__), *inputs, catalog),
            ('--action-catalog', str(catalog)),
        )
        includes = (
            libraries / 'log/include', libraries / 'critical-sections/include',
            libraries / 'memory/include', libraries / 'tasks/include',
            libraries / 'timer-clock/include', libraries / 'event/include', libraries / 'work/include',
            generated,
            COMPONENT / 'include', COMPONENT / 'camera/include', libraries / 'json/include', libraries / 'cardio/include',
            libraries / 'cardio/xpp/include',
            libraries / 'camera-state/include',
            libraries / 'safe-files/include', libraries / 'save-data/include',
            libraries / 'xpp-settings/include', libraries / 'menu-stock-choices/include',
            COMPONENT / 'tests/host/engine', COMPONENT / 'tests/host', libraries / 'resources/native-state/include', ROOT / 'decomp/mods/include',
        )
        sources = (
            libraries / 'log/log.c', libraries / 'log/tests/host.c',
            libraries / 'event/dispatch.c',
            COMPONENT / 'settings.c', COMPONENT / 'json.c', libraries / 'json/json.c',
            *PLATFORM, GATE, libraries / 'resources/native-state/native_state.c', COMPONENT / 'camera/work/schedule.c', *(HostGeneratedSource(generated, name) for name in (
                'controls_dial.c', 'controls_function.c', 'controls_quick_menu.c', 'actions.c',
                'bindings.c', 'menu.generated.c', 'save_data.c', 'stock_choices.generated.c',
            )),
            libraries / 'menu-stock-choices/current/stock_choice_storage.c',
            COMPONENT / 'tests/persistence.c',
        )
        sanitize = ('-fsanitize=undefined',) if sys.platform == 'darwin' else ('-fsanitize=address,undefined',)
        flags = (
            '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
            '-Wno-missing-field-initializers', '-include', 'fm_event_host.h', '-DX70_SETTINGS_HOST', '-DFM_LOG_HOST',
            '-DFM_SAVE_DATA_DATE_CARD_NAME_DEFAULT=1', *sanitize, '-fno-sanitize-recover=undefined',
        )
        objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in sources)
        cls.objects = objects
        cls.sanitize = sanitize
        cls.exe = HostBuilder(ROOT, cc='cc').build_check(HostLink('settings-persistence', objects, sanitize))

    def scenario(self,n,*args,exe=None):
        result=subprocess.run([str(exe or self.exe),str(n),*args],text=True,capture_output=True,check=True)
        remaining=result.stdout.lstrip();documents=[];decoder=json.JSONDecoder()
        while remaining:
            value,end=decoder.raw_decode(remaining)
            documents.append(value);remaining=remaining[end:].lstrip()
        return documents
    def test_save_data_rec_auto_send_during_load_and_back_to_default(self):
        off, on = self.scenario(84)
        other = {'date_folders': True, 'raw_crop_file': False}
        self.assertEqual(off['save_data'], {**other, 'rec_auto_send': False})
        self.assertEqual(on['save_data'], other)

    def test_save_data_commit_during_initial_load_preserves_other_fields(self):
        for scenario in (42, 43, 44, 45, 46, 47):
            with self.subTest(scenario=scenario):
                saved = self.scenario(scenario)[0].get('save_data', {})
                self.assertEqual(saved.get('date_folders', False), scenario < 46)
                self.assertEqual(saved.get('date_card_name', True), scenario in (44, 45))
                self.assertEqual(saved.get('raw_crop_file', True), scenario in (44, 45))

    def test_save_data_removal_discards_edits_for_the_previous_sd_card(self):
        self.scenario(48)
        self.scenario(49)

    def test_save_data_callback_restores_an_edit_overlapped_by_initial_load(self):
        self.scenario(50)

    def test_card_with_profile_snapshots_loads_every_other_section(self):
        """A SETTINGS.JSN from a body with c1..c7 still loads on one without them."""
        self.scenario(64)

    def test_overlong_stock_choice_value_stays_in_the_file_and_other_sections_load(self):
        """A value name past the limit refuses only its section, which later saves keep."""
        self.scenario(83)

    def test_a_salvaged_document_is_read_again_when_its_sd_card_was_not_listed(self):
        self.scenario(78)

    def test_save_data_decode_retries_when_an_edit_overlaps_publication(self):
        self.scenario(51)

    def test_restart_flush_writes_a_pending_save_and_reports_a_failure(self):self.scenario(82, exe=self.xp5_executable())
    def test_power_off_flush_finishes_a_pending_save(self):self.scenario(80, exe=self.xp5_executable())
    def test_power_off_flush_gives_up_when_a_save_cannot_progress(self):self.scenario(81, exe=self.xp5_executable())
    def test_a_waiting_save_is_made_before_the_sd_card_closes(self):self.scenario(96)
    def test_a_save_that_cannot_be_made_does_not_hold_the_sd_card_open(self):
        for scenario in (91, 92, 93, 94, 95):
            with self.subTest(scenario=scenario):
                self.scenario(scenario)
    def test_section_events_follow_publication_and_requests(self):self.scenario(36)
    def test_boot_registration_uses_defaults_until_the_recovered_read(self):self.scenario(37)
    def test_registration_after_screen_on_schedules_the_recovered_read(self):self.scenario(39)
    def test_idle_session_schedules_nothing_after_its_load(self):self.scenario(40)
    def test_owners_past_the_32nd_fail_alone(self):self.scenario(41)
    def test_loaded_clean_document_skips_readiness_until_work_arrives(self):self.scenario(14)
    def test_busy_shared_parser_retries_without_publishing_defaults_or_losing_the_load(self):self.scenario(13)
    def test_shared_output_waits_for_the_completed_document_to_drain(self):
        self.assertEqual(self.scenario(12),[{'experimental':{'style':'cupertino'}},{'absent':{'answer':'keep'}}])
    def test_idle_polls_and_successful_codecs_do_not_fill_log(self):self.scenario(11)
    def test_unregistered_section_is_preserved(self):self.assertEqual(self.scenario(0)[0],{'absent':{'answer':'keep'}})
    def test_failed_write_stays_dirty_and_retry_can_succeed(self):self.scenario(1)
    def test_malformed_document_keeps_complete_sections_and_saves_again(self):
        self.assertEqual(self.scenario(2)[0],{'controls':{'dial':{'exposure_compensation_dial':{'action':'iso'}}}})
    def test_save_preserves_the_rejected_section_bytes(self):self.assertEqual(self.scenario(3)[0]['menu'],{'style':'typo'})
    def test_new_request_during_write_is_not_false_completion(self):self.assertEqual(self.scenario(4)[0]['controls'],{'dial':{'exposure_compensation_dial':{'action':'iso'}}})
    def test_missing_file_uses_defaults_and_creates_document(self):self.assertEqual(self.scenario(5)[0],{})
    def test_late_registration_does_not_reapply_existing_sections(self):self.scenario(7)
    def test_af_document_is_independent(self):
        af,shared=self.scenario(6);self.assertEqual(af,{'experimental':{'style':'cupertino'}});self.assertNotIn('experimental',shared)

    def test_mods_contribute_three_controls_objects(self):
        self.assertEqual(self.scenario(8)[0],{'controls':{'function':{'selector_up':'select_recipe'},'quick_menu':{'16':'select_recipe'}}})
    def test_overlapping_and_invalid_section_paths_rejected(self):self.scenario(9)
    def test_wrong_parent_type_does_not_publish_defaults(self):self.scenario(10)
    def test_card_reinserted_keeps_its_sections_and_drops_the_unwritten_change(self):
        self.scenario(15)
    def test_swapped_card_loads_its_own_document_and_never_receives_the_first(self):
        self.scenario(16)
    def test_swapped_card_without_a_document_uses_defaults(self):
        self.scenario(17)
    def test_removal_during_a_read_discards_that_card_text(self):self.scenario(18)
    def test_removal_during_a_write_fails_it_and_reloads(self):self.scenario(19)
    def test_invalid_section_after_a_swap_uses_defaults_not_the_first_card(self):
        self.scenario(20)
    def test_transient_boot_read_failure_is_retried_and_keeps_changes_made_meanwhile(self):
        self.assertEqual(self.scenario(21)[0],{'controls':{'dial':{'exposure_compensation_dial':{'action':'iso'}}},'menu':{'style':'teenage'},'absent':{'answer':'keep'}})
    def test_boot_read_retries_are_bounded_and_never_report_loaded(self):self.scenario(22)
    def test_card_swapped_between_ticks_is_detected_by_the_media_epoch(self):self.scenario(23)

    # Saves in place as plain JSON, salvage and capacity.
    def test_torn_save_keeps_whole_sections_and_the_next_save_keeps_the_file_size(self):self.scenario(24)
    def test_leftover_temporary_copy_is_never_used_or_removed(self):self.scenario(25)
    def test_file_cut_short_by_hand_keeps_its_whole_sections_and_saves_again(self):
        self.assertEqual(self.scenario(26)[0],{'controls':{'dial':{'exposure_compensation_dial':{'action':'iso'}}},'menu':{'style':'teenage'}})
    def test_hand_edited_file_loads(self):
        self.assertEqual(self.scenario(27)[0],{'controls':{'dial':{'exposure_compensation_dial':{'action':'iso'}}},'menu':{'style':'teenage'}})
    def test_stale_tail_after_the_document_is_ignored(self):
        self.assertEqual(self.scenario(28)[0],{'controls':{'dial':{'exposure_compensation_dial':{'action':'iso'}}},'menu':{'style':'teenage'}})
    def test_only_edited_values_that_differ_from_defaults_are_stored(self):
        self.assertEqual(self.scenario(29)[0],{'absent':{'answer':'keep'}})
    def test_overflowing_section_keeps_its_last_text_and_others_save(self):
        self.assertEqual(self.scenario(30)[0],{'big':{'v':'small'},'menu':{'style':'teenage'}})
    def power_cycle(self,lost,boot,*,exe=None):
        with tempfile.TemporaryDirectory() as directory:
            card=f'{directory}/card';self.scenario(lost,card,exe=exe);return self.scenario(boot,card,exe=exe)[0]
    def test_power_lost_during_a_save_keeps_whole_sections_and_saves_again(self):
        self.assertEqual(self.power_cycle(31,32),{'controls':{'dial':{'exposure_compensation_dial':{'action':'iso'}}},'menu':{'style':'eva01'}})
    def test_save_cut_off_by_a_sleep_is_written_again_on_the_same_sd_card(self):self.scenario(76)
    def test_change_during_a_sleep_is_written_once_the_sd_card_is_back(self):self.scenario(77)
    def test_each_document_reports_its_own_failed_save_once(self):self.scenario(90)
    def test_unchanged_saves_do_not_write(self):self.scenario(33)
    def test_power_lost_at_any_byte_never_mixes_old_and_new_values(self):self.scenario(34)
    def test_scoped_refresh_keeps_pending_edits_and_saves_from_the_latest_image(self):
        self.scenario(53)
    def test_save_preserves_raw_unowned_members_and_rejected_strings(self):
        self.scenario(54)
    def test_oversized_document_is_never_rewritten(self):
        self.scenario(55)
    def test_first_read_keeps_pending_edits_without_a_merge_callback(self):
        for edit in (56,57):
            with self.subTest(edit=edit):
                self.scenario(edit)
    def test_save_defers_while_the_shared_parser_is_busy(self):
        self.scenario(58)
    def test_native_tickets_cover_coalesced_revisions_and_same_medium_retries(self):
        self.scenario(59)
    def test_native_tickets_keep_no_medium_and_stale_medium_failures(self):
        self.scenario(60)
    def test_native_stamps_check_published_revision_and_medium(self):
        self.scenario(61)
    def test_native_saves_cannot_cover_an_unrequested_publication(self):
        self.scenario(62)
        self.scenario(63)
    def test_grouped_section_at_the_cap_is_stored_whole_or_refused(self):self.scenario(35)

    @classmethod
    def xp5_executable(cls):
        """The same program over X-Processor 5's gate and its restart and power-off flushes."""
        first = cls.objects[0]
        flags = (*first.flags, '-DFM_SETTINGS_HOST_XP5')
        libraries = COMPONENT.parent
        includes = (COMPONENT / 'tests/host/xp5', *first.includes, libraries / 'restart/include', libraries / 'power/include')
        sources = [XP5 / 'located/gate.c' if item.source == GATE else item.source for item in cls.objects]
        objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in (*sources, *XP5_FLUSH))
        return HostBuilder(ROOT, cc='cc').build_check(HostLink('settings-persistence-xp5', objects, cls.sanitize))

    @classmethod
    def named_executable(cls, *, a7=False):
        flags = ('-DA7_CARD_TARGET', '-DXPP_CARDIO_DELETE') if a7 else ()
        named = '-DFM_SETTINGS_NAMED_DOCUMENTS'
        objects = with_a7(cls.objects, flags, everywhere=(named,)) if a7 else tuple(
            HostObject(item.source, (*item.flags, named), item.includes, optional_warnings=False)
            for item in cls.objects)
        return HostBuilder(ROOT, cc='cc').build_check(
            HostLink('settings-persistence-named-a7' if a7 else 'settings-persistence-named',
                     objects, cls.sanitize)
        )

    def test_enabling_named_documents_preserves_builtin_output_bytes(self):
        named = self.named_executable()
        for scenario in (0, 1, 3, 12):
            with self.subTest(scenario=scenario):
                def output(exe):
                    return subprocess.check_output([exe, str(scenario)], timeout=10)
                self.assertEqual(output(self.exe), output(named))

    def test_named_document_registration_and_save(self):
        self.assertEqual(self.scenario(65, exe=self.named_executable()), [{'my_menu': {'value': 42}}])

    def test_named_document_refuses_unreadable_or_oversized_input(self):
        exe = self.named_executable()
        for scenario in (66, 67, 71):
            with self.subTest(scenario=scenario):
                self.scenario(scenario, exe=exe)

    def test_named_document_torn_after_its_new_value_loads_it_and_saves_again(self):
        self.assertEqual(self.power_cycle(68, 69, exe=self.named_executable()), {'my_menu': {'value': 42}})

    def test_named_document_reloads_after_sd_card_change(self):
        self.scenario(70, exe=self.named_executable())

    def test_named_document_uses_the_idle_gate_on_a7(self):
        self.assertEqual(self.scenario(72, exe=self.named_executable(a7=True)), [{'my_menu': {'value': 19}}])

    @pytest.mark.skipif(sys.platform == 'darwin', reason='x70mod.h places nothing on Mach-O')
    def test_the_document_buffers_leave_a_short_data_region(self):
        """settings/xpp/late-files: the text and the write source link with the late buffers."""
        objects = tuple(HostObject(item.source, item.flags, (COMPONENT / 'xpp/late-files/include', *item.includes),
                                   optional_warnings=False) for item in self.objects)
        late = HostBuilder(ROOT, cc='cc').build_check(HostLink('settings-persistence-late', objects, self.sanitize))
        for exe, prefix in ((self.exe, '.x70mod.shared.'), (late, '.x70mod.data_region_late.json_file_settings_')):
            with open(exe, 'rb') as file:
                elf = ELFFile(file)
                buffers = {symbol.name: elf.get_section(symbol['st_shndx']).name
                           for symbol in elf.get_section_by_name('.symtab').iter_symbols()
                           if symbol.name in ('document_text', 'FM_settingsOutput')}
            self.assertEqual(set(buffers), {'document_text', 'FM_settingsOutput'})
            for name, section in buffers.items():
                self.assertTrue(section.startswith(prefix), (name, section))
        self.assertEqual(self.power_cycle(73, 74, exe=late)['halation'], {'size': 'large'})

    def test_page_open_in_play_saves_there(self):
        self.check_page_open_in_play('settings-persistence-play')

    def test_page_open_in_play_saves_there_with_sliced_work(self):
        # The X-T20's options (targets/xt20-211.h), and one section per tick.
        for step in (1, 32):
            with self.subTest(step=step):
                self.check_page_open_in_play(f'settings-persistence-play-sliced-{step}', (
                    f'-DXPP_SETTINGS_APPLY_STEP={step}', '-DXPP_SETTINGS_SLICE=1'))

    def check_page_open_in_play(self, name, options=()):
        flags = ('-DA7_CARD_TARGET', '-DXPP_CARDIO_DELETE', '-DXPP_UI_MODE_PLAY=4u', *options)
        test = COMPONENT / 'tests/persistence.c'
        objects = tuple(HostObject(item.source, (*item.flags, *flags[2:]), item.includes, optional_warnings=False)
                        if item.source == test else item for item in with_a7(self.objects, flags))
        exe = HostBuilder(ROOT, cc='cc').build_check(
            HostLink(name, objects, self.sanitize))
        self.assertEqual(self.scenario(75, exe=exe)[0], {
            'controls': {'dial': {'exposure_compensation_dial': {'action': 'iso'}}},
            # The last save: over an open stock menu.
            'menu': {'style': 'teenage'}, 'absent': {'answer': 'keep'}})

    def test_the_engine_and_the_storage_agree_on_a_document(self):
        # settings.c is an interface source: it gets the target's card_compile_defines, not its header.
        # camera/storage.c gets both. A field under a switch only one of them sees moves `text`.
        targets = ROOT / 'decomp/mods/targets'
        includes = [flag for path in self.objects[0].includes if isinstance(path, Path) for flag in ('-I', str(path))]
        for name in ('xt20-211', 'x100f-212'):
            defines = json.loads((targets / f'{name}.json').read_text())['card_compile_defines']
            layouts = {}
            for source, header in (('settings.c', ()), ('camera/storage.c', ('-include', targets / f'{name}.h'))):
                with self.subTest(target=name, source=source), tempfile.TemporaryDirectory() as folder:
                    probe, output = Path(folder) / 'probe.c', Path(folder) / 'probe.o'
                    probe.write_text(
                        '#include "../include/target/fm_settings_state.h"\n'
                        'char probe_size[sizeof(struct document)];\n'
                        'char probe_text[__builtin_offsetof(struct document, text)];\n')
                    subprocess.run(['cc', '-std=gnu11', '-w', '-c', '-DX70_SETTINGS_HOST', '-DA7_CARD_TARGET',
                                    *(f'-D{define}' for define in defines), *map(str, header),
                                    '-iquote', str((COMPONENT / source).parent),
                                    '-iquote', str(COMPONENT / 'camera'), *includes,
                                    str(probe), '-o', str(output)], check=True, capture_output=True, text=True)
                    with output.open('rb') as file:
                        symbols = ELFFile(file).get_section_by_name('.symtab')
                        layouts[source] = tuple(symbols.get_symbol_by_name(symbol)[0]['st_size']
                                                for symbol in ('probe_size', 'probe_text'))
            with self.subTest(target=name):
                self.assertEqual(layouts['settings.c'], layouts['camera/storage.c'])

    def test_partial_object_save_and_boot_reload_round_trip(self):
        saved = self.power_cycle(73, 74)
        self.assertEqual(saved['halation'], {'size': 'large'})
        self.assertEqual(saved['mods'], {'hidden': [4185]})
