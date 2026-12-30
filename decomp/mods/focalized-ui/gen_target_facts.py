#!/usr/bin/env python3
"""Generate Focalized UI's named stock values and policy for one target.

Allocation budgets and shown priority are target policy, not stock properties.
Missing inputs refuse by fact name through the target-aware asset protocol.
"""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]

from tools import firmware_registry as registry  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, generate_target_facts, run_generator  # noqa: E402

OUTPUT = 'target_facts.generated.h'
FACTS = {
    'focalized_ui_view_arena_bytes': ('FOCALIZED_VIEW_ARENA_BYTES', 8, 2**32 - 1, 8),
    'focalized_ui_heading_mode_auto': ('FOCALIZED_HEADING_MODE_AUTO', 0, 2**32 - 1, 1),
    'focalized_ui_heading_mode_advanced_sr_auto': ('FOCALIZED_HEADING_MODE_ADVANCED_SR_AUTO', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_portrait': ('FOCALIZED_HEADING_MODE_PORTRAIT', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_landscape': ('FOCALIZED_HEADING_MODE_LANDSCAPE', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_sport': ('FOCALIZED_HEADING_MODE_SPORT', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_special_first': ('FOCALIZED_HEADING_MODE_SPECIAL_FIRST', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_special_second': ('FOCALIZED_HEADING_MODE_SPECIAL_SECOND', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_panorama': ('FOCALIZED_HEADING_MODE_PANORAMA', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_multiple_exposure': ('FOCALIZED_HEADING_MODE_MULTIPLE_EXPOSURE', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_advanced_filter': ('FOCALIZED_HEADING_MODE_ADVANCED_FILTER', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_program_first': ('FOCALIZED_HEADING_MODE_PROGRAM_FIRST', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_shutter_priority': ('FOCALIZED_HEADING_MODE_SHUTTER_PRIORITY', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_aperture_priority': ('FOCALIZED_HEADING_MODE_APERTURE_PRIORITY', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_manual': ('FOCALIZED_HEADING_MODE_MANUAL', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_program_second': ('FOCALIZED_HEADING_MODE_PROGRAM_SECOND', 1, 2**32 - 1, 1),
    'focalized_ui_heading_mode_movie': ('FOCALIZED_HEADING_MODE_MOVIE', 1, 2**32 - 1, 1),
    'focalized_ui_heading_variant_first': ('FOCALIZED_HEADING_VARIANT_FIRST', 1, 2**32 - 1, 1),
    'focalized_ui_heading_variant_count': ('FOCALIZED_HEADING_VARIANT_COUNT', 1, 2**32 - 1, 1),
    'focalized_ui_gvff_magic': ('FOCALIZED_GVFF_MAGIC', 1, 2**32 - 1, 1),
    'focalized_ui_gvff_solid_paint': ('FOCALIZED_GVFF_SOLID_PAINT', 1, 2**32 - 1, 1),
    'focalized_ui_vector_namespace_mask': ('FOCALIZED_VECTOR_NAMESPACE_MASK', 1, 2**32 - 1, 1),
    'focalized_ui_calendar_event_tag': ('FOCALIZED_CALENDAR_EVENT_TAG', 1, 2**32 - 1, 1),
    'focalized_ui_zone_home_offset': ('FOCALIZED_ZONE_HOME_OFFSET', 1, 2**32 - 1, 1),
    'focalized_ui_zone_destination_offset': ('FOCALIZED_ZONE_DESTINATION_OFFSET', 1, 2**32 - 1, 1),
    'focalized_ui_cpu0_debug_identity': ('FOCALIZED_CPU0_DEBUG_IDENTITY', 1, 2**32 - 1, 1),
    'focalized_ui_playback_root_address': ('FOCALIZED_PLAYBACK_ROOT_ADDRESS', 1, 2**32 - 1, 1),
    'focalized_ui_playback_execution_accepted': ('FOCALIZED_PLAYBACK_EXECUTION_ACCEPTED', 1, 2**32 - 1, 1),
    'focalized_ui_touch_panel': ('FOCALIZED_TOUCH_PANEL', 0, 1, 1),
    # 1: the body's Focal-owned controllers are ported (FOCAL_OWNED_EXR2_FACTS):
    # Focalized UI replaces stock's native cursor, Fn hold, drive and custom WB.
    'focalized_ui_focal_owned_controllers': ('FOCALIZED_FOCAL_OWNED_CONTROLLERS', 0, 1, 1),
    'focalized_ui_input_key_power': ('FOCALIZED_INPUT_KEY_POWER', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_ok': ('FOCALIZED_INPUT_KEY_OK', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_up': ('FOCALIZED_INPUT_KEY_UP', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_down': ('FOCALIZED_INPUT_KEY_DOWN', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_left': ('FOCALIZED_INPUT_KEY_LEFT', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_right': ('FOCALIZED_INPUT_KEY_RIGHT', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_disp_back': ('FOCALIZED_INPUT_KEY_DISP_BACK', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_s1': ('FOCALIZED_INPUT_KEY_S1', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_r1_s1': ('FOCALIZED_INPUT_KEY_R1_S1', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_s2': ('FOCALIZED_INPUT_KEY_S2', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_r1_s2': ('FOCALIZED_INPUT_KEY_R1_S2', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_r2_s1': ('FOCALIZED_INPUT_KEY_R2_S1', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_r2_s2': ('FOCALIZED_INPUT_KEY_R2_S2', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_cmdl_left': ('FOCALIZED_INPUT_KEY_CMDL_LEFT', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_cmdl_right': ('FOCALIZED_INPUT_KEY_CMDL_RIGHT', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_q': ('FOCALIZED_INPUT_KEY_Q', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_play': ('FOCALIZED_INPUT_KEY_PLAY', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_drive': ('FOCALIZED_INPUT_KEY_DRIVE', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_function': ('FOCALIZED_INPUT_KEY_FUNCTION', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_function2': ('FOCALIZED_INPUT_KEY_FUNCTION2', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_delete': ('FOCALIZED_INPUT_KEY_DELETE', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_eye_sensor': ('FOCALIZED_INPUT_KEY_EYE_SENSOR', 1, 2**32 - 1, 1),
    'focalized_ui_input_key_view': ('FOCALIZED_INPUT_KEY_VIEW', 1, 2**32 - 1, 1),
    'focalized_ui_key_lock_timer_offset': ('FOCALIZED_KEY_LOCK_TIMER_OFFSET', 4, 2**32 - 4, 4),
    'focalized_ui_q_edit_offset': ('FOCALIZED_Q_EDIT_OFFSET', 4, 2**32 - 4, 4),
    'focalized_ui_playback_busy_offset': ('FOCALIZED_PLAYBACK_BUSY_OFFSET', 8, 2**32 - 8, 8),
    'focalized_ui_live_leave_event': ('FOCALIZED_LIVE_LEAVE_EVENT', 1, 2**32 - 1, 1),
    'focalized_ui_live_commit_kind': ('FOCALIZED_LIVE_COMMIT_KIND', 1, 2**32 - 1, 1),
    'focalized_ui_live_restore_kind': ('FOCALIZED_LIVE_RESTORE_KIND', 1, 2**32 - 1, 1),
    'focalized_ui_input_commit_snapshot': ('FOCALIZED_INPUT_COMMIT_SNAPSHOT', 0, 2**32 - 1, 1),
    'focalized_ui_record_executor_accepted': ('FOCALIZED_EXECUTOR_ACCEPTED', 1, 2**32 - 1, 1),
    'focalized_ui_record_executor_completed': ('FOCALIZED_EXECUTOR_COMPLETED', 1, 2**32 - 1, 1),
    'focalized_ui_ui_event_q_hold': ('FOCALIZED_UI_EVENT_Q_HOLD', 1, 2**32 - 1, 1),
    'focalized_ui_focus_area_function_key': ('FOCALIZED_FOCUS_AREA_FUNCTION_KEY', 1, 2**32 - 1, 1),
    'focalized_ui_direction_refresh_event': ('FOCALIZED_DIRECTION_REFRESH_EVENT', 1, 2**32 - 1, 1),
    'focalized_ui_direction_refresh_follow_event': ('FOCALIZED_DIRECTION_REFRESH_FOLLOW_EVENT', 1, 2**32 - 1, 1),
    'focalized_ui_rail_single_shot_category': ('FOCALIZED_RAIL_SINGLE_SHOT_CATEGORY', 1, 2**32 - 1, 1),
    'focalized_ui_rail_continuous_shot_category': ('FOCALIZED_RAIL_CONTINUOUS_SHOT_CATEGORY', 1, 2**32 - 1, 1),
    'focalized_ui_q_photometry_setting': ('FOCALIZED_Q_PHOTOMETRY_SETTING', 1, 0xffff, 1),
    'focalized_ui_q_iso_setting': ('FOCALIZED_Q_ISO_SETTING', 1, 0xffff, 1),
    'focalized_ui_q_alternate_style_setting': ('FOCALIZED_Q_ALTERNATE_STYLE_SETTING', 1, 0xffff, 1),
}

# Only the X70 has the digital teleconverter and the WCL-X70 conversion lens.
CONVERSION_FACTS = {
    'focalized_ui_teleconverter_setting': ('FOCALIZED_TELECONVERTER_SETTING', 1, 0xffff, 1),
    'focalized_ui_teleconverter_35_step': ('FOCALIZED_TELECONVERTER_35_STEP', 1, 2**32 - 1, 1),
    'focalized_ui_teleconverter_50_step': ('FOCALIZED_TELECONVERTER_50_STEP', 1, 2**32 - 1, 1),
    'focalized_ui_teleconverter_26_art': ('FOCALIZED_TELECONVERTER_26_ART', 1, 2**32 - 1, 1),
    'focalized_ui_teleconverter_38_art': ('FOCALIZED_TELECONVERTER_38_ART', 1, 2**32 - 1, 1),
    'focalized_ui_teleconverter_35_art': ('FOCALIZED_TELECONVERTER_35_ART', 1, 2**32 - 1, 1),
    'focalized_ui_teleconverter_50_art': ('FOCALIZED_TELECONVERTER_50_ART', 1, 2**32 - 1, 1),
    'focalized_ui_lens_conversion_setting': ('FOCALIZED_LENS_CONVERSION_SETTING', 1, 0xffff, 1),
    'focalized_ui_lens_conversion_wide': ('FOCALIZED_LENS_CONVERSION_WIDE', 1, 2**32 - 1, 1),
    'focalized_ui_lens_conversion_art': ('FOCALIZED_LENS_CONVERSION_ART', 1, 2**32 - 1, 1),
}


X70_INPUT_FACTS = {
    'focalized_ui_input_key_af_ae_lock': ('FOCALIZED_INPUT_KEY_AF_AE_LOCK', 1, 0x2ff, 1),
}


# Focal's own Q screen saves Q's cursor where stock's Quick Menu does.
FOCAL_Q_FACTS = {
    'focalized_ui_quick_menu_position': ('FOCALIZED_SETP_QUICK_MENU_POSITION', 1, 65535, 1),
}


# The Fn assignment sheet's title: stock's chooser title for the button whose
# place is this byte of ov48u_format_state (overlay_palette_choice_label).
FN_TITLE_FACTS = {
    'focalized_ui_fn_title_choice_offset': ('FOCALIZED_FN_TITLE_CHOICE_OFFSET', 1, 2**32 - 1, 1),
}


# Stock's mode follows the app's root by direct call (Focalized_directRootMode):
# the rail handlers' direction word and the SET-UP controller's settled state.
ROOT_MODE_FACTS = {
    'focalized_ui_rail_direction_offset': ('FOCALIZED_RAIL_DIRECTION_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_setup_controller_ready': ('FOCALIZED_SETUP_CONTROLLER_READY', 0, 65535, 1),
}


FOCAL_OWNED_EXR2_FACTS = {
    'focalized_ui_ui_event_fn_hold': ('FOCALIZED_UI_EVENT_FN_HOLD', 1, 2**32 - 1, 1),
    'focalized_ui_fn_request_flags_offset': ('FOCALIZED_FN_REQUEST_FLAGS_OFFSET', 4, 2**32 - 4, 4),
    'focalized_ui_fn_hold_lock_selector': ('FOCALIZED_FN_HOLD_LOCK_SELECTOR', 1, 65535, 1),
    'focalized_ui_focus_grid_x': ('FOCALIZED_FOCUS_GRID_X', 4, 2**32 - 1, 4),
    'focalized_ui_focus_grid_y': ('FOCALIZED_FOCUS_GRID_Y', 4, 2**32 - 1, 4),
    'focalized_ui_fn_cycle_return': ('FOCALIZED_FN_CYCLE_RETURN', 4, 2**32 - 1, 4),
    'focalized_ui_pc_save_origin_offset': ('FOCALIZED_PC_SAVE_ORIGIN_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_pc_save_playback_entry': ('FOCALIZED_PC_SAVE_PLAYBACK_ENTRY', 4, 2**32 - 1, 4),
    'focalized_ui_wlan_function_offset': ('FOCALIZED_WLAN_FUNCTION_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_pc_profiles_pointer': ('FOCALIZED_PC_PROFILES_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_pc_camera_snapshot': ('FOCALIZED_PC_CAMERA_SNAPSHOT', 4, 2**32 - 1, 4),
    'focalized_ui_wps_presentation_address': ('FOCALIZED_WPS_PRESENTATION_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_wireless_peer_pointer': ('FOCALIZED_WIRELESS_PEER_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_wireless_confirm_offset': ('FOCALIZED_WIRELESS_CONFIRM_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_wireless_count_pointer': ('FOCALIZED_WIRELESS_COUNT_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_wireless_count_offset': ('FOCALIZED_WIRELESS_COUNT_OFFSET', 2, 65535, 2),
    'focalized_ui_network_parameters_pointer': ('FOCALIZED_NETWORK_PARAMETERS_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_network_identity_pointer': ('FOCALIZED_NETWORK_IDENTITY_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_network_mac_offset': ('FOCALIZED_NETWORK_MAC_OFFSET', 1, 2**32 - 1, 1),
    'focalized_ui_network_ssid_offset': ('FOCALIZED_NETWORK_SSID_OFFSET', 1, 2**32 - 1, 1),
    'focalized_ui_raw_cursor_role': ('FOCALIZED_RAW_CURSOR_ROLE', 1, 65535, 1),
    'focalized_ui_raw_settings_scene': ('FOCALIZED_RAW_SETTINGS_SCENE', 1, 65535, 1),
    'focalized_ui_raw_update_address': ('FOCALIZED_RAW_UPDATE_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_raw_first_setting': ('FOCALIZED_RAW_FIRST_SETTING', 1, 65535, 1),
    'focalized_ui_raw_edit_buffer_address': ('FOCALIZED_RAW_EDIT_BUFFER_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_rotate_scene': ('FOCALIZED_ROTATE_SCENE', 1, 65535, 1),
    'focalized_ui_rotate_setting': ('FOCALIZED_ROTATE_SETTING', 1, 65535, 1),
    'focalized_ui_crop_open_address': ('FOCALIZED_CROP_OPEN_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_crop_scene': ('FOCALIZED_CROP_SCENE', 1, 65535, 1),
    'focalized_ui_crop_setting': ('FOCALIZED_CROP_SETTING', 1, 65535, 1),
    'focalized_ui_resize_open_address': ('FOCALIZED_RESIZE_OPEN_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_resize_scene': ('FOCALIZED_RESIZE_SCENE', 1, 65535, 1),
    'focalized_ui_resize_setting': ('FOCALIZED_RESIZE_SETTING', 1, 65535, 1),
    'focalized_ui_slide_show_open_address': ('FOCALIZED_SLIDE_SHOW_OPEN_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_slide_show_scene': ('FOCALIZED_SLIDE_SHOW_SCENE', 1, 65535, 1),
    'focalized_ui_slide_show_setting': ('FOCALIZED_SLIDE_SHOW_SETTING', 1, 65535, 1),
    'focalized_ui_print_order_open_address': ('FOCALIZED_PRINT_ORDER_OPEN_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_print_order_scene': ('FOCALIZED_PRINT_ORDER_SCENE', 1, 65535, 1),
    'focalized_ui_print_order_setting': ('FOCALIZED_PRINT_ORDER_SETTING', 1, 65535, 1),
    'focalized_ui_print_order_copies_offset': ('FOCALIZED_PRINT_ORDER_COPIES_OFFSET', 2, 2**32 - 1, 2),
    'focalized_ui_print_order_total_address': ('FOCALIZED_PRINT_ORDER_TOTAL_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_date_search_open_address': ('FOCALIZED_DATE_SEARCH_OPEN_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_date_search_setting': ('FOCALIZED_DATE_SEARCH_SETTING', 1, 65535, 1),
    'focalized_ui_date_search_picker_scene': ('FOCALIZED_DATE_SEARCH_PICKER_SCENE', 1, 65535, 1),
    'focalized_ui_image_search_create_execution': ('FOCALIZED_IMAGE_SEARCH_CREATE_EXECUTION', 1, 65535, 1),
    'focalized_ui_photobook_filter_ready_scene': ('FOCALIZED_PHOTOBOOK_FILTER_READY_SCENE', 1, 65535, 1),
    'focalized_ui_image_search_active_offset': ('FOCALIZED_IMAGE_SEARCH_ACTIVE_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_date_search_active_offset': ('FOCALIZED_DATE_SEARCH_ACTIVE_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_image_search_result_scene': ('FOCALIZED_IMAGE_SEARCH_RESULT_SCENE', 1, 65535, 1),
    'focalized_ui_date_search_grid_pointer': ('FOCALIZED_DATE_SEARCH_GRID_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_date_search_grid_offset': ('FOCALIZED_DATE_SEARCH_GRID_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_photobook_chooser_scene': ('FOCALIZED_PHOTOBOOK_CHOOSER_SCENE', 1, 65535, 1),
    'focalized_ui_photobook_finish_address': ('FOCALIZED_PHOTOBOOK_FINISH_ADDRESS', 4, 2**32 - 1, 4),
    'focalized_ui_photobook_index_offset': ('FOCALIZED_PHOTOBOOK_INDEX_OFFSET', 1, 2**32 - 1, 1),
    'focalized_ui_photobook_select_all_request': ('FOCALIZED_PHOTOBOOK_SELECT_ALL_REQUEST', 4, 2**32 - 1, 4),
    'focalized_ui_photobook_counts_pointer': ('FOCALIZED_PHOTOBOOK_COUNTS_POINTER', 4, 2**32 - 1, 4),
    'focalized_ui_photobook_preview_end': ('FOCALIZED_PHOTOBOOK_PREVIEW_END', 4, 2**32 - 1, 4),
    'focalized_ui_photobook_pending_offset': ('FOCALIZED_PHOTOBOOK_PENDING_OFFSET', 4, 2**32 - 1, 4),
    'focalized_ui_photobook_erase_request': ('FOCALIZED_PHOTOBOOK_ERASE_REQUEST', 4, 2**32 - 1, 4),
}

# live_preview_sound reads words 0, 1 and 3 of the active record snapshot.
# Each field needs stock evidence at its own offset on the selected body.
LIVE_SOUND_FACTS = {
    'focalized_ui_live_beep_call': ('FOCALIZED_LIVE_BEEP_CALL', 1, 255, 1),
    'focalized_ui_live_snapshot_offset': ('FOCALIZED_LIVE_SNAPSHOT_OFFSET', 4, 2**32 - 20, 4),
    'focalized_ui_live_snapshot_setting_offset': ('FOCALIZED_LIVE_SNAPSHOT_SETTING_OFFSET', 8, 2**32 - 16, 4),
    'focalized_ui_live_snapshot_origin_offset': ('FOCALIZED_LIVE_SNAPSHOT_ORIGIN_OFFSET', 16, 2**32 - 8, 4),
}


def body_has_touch_panel(firmware_id):
    """Whether the body's catalog lists a touch control, and the files that say so."""
    catalog = ROOT / 'fujimod/catalog'
    firmware = next((path for path in sorted(catalog.glob('firmware/*/*/firmware.json'))
                     if json.loads(path.read_text()).get('id') == firmware_id), None)
    if firmware is None:
        raise StockInputError(f'{firmware_id}: no catalog firmware for focalized_ui_touch_panel')
    controls = catalog / 'bodies' / json.loads(firmware.read_text())['body_id'] / 'controls.json'
    if not controls.is_file():
        raise StockInputError(f'{firmware_id}: no {controls.relative_to(ROOT)} for focalized_ui_touch_panel')
    kinds = [control.get('behavior', {}).get('kind')
             for control in json.loads(controls.read_text())['controls'].values()
             if isinstance(control, dict) and isinstance(control.get('behavior'), dict)]
    return 'touch' in kinds, (firmware, controls)


def generate(out, firmware_id):
    facts = FACTS.copy()
    if firmware_id == 'x70-110':
        facts.update(CONVERSION_FACTS | X70_INPUT_FACTS)
    if firmware_id in ('x70-110', 'xe2-411', 'xe2s-111'):
        facts.update(FOCAL_Q_FACTS | FN_TITLE_FACTS | ROOT_MODE_FACTS)
    if firmware_id in ('x70-110', 'xe2-411'):
        facts.update(FOCAL_OWNED_EXR2_FACTS)
    path = HERE / 'target-facts' / f'{firmware_id}.json'
    declared = json.loads(path.read_bytes())['facts'] if path.is_file() else {}
    if 'focalized_ui_custom_wb_substate' in declared:
        facts['focalized_ui_custom_wb_substate'] = ('FOCALIZED_CUSTOM_WB_SUBSTATE', 1, 65535, 1)
    if LIVE_SOUND_FACTS.keys() & declared.keys():
        facts.update(LIVE_SOUND_FACTS)
    inputs = generate_target_facts(out, firmware_id, facts_dir=HERE / 'target-facts',
                                   facts=facts,
                                   output=OUTPUT, guard='FOCALIZED_TARGET_FACTS_GENERATED_H',
                                   generator=__file__)
    if 'focalized_ui_live_snapshot_offset' in declared:
        snapshot = declared['focalized_ui_live_snapshot_offset']['value']
        for field, offset in (('setting', 4), ('origin', 12)):
            name = f'focalized_ui_live_snapshot_{field}_offset'
            if declared[name]['value'] != snapshot + offset:
                raise StockInputError(f'{firmware_id}: {name} differs from the active record layout')
    touch, sources = body_has_touch_panel(firmware_id)
    if declared['focalized_ui_touch_panel']['value'] != int(touch):
        raise StockInputError(f'{firmware_id}: focalized_ui_touch_panel differs from the body catalog')
    if (declared['focalized_ui_focal_owned_controllers']['value'] and
            not FOCAL_OWNED_EXR2_FACTS.keys() <= facts.keys()):
        raise StockInputError(f'{firmware_id}: focalized_ui_focal_owned_controllers needs '
                              'the Focal-owned EXR II facts')
    for path in sources:
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    return inputs

if __name__ == '__main__':
    run_generator(generate)
