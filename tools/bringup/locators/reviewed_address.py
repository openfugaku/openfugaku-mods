"""Bind X70 names to addresses a reviewer checked by disassembly on one body.

The generic locators grade some X70 routines `call-site` from calls that other
bodies share, and on the X-T4 2.12 two of those pointed at other functions. A
reviewed address replaces the located one only on the body it was checked on;
the function must still be one indexed main-unit function entry there, and the
row carries the review as evidence. The grade stays `call-site`: a
`sibling-shape` grade needs a reviewed sibling's declaration of the name.
"""



def _playback_film(address, twin, unit='overlay48'):
    """The film test of the playback screens on a body that keeps the photo's film at +0x16c."""
    return dict(overlay_menu_option170_matches_when_not_mode4=dict(
        address=address, unit=unit,
        method=f'manual 2026-12-21: loads +0x16c of the shown photo and has the 42 call sites of X70 0x1a183ec, which pass '
               f'the film codes 5, 3, 7, 6, -1, 8 and 0; {twin:#x} has the X70 bytes, but on this body +0x170 holds '
               f'the dynamic range and its 12 callers pass 100, 200 and 400'))


def _information_off_scenes():
    """The X-E2 and X-E2S routines that draw information-off REC outside P, S, A and M.

    Several have the same masked words, so shape alone cannot order them. The stock
    scene table names each: one 28-byte row per UILIB_SUB_SCR_* scene in name order,
    with the draw routine, at 0x1b43880 on the X70 and 0x1b650c4 here.
    """
    rows = dict(
        ov48b_context2_draw=(0x1b55074, 'SRAUTO'), ov48b_context2_draw_variant2=(0x1b55268, 'SRAUTO'),
        ov48b_context2_draw_variant3=(0x1b5541c, 'SRAUTO'),
        ov48_draw_option_panel_01b00600=(0x1b21eec, 'BOKECONTROL'),
        ov48_draw_option_panel_01b00808=(0x1b220f4, 'BOKECONTROL'),
        ov48_draw_option_panel_01b009cc=(0x1b222b8, 'BOKECONTROL'),
        ov48b_state18_variants_draw_variant3=(0x1b540ac, 'SPFIREWORKS'),
        ov48b_state18_variants_draw_variant4=(0x1b54280, 'SPFIREWORKS'),
        ov48b_state18_variants_draw_variant5=(0x1b54414, 'SPFIREWORKS'),
        ov48b_state31_variants_draw_variant4=(0x1b48818, 'MULTIEXP'),
        ov48b_state31_variants_draw_variant5=(0x1b48a44, 'MULTIEXP'),
        ov48b_state31_variants_draw_variant6=(0x1b48c30, 'MULTIEXP'),
        ov48b_state_switch_variants_draw_variant3=(0x1b51bdc, 'SP'),
        ov48b_state_switch_variants_draw_variant4=(0x1b51e5c, 'SP'),
        ov48b_unconditional_wide_draw=(0x1b5209c, 'SP'))
    return {name: dict(
        address=address, unit='overlay48',
        method=f'manual 2026-12-23: the draw routine of the UILIB_SUB_SCR_RECMODE_{scene}_OSDOFF scenes (the '
               'information-off scene) in the stock scene table, in the row where the X70 table holds this routine; '
               'every word equals the X70 body apart from branch targets and MOVW/MOVT immediates')
        for name, (address, scene) in rows.items()}


def _continuous_review_scenes():
    """The X-E2 and X-E2S routines of IMAGE DISP. CONTINUOUS, from the same scene table."""
    return {name: dict(
        address=address, unit='overlay48',
        method=f'manual 2026-12-24: the draw routine of UILIB_SUB_SCR_{scene} in the stock scene table, in the row '
               'where the X70 table holds this routine; every word equals the X70 body apart from branch targets, '
               'MOVW/MOVT immediates and one layout pointer')
        for name, address, scene in (
            ('ov48b_selection_variants_draw_variant3', 0x1b4b948, 'RECSECPREV_EVF_H'),
            ('ov48b_selection_variants_draw_variant4', 0x1b4ba88, 'RECSECPREV'))}


def _review_planes(path_a, path_b, submit, transition):
    """The routines that put the photo just taken on a display plane, and the clip writer they call."""
    calls = ('manual 2026-12-24: makes the calls of the X70 body in the same order to the byte-identical twins of its '
             'callees, and sits at the same place among its neighbors')
    rows = dict(record_display_buffer_path_A=(path_a, calls), record_display_buffer_path_B=(path_b, calls),
                record_submit_saved_display_buffer=(submit, calls),
                record_apply_display_buffer_transition=(transition, calls),
                display_write_selected_quad=(0x975ab0, 'manual 2026-12-24: the only main-unit function with the X70 '
                                             'body\'s words apart from branch targets and MOVW/MOVT immediates'))
    return {name: dict(address=address, method=method) for name, (address, method) in rows.items()}


TARGETS = {
    'xe2-411': _playback_film(0x1a39414, 0x1a39464) | _information_off_scenes()
        | _continuous_review_scenes() | _review_planes(0x11623dc, 0x1161d44, 0x1162050, 0x1162178),
    'xe2s-111': _playback_film(0x1a39414, 0x1a39464) | _information_off_scenes()
        | _continuous_review_scenes() | _review_planes(0x1171038, 0x11709a0, 0x1170cac, 0x1170dd4),
    'xt10-131': _playback_film(0x1a395ec, 0x1a3963c),
    'x30-103': _playback_film(0x1a4636c, 0x1a463bc, 'overlay47'),
    'x100t-111': _playback_film(0x1a06580, 0x1a065d0) | {
        'kernel_timed_sleep_task': dict(
            address=0x00045f1c, unit='kernel0',
            method='manual 2026-12-09: X70 kernel_timed_sleep_task 0x00045f1c (kernel0) is byte-identical on '
                   'x100t-111 kernel0 0x00045f1c. Both bodies read fff0030c/fff00434 (interrupt-nesting and '
                   'running-task gates, mvn r0,#0x18 early returns), then fff0042c+8/+0x20, spin on '
                   'fff0031c+0xc, check the running-task flag byte at +0xc/+0xe, and call 0x000445cc (the '
                   'timed-sleep queue push at 0x4608c) and 0x00043760 (the wake-count wait at 0x460ac) at '
                   'identical offsets; the 0x400523c4/0x400525a4 task-table literals match too. The kernel0 '
                   'image is byte-identical to X70\'s, so the whole body (0x45f1c-0x460cb) matches word for '
                   'word. kernel_functions.resolve refuses it only because the x70-110 kernel0 unit is not '
                   'indexed in the families index (only main), so the canonical-kernel registration check '
                   'finds 0 indexed source functions.'),
        'ui_apply_available_fsim': dict(
            address=0x90c9a0,
            method='manual 2026-12-09: X70 ui_apply_available_fsim reads FILM_SIM (0x19a) and calls '
                   'ui_input_set_fsim; on the X100T FILM_SIM renumbered to 0x193. The body at 0x90c9a0 reads '
                   '0x193 through setting_has_value_with_flag_3_or_4 -> setting_value_has_flag_3_or_4 -> '
                   'setting_preferred_available_value -> setting_value_is_available and ends in bl 0x9031fc '
                   '(ui_input_set_fsim, $INPUT eModeFsim trace), matching the X70 body shape. The earlier '
                   'call-site guess 0x90ca54 reads 0x195 (FILM_SIM_SELECT_1) and calls ui_input_set_water_proof '
                   '(0x90326c), a different setter; it blocks films/movie -> film_movie_publish_fsim.'),
        'ui_set_record_mode_auto_iso_base': dict(
            address=0x914c84,
            method='manual 2026-12-07: disassembly loads the AUTO ISO base key table 0xabc644 (movw 0xc644; movt 0xab), '
                   'the same table X100T-Progress X100T_AUTO_ISO_NATIVE_TRACE.md traces to ui_apply_setting(0x1ce, row) for '
                   'default sensitivity; sibling twin setters (max 0x914d2c loads 0xabc05c, shutter 0x914dd4 loads 0xabcba0) '
                   'differ only in this immediate, which the call-site grader does not use'),
        'ui_get_record_mode_auto_iso_max': dict(
            address=0x914ccc,
            method='manual 2026-12-07: getter immediately after the base setter 0x914c84; loads the AUTO ISO max key table '
                   '0xabc05c (movw 0xc05c; movt 0xab) and returns the indexed row; X100T-Progress traces max sensitivity to '
                   'getter 0x914ccc / setter 0x914d2c'),
        'ui_set_record_mode_auto_iso_max': dict(
            address=0x914d2c,
            method='manual 2026-12-07: setter loads the AUTO ISO max key table 0xabc05c, the twin of base 0x914c84 (0xabc644); '
                   'the key-table immediate is the only discriminator the call-site grader omits'),
        'ui_get_record_mode_slow_shutter_limit': dict(
            address=0x914d74,
            method='manual 2026-12-07: getter after the max setter 0x914d2c; loads the min-shutter key table 0xabcba0 and '
                   'returns the indexed row; X100T-Progress traces minimum shutter to getter 0x914d74 / setter 0x914dd4'),
        'ui_set_record_mode_slow_shutter_limit': dict(
            address=0x914dd4,
            method='manual 2026-12-07: setter loads the min-shutter key table 0xabcba0, the twin of max 0x914d2c (0xabc05c); '
                   'X100T-Progress X100T_AUTO_ISO_NATIVE_TRACE.md applies the shutter through 0x914dd4 -> live word 0xca27b0'),
        'ui_update_record_release_eligibility': dict(
            address=0x0103ec54,
            method='manual 2026-12-09: X70 0x0103ed58 gates the record-release flag on g_00ca6cf0.unknown_054 '
                   '(0xca6cf0+0x54), the release bits 0x17/0x18/0x1b, and mode==0x1f. The x100t body 0x0103ec54 reads the '
                   'renumbered field 0x00ca2754 (0xca2704+0x50) and matches the X70 callee/immediate set exactly: '
                   'ui_frame_set_field_f758 (bl 0x9071b8), ui_frame_test_bit_ce38 (bl 0x8fe6d4) probed with 0x18/0x17/0x1b, '
                   'the 0x2090000 category-code check (bl 0x8fecc4), dispatch (bl 0x910530), the 0x56 pending-change probe '
                   '(bl 0x909820), and the same mode==0x1f tail with a signed-byte frame_policy return; 16+ paired callers '
                   'pass 0 as ui_record_option_requests does'),
        'record_notify_stage_completion_10': dict(
            address=0x0117c80c,
            method='manual 2026-12-09: X70 record_notify_stage_completion_10 0x0118060c loads the matte-completion '
                   'handles table 0x1824ec8+0x10 (movw 0x4ec8; movt 0x182), null-checks it, then ldr r0,[r3,#0x10]; '
                   'mov r1,#0x10; bl dispatch_send (0x009c2280). The x100t body 0x0117c80c is byte-identical in shape: '
                   'loads 0x1817350+0x10 (movw 0x7350; movt 0x181; 0x01817360), same null-check/ldmiaeq tail, then '
                   'ldr r0,[r3,#0x10]; mov r1,#0x10; bl dispatch_send_notification (0x009c5b38). Only the table base '
                   '(0x1817350 vs 0x1824ec8) and the dispatch callee differ, matching the matte_completion_handles/notify '
                   'relationship already pinned'),
        'ui_save_aspect_input_code': dict(
            address=0x009151a4,
            method='manual 2026-12-09: X70 ui_save_aspect_input_code 0x009122d8 is a two-call leaf: it loads '
                   'ASPECT (0x18f) from 0x00ca6d58, maps it (0x008a1638 = uicom_map_setting_code twin), then '
                   'writes it back (0x008a090c = ui_setting_set_current_profile_value_forward). On the x100t ASPECT '
                   'renumbered to 0x188 (facts.menu_setting_names UI_SETP_ASPECT 392 -> X70 399); the twin 0x009151a4 '
                   'loads 0x188 from 0x00ca2768 (renumbered 00ca2704+0x64), maps it (bl 0x008a1600 = '
                   'uicom_map_setting_code, the 008a1638 twin) and writes it back (bl 0x008a090c, byte-identical). '
                   'Only the setting immediate (0x188 vs 0x18f) and the mapping callee address differ; the call-site '
                   'grader yields no match because the reference reads no single data symbol and the mapped-call '
                   'forwarder has no paired caller making the same direct call.'),
        'query_descriptor_style_enabled': dict(
            address=0x01a0bf88, unit='overlay48',
            method='manual 2026-12-09: X70 0x01a20fc8 is a leaf querying descriptor style: getter 0x01a1461c(0x21), choice '
                   'gate 0x01a1c1f4 (index 0..10), then 0x01a20acc(2 or 3). The x100t body 0x01a0bf88 calls the choice-gate '
                   'twin 0x01a09db4 (reads 0xc9671c+0x50, switch cmp r3,#0xa returning 0..8, mvn r0,#0 default) and the '
                   'descriptor-setting-enabled twin 0x01a0bbe4 (facts 0x01a20acc) with the same 2/3 selector on the same '
                   'index==0 -> 3 branch; 21 x100t state-sprite bodies (0x01b5xxxx-0x01bcxxxx) call it where the X70 state '
                   'sprites call query_descriptor_style_enabled. The getter(0x21)==1 and overlay_parameterf7ec guards are '
                   'folded out, so the leaf only dispatches on the choice index'),
        'calendar_get_state': dict(
            address=0x957548,
            method='manual 2026-12-09: X70 calendar_get_state 0x954d78 returns the calendar_state word 0x00c6fc80 '
                   '(movw 0xfc80 / movt 0xc6; ldr r0,[r3]). The x100t twin 0x957548 returns 0x00c6b488 (movw 0xb488 / '
                   'movt 0xc6; ldr r0,[r3]), byte-identical shape, and x100t calendar_enable 0x957398 / calendar_disable '
                   '0x9573c0 set/clear 0x00c6b488 exactly as X70 calendar_enable 0x954bc8 / calendar_disable 0x954bf0 '
                   'set/clear 0x00c6fc80. Ghidra left the 8-instruction getter unfiled between calendar_write_fields and '
                   'built_in_flash_dispatch_table_event; it is re-bound into the corpus via the ledger symbols.tsv '
                   'curated-extent row (complete 32-byte extent sha256 '
                   '414fb47781bac7fd904dfe9784ec2a1a027233df7ad4be887f3d96654ff44a2c) before this pin.'),
        'overlay_draw_choice_resolution_pixel_footer': dict(
            address=0x019e769c, unit='overlay48',
            method='manual 2026-12-09: X70 keeps the pixel footer inline at 0x19fa73c-0x19fa948 inside '
                   'overlay_draw_choice_resolution_footer (0x19fa6d8, 6-reg prologue stmdb {r4-r7,r11,lr}); x100t outlined '
                   'it as 0x019e769c with the same 6-reg prologue. It reads ov48_ui pointee +0x54 (ea_pixel) and +0x64 '
                   '(aspect), the ui-input-settings offsets shifted -4 from X70 +0x58/+0x68, then the same 3x4 size switch '
                   '(ea_pixel 0/1/2 -> width/height 0xcc0/0x1320, 0x900/0xd80, 0x680/0x9c0 with square variants), the same '
                   '"("/"M)" rodata loads (0x01c7c6b0 / 0x01c7cee4), the same round-scaled-percentage/10 count, and the '
                   'same count resource pair (x100t 0x2e9/0x2ea vs X70 0x32c/0x32d). Single caller 0x019e794c, the weak-grade '
                   'dispatcher twin, BLs it once for setting==0x184 (PIXEL).'),
        's54_decide_s1_hybrid_outcome': dict(
            address=0x124149c,
            method='manual 2026-12-09: X70 s54_decide_s1_hybrid_outcome 0x124acf4 -> x100t 0x124149c. Twin reads hybrid '
                   '(x100t 0x1635170) +0x9c/+0xd0/+0xd2/+0xd8/+0xdc/+0xe0/+0x520 (hybrid_outcome; X70 used +0x528)/+0x660/+0x668 '
                   'and calls s54_read_indexed_buffer_setting (0x124090c) three times with args 0/1/2; called by '
                   's53c_s1_decide_result (x70 0x12330e4 -> x100t 0x122ba24) at the same ordinal.'),
        's54_initialize_s1_pdaf_limits_and_tolerances': dict(
            address=0x1240e28,
            method='manual 2026-12-09: X70 0x1249e78 -> x100t 0x1240e28. Sixteen identical configuration_read_byte calls in '
                   'order (x70 bl 0x9455c0 x16 = x100t bl 0x947d78 x16); called by s53c_s1_begin (x70 0x1232b28 -> x100t '
                   '0x122b3c0) at the same position.'),
        's54_read_indexed_buffer_setting': dict(
            address=0x124090c,
            method='manual 2026-12-09: X70 0x1249938 -> x100t 0x124090c. Single-call leaf reading the indexed cfgdata table '
                   '(movw/movt 0x13cad64, ldr r0,[r3,r2,lsl #2], bl 0x947d78); the decide twin calls it 3x with args 0/1/2.'),
        's54_apply_s1_contrast_measurement': dict(
            address=0x123d200,
            method='manual 2026-12-09: X70 0x124604c -> x100t 0x123d200. Callback target materialized in '
                   's54_publish_s1_sweep_trajectory (x100t 0x123e128 at +0x248: movw r0,#0xd200; movt r0,#0x123), matching the '
                   'X70 movw/movt of 0x124604c at s54_publish_s1_sweep_trajectory+0x248.'),
        's54_capture_s1_pdaf_result': dict(
            address=0x1240d74,
            method='manual 2026-12-09: X70 0x1249a3c -> x100t 0x1240d74. Reads hybrid+0xd8 (sample count, ldrb r3,[r3,#0xd8] '
                   'then cmp r3,#3) and writes the saved-PDAF request area hybrid+0xe0; single-caller leaf.'),
        'paf_task': dict(
            address=0x13342dc,
            method='manual 2026-12-09: X70 paf_task 0x13480a0 -> x100t 0x13342dc. The X70 dispatcher task loop '
                   '(operation_task_requests.c:162) calls operation_dispatch_loader_request (x70 0x1347f5c -> x100t '
                   '0x133417c), paf_initialize_area_buffers (0x13340d4), paf_prepare_extraction (0x133418c), s53c_raw_begin '
                   '(x70 0x12129dc -> x100t 0x120bc00), operation_dispatch_event/flagged_event, dispatch_receive_message and '
                   'dispatch_wait_current_all; x100t 0x13342dc has this exact dispatcher callee set. NOTE: the research twin '
                   'map swapped paf_task and paf_correlate_group; 0x1335dc0 is the correlate worker (see paf_correlate_group).'),
        'paf_correlate_group': dict(
            address=0x1335dc0,
            method='manual 2026-12-09: X70 paf_correlate_group 0x134a20c -> x100t 0x1335dc0. Same ~0x6ef-byte body and callee '
                   'set: paf_interpolate_curve_minimum (0x1335330 x4), operation_combine_values (0x1334b40 x2), '
                   'paf_phase_shift_to_lens_defocus (0x1334b70 x2), paf_average_valid_curves (0x1334a7c x2), paf_validate_line_quality '
                   'twin (0x1335524 x2) and memory_flush_aligned_range; the group-pointer arithmetic is +0x2280+0x20 (0x1335dc0 '
                   'add r5,r5,#0x2280; add r5,r5,#0x20) vs X70 +0x24. NOTE: the research twin map swapped this with paf_task.'),
        'paf_validate_line_quality': dict(
            address=0x1335524,
            method='manual 2026-12-09: X70 0x13496cc -> x100t 0x1335524. Identical 7-arg signature with param_7[0x1e]/[0x21] '
                   'writes; called by the paf_correlate_group twin 0x1335dc0 at the same two sites.'),
        'paf_initialize_area_buffers': dict(
            address=0x13340d4,
            method='manual 2026-12-09: X70 0x1347ddc -> x100t 0x13340d4. Wrapper: add r0,r0,#0x80 then bl 0x01335b88; the '
                   '0xfdfd-fill loop was split out into 0x01335b88 on x100t. Called by the paf_task dispatcher twin '
                   '0x13342dc.'),
        'capture_send_event_3f27': dict(
            address=0x12ea048,
            method='manual 2026-12-09: X70 0x12f7954 -> x100t 0x12ea048. The only x100t main-unit function carrying the '
                   '0x3f27 literal (movw r0,#0x3f27), matching the X70 0x3f27 send.'),
        'operation_dispatch_loader_request': dict(
            address=0x133417c,
            method='manual 2026-12-09: X70 0x1347f5c -> x100t 0x133417c. One-call forwarder: bl interface_forward_loader_request '
                   '(x70 0x9def28 -> x100t 0x9e1e80); called by the paf_task dispatcher twin 0x13342dc.'),
        'ov48b_draw_descriptor_selection': dict(
            address=0x01c2cd64, unit='overlay48',
            method='manual 2026-12-10: X70 ov48b_draw_descriptor_selection 0x01b0c358 (the DRIVE drawer) reads the DRIVE '
                   'setting via 0x01090a1c(1,7,0x268); the x100t twin 0x01c2cd64 reads the same setting renumbered '
                   '0x0108e2b0(1,7,0x248) with the identical nine-category packet/drawer shape (640x480, the '
                   'ff000289/ff000919/ff000039 resource packets and the 0x70-byte stack packet layout). It is the draw '
                   'handler stored in the x100t overlay event-table slot 0x10a (0x1b4557c), where the X70 slot 0xef '
                   '(0x1b43878+(0xef-1)*28+8) stores 0x01b0c358; mod_drive.site_policy relocates the drive-mode draw hook '
                   'to that slot by handler identity.'),
        'update_descriptor_pair_01a4456c': dict(
            address=0x01aae174, unit='overlay48',
            method='manual 2026-12-17: the first of the four calls that end the DRIVE drawer. X70 ov48b_draw_descriptor_selection 0x01b0c358 ends with update_descriptor_pair_01a4456c(-18, 0x53); the x100t drawer 0x01c2cd64 makes the same call at the same place with the same arguments, 0x01aae174(-18, 0x53) (overlay48 corpus 01c2cd64.c, last lines). lib/drive-modes/exr2 render.c repeats the drawer tail by name.'),
        'update_descriptor_pair_01a54698': dict(
            address=0x01adb1d8, unit='overlay48',
            method='manual 2026-12-17: the second of the four calls that end the DRIVE drawer. X70 ov48b_draw_descriptor_selection 0x01b0c358 ends with update_descriptor_pair_01a54698(0x50, 0x10e); the x100t drawer 0x01c2cd64 makes the same call at the same place with the same arguments, 0x01adb1d8(0x50, 0x10e) (overlay48 corpus 01c2cd64.c, last lines). lib/drive-modes/exr2 render.c repeats the drawer tail by name.'),
        'ov48_draw_state_sprites_01a23be8': dict(
            address=0x01a16934, unit='overlay48',
            method='manual 2026-12-17: the third of the four calls that end the DRIVE drawer. X70 ov48b_draw_descriptor_selection 0x01b0c358 ends with ov48_draw_state_sprites_01a23be8(0xf, 0x1e); the x100t drawer 0x01c2cd64 makes the same call at the same place with the same arguments, 0x01a16934(0xf, 0x1e) (overlay48 corpus 01c2cd64.c, last lines). lib/drive-modes/exr2 render.c repeats the drawer tail by name.'),
        'update_descriptor_pair_01a281f8': dict(
            address=0x01a28d7c, unit='overlay48',
            method='manual 2026-12-17: the fourth of the four calls that end the DRIVE drawer. X70 ov48b_draw_descriptor_selection 0x01b0c358 ends with update_descriptor_pair_01a281f8(0x6e, 0); the x100t drawer 0x01c2cd64 makes the same call at the same place with the same arguments, 0x01a28d7c(0x6e, 0) (overlay48 corpus 01c2cd64.c, last lines). lib/drive-modes/exr2 render.c repeats the drawer tail by name.'),
        'display_configure_mode_candidate': dict(
            address=0x0096a468, unit='main',
            method='manual 2026-12-10: X70 0x00967760 -> x100t 0x0096a468. Byte-identical 6-reg prologue (stmdb '
                   'sp!,{r4-r7,r11,lr}; add r11,sp,#0x14; sub sp,sp,#0x8; cpy r5,r0; cpy r6,r1; ldr r4,[r0,#0xc]), then '
                   'bl display_select_source (x70 0x966ccc -> x100t 0x9699bc). The candidate gate reads the seven '
                   'DisplaySelectionInput words against display_configuration_selection (x70 base 0xc6430c -> x100t '
                   '0xc604b0) at the same +0x10/+0x1c/+0x24/+0xc/+0x2c/+0x28/+0x34 offsets, then calls '
                   'hdmi_store_cached_status (x70 0x967538 -> x100t 0x96a240), display_store_configuration (0x966cec -> '
                   '0x9699dc), display_build_hardware_configuration (0x966e48 -> 0x969b38), vglib_api_set_option and '
                   'display_source_differs (0x9671dc -> 0x969d94) at the same ordinals. Body 1484 (x70) vs 1468 (x100t) '
                   'bytes; only the data-root base moved. The call-site grader refused because the gate reads the root '
                   'via movw/movt (0xc604b0) with no single indexed data symbol.'),
        'display_save_context': dict(
            address=0x00963b6c, unit='main',
            method='manual 2026-12-10: X70 0x00961c14 -> x100t 0x00963b6c. Byte-identical 9-reg prologue (stmdb '
                   'sp!,{r4-r9,r11,lr}; add r11,sp,#0x20; sub sp,sp,#0x24; cpy r5,r0; cpy r6,r1; mov r8,#0x58; mul '
                   'r8,r8,r0), loads display_runtime_bank into r7 (x70 0xccbaa0 -> x100t 0xcc6020), ldrb r3,[r4,#0x54], '
                   'zero-fills 0x58 bytes via app_fill_bytes (0x9bf874 -> 0x9c312c), copies the three request words, then '
                   'display_reset_register_bank (0x961b08 -> 0x963a60) and the 0x1a4-stride register bank (x70 0xc651f4 -> '
                   'x100t 0xc61398). Identical 1708-byte body; only the two data bases moved.'),
        'display_build_hardware_configuration': dict(
            address=0x00969b38, unit='main',
            method='manual 2026-12-10: X70 0x00966e48 -> x100t 0x00969b38. 4-reg prologue (stmdb sp!,{r4,r5,r11,lr}; add '
                   'r11,sp,#0xc; cpy r4,r0; cpy r5,r1), four app_fill_bytes zero-fills of the output packet (0x9bf874 -> '
                   '0x9c312c), then the five builder-table base loads (x70 0xafd9fc/0xafd938/0xafd888/0xafdb14/0xafd974 '
                   '-> x100t 0xb00234/0xb00170/0xb000c0/0xb0034c/0xb001ac), each followed by identical rsb/add/ldr/str '
                   'field-load sequences. The route-one transition tail diverges as expected for a non-source body (x100t '
                   'uses cmp/beq + sub/cmp/movls/movhi; x70 uses moveq/streq). 580 vs 604 bytes; only table bases and '
                   'the transition shape differ.'),
    },
    'xt4-212': {
        'dispatch_elapsed_milliseconds': dict(
            address=0x0127ed08,
            method='manual 2026-12-02: X-T3 5.11 0x01135354 twin: xp4_sibling_symbols matches it at masked similarity '
                   '1.0 (one call, 18 of 19 callers alike) but the name is an X70 name, so the sibling row is withheld '
                   'and this pin publishes the same address through the X70 route; its neighbour dispatch_get_milliseconds '
                   '0x0127ed3c keeps the X-T3 0x34 gap'),
        'metadata_begin_compression': dict(
            address=0x0401a204, unit='stream-00ae0274',
            method='manual 2026-12-02: the begin-compression handler of the still JPEG request in overlay bank 2: '
                   'xp4_sibling_units matches it to X-T3 5.11 0x0394e81c (masked similarity 1.0, runner-up 0.13), '
                   'the begin slot xpp_still_begin_slot 0x0401c424 holds its address, and the JPEG descriptor at '
                   'request + 0xa0 was seen at that slot in emulated stills and RAW conversions'),
        'ui_apply_available_iso_and_limits': dict(
            address=0x01155d78,
            method='manual 2026-12-01: body compared with the X-E4 2.01 twin (xe4 0x11754c0) by disassembly; '
                   'it clamps the three auto-ISO settings (movw 0x4ec / 0x4fe / 0x518, the twin\'s 0x4ee / '
                   '0x500 / 0x51a) around the same helper calls; replaces the earlier call-site guess 0x114a4e0, '
                   'which was another apply routine (settings 0x62a / 0x62c / 0x635)'),
        'ui_get_record_mode_auto_iso_base': dict(
            address=0x0115f87c,
            method='manual 2026-12-01: body compared with the X-E4 2.01 twin (xe4 0x11807e0) by disassembly; '
                   'same shape (index table lookup, setp_get), setting numbers shifted by 2; replaces the '
                   'earlier call-site guess 0x1fe8234, a generic setp helper'),
    },
    'xe4-201': {
        'dispatch_current_task': dict(
            address=0x01288634,
            method='manual 2026-12-10: the X70 reference body makes no direct call on this body, so the '
                   'X70 route cannot grade it and the pin publishes the reviewed address. 0x01288634 has '
                   'the X-T3 5.11 0x011341fc four-instruction shape (frame setup, one call, return), 1012 '
                   'direct callers against 1140 on the X-T3, and the known caller twin ui_screen_request_send '
                   '0x020573b0 makes the paired call there; the exact-shape twins at 0x024121ac and '
                   '0x024120ec have 1 and 3 callers and neither sits at a paired call site'),
    },
}


# Names a reviewed sibling declares (not X70 names) whose body the sibling contract refuses
# although the reviewer compared it: the located row keeps a sibling grade and carries the review.
SIBLINGS = {
    'xt4-212': {
        'dispatch_auto_task_wait': dict(
            address=0x0127f4f8, unit='main',
            method='manual 2026-12-02: same body as X-T3 5.11 0x01135b44 (masked similarity 1.0); -1 waits in '
                   'slp_tsk 0x5199c, which consumes the wake count at TCB + 0x104, any other value is a timed '
                   'wait 0x5440c where -0x32 is success; the sibling contract refuses it only on the caller '
                   'check (2 of 5 callers alike)'),
    },
    'xe4-201': {
        'menu_setparam': dict(
            address=0x001f93570, unit='main',
            method='manual 2026-12-10: the same masked shape as X-T3 5.11 0x01d2e128, and its callee '
                   '0x001f934b4 is the entry twin of the X-T3 callee 0x01d2e06c (same nine-register entry, '
                   'frame and argument moves; one table immediate differs). 129 target functions call it '
                   'against 109 on the X-T3; the identical twin 0x021e6470 has 1 caller and a callee that is '
                   'not the X-T3 twin. The sibling contract refuses it only on the shape tie'),
    },
    'xs10-311': {
        'film_curve_select': dict(
            address=0x021399cc, unit='main',
            method='manual 2026-12-21: the twin of the X-Processor 4 film_curve_select that lib/films/picker/xpro3-200-xp4 '
                   'hooks (X-E4 2.01 0x1ff4140, X-Pro3 2.00 0x1f2a714) and of X-T4 2.12 0x208ce34: the same entry '
                   '(push {r4, r5, r11, lr}; add r11, sp, #0xc; r5 = profile, r4 = out), cfg 0xb5 and a second cfg '
                   'flag, then profile +0x59 (film flag) and +0x13a (alternate mode) choose the five halfwords at '
                   'out + 0xda..0xe2, and a tail call to 0x02139900 fills the curves: three channel31 records at '
                   'out, out + 0x3e and out + 0x7c and the segment header at out + 0xba (0x02138a70, through '
                   '0x011c2b04 over the bank at 0x1794614, 0x4c a record). The X-T3 5.11 reference 0x1d7bfac '
                   'inlines that fill, so the sibling contract refuses the name on its calls'),
    },
}


def handles(firmware, name):
    return name in TARGETS.get(firmware, {})


def sibling_pin(firmware, name):
    return SIBLINGS.get(firmware, {}).get(name)


def resolve(resolver, name, reference, address):
    pinned = TARGETS[resolver.target.entry['id']][name]
    unit = pinned.get('unit', 'main')
    hits = resolver.index.find(firmware=resolver.target.entry['id'], unit=unit, address=pinned['address'])
    if unit != 'main' and not hits:
        # The family index holds main-unit functions only; an overlay function is checked against the
        # unit's committed function bounds.
        from ..mod_target import decomp_tools
        bounds = decomp_tools()[1].corpus_functions(resolver.target.entry, unit)
        hits = [dict(key=dict(address=pinned['address'], unit=unit))] if pinned['address'] in bounds else []
    if len(hits) != 1 or hits[0]['key']['address'] != pinned['address']:
        raise ValueError(f'{name}: the reviewed address {pinned["address"]:#x} is not one indexed {unit} function')
    return dict(address=pinned['address'], unit=unit, reference_address=address, kind='function',
                grade='call-site', evidence=dict(method=pinned['method']))
