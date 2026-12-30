/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;
struct menu_node;
struct menu_report;
struct overlay_unit_record;
struct overlay_unit_table;
struct sd_controller_request;

uint32_t tx_queue_receive(void *queue, void *destination, uint32_t wait); /* 0x00084248 */
uint32_t tx_queue_send(void *queue, void *message, uint32_t wait); /* 0x000845bc */
uint32_t tx_thread_create(void *thread, const char *name, void (*entry)(uint32_t), uint32_t input, void *stack, uint32_t stack_size, uint32_t priority, uint32_t preempt_threshold, uint32_t time_slice, uint32_t auto_start); /* 0x000852a8 */
uint32_t tx_thread_delete(void *thread); /* 0x00085498 */
void kernel_task_enable_fp(void); /* 0x00085590 */
uint32_t tx_thread_sleep(uint32_t ticks); /* 0x000863d0 */
uint32_t tx_system_state(void); /* 0x00086658 */
void *tx_thread_identify(void); /* 0x000866a0 */
uint32_t tx_thread_terminate(void *thread); /* 0x00088214 */
unsigned tx_time_get(void); /* 0x000886fc */
uint32_t tx_timer_activate(void *timer); /* 0x00088754 */
uint32_t tx_timer_create(void *timer, const char *name, void (*expiration)(uint32_t), uint32_t input, uint32_t initial_ticks, uint32_t reschedule_ticks, uint32_t auto_activate); /* 0x00088800 */
uint32_t tx_timer_deactivate(void *timer); /* 0x000888f0 */
uint32_t tx_timer_delete(void *timer); /* 0x00088a1c */
uint32_t tx_queue_create_checked(void *queue, const char *name, uint32_t message_words, void *area, uint32_t area_bytes, uint32_t control_bytes); /* 0x0008a028 */
uint32_t tx_queue_delete(void *queue); /* 0x0008a180 */
void _txe_thread_relinquish(void); /* 0x0008ad1c */
int act_tsk(int tskid); /* 0x0008c104 */
int can_act(int tskid); /* 0x0008c2fc */
int can_wup(int tskid); /* 0x0008c390 */
int chg_pri(int tskid, int pri); /* 0x0008c434 */
int32_t cre_tsk(int32_t task_id, const void *creation); /* 0x0008dec0 */
int stock_task_queue_delete(int id); /* 0x0008e3c0 */
int del_tsk(int tskid); /* 0x0008f7e4 */
void stock_task_delete_object(void *task); /* 0x0008fb10 */
int get_pri(int tskid, int* pri); /* 0x00090400 */
int iwup_tsk(int tskid); /* 0x00090c80 */
int frsm_tsk(int tskid); /* 0x00092e18 */
int sus_tsk(int tskid); /* 0x00093e20 */
int ter_tsk(int tskid); /* 0x00094904 */
void *stock_task_object(int id); /* 0x00096cc0 */
void uisys_thread_loop(void *queue); /* 0x00096f70 */
int32_t uisys_post(uint32_t function, uint32_t argument); /* 0x00096fc4 */
int wup_tsk(int tskid); /* 0x00097958 */
int rtos_kernel_task_affinity_get(int id, unsigned int *mask); /* 0x00097aa4 */
int stock_task_set_cores(int id, unsigned int mask); /* 0x00097b58 */
void loader_initialize_and_call_os(uintptr_t argument); /* 0x0009c338 */
int memcmp(const void *a, const void *b, size_t n); /* 0x0009ceb0 */
uint32_t config_map_key(uint32_t key); /* 0x008d6c24 */
uint32_t config_read_byte(uint32_t key); /* 0x008d6d28 */
int sd_card_send_cmd0(uint32_t controller); /* 0x00928d28 */
int sd_card_send_cmd55(uint32_t controller, void *response_buffer, uint32_t argument_low, uint32_t argument_high); /* 0x00928d64 */
int sd_card_send_acmd41(uint32_t controller, void *response_buffer, const uint32_t *argument); /* 0x00928da4 */
uint64_t sd_read_request(uint32_t controller, uint32_t *response, uint32_t command_argument, uint64_t transfer_bytes, uintptr_t buffer, uint32_t transfer_context); /* 0x0092a53c */
uint64_t sd_write_request(uint32_t controller, uint32_t *response, uint32_t command_argument, uint64_t transfer_bytes, uintptr_t buffer, uint32_t transfer_context); /* 0x0092a620 */
void sd_select_lba_request(uint32_t device, void *response, uint64_t buffer_address, uint32_t transfer_sectors, uint64_t transfer_bytes, uint32_t lba, uint32_t ocr_ccs, uint32_t direction); /* 0x0092a704 */
uint32_t sd_wait_controller_completion(uint32_t controller, uint32_t timeout_ticks, uint32_t *completion_status, uint32_t channel); /* 0x0092d5fc */
int sd_controller_execute_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, uint16_t *response); /* 0x0092d784 */
int sd_wait_transfer_event(uint32_t controller, uint32_t timeout_ticks, uint32_t *event_status, uint32_t request_mode); /* 0x0092d974 */
int sd_controller_pio_transfer(uint32_t controller, const struct sd_controller_request *request, uint64_t unused_argument_3, uint16_t *response, uint64_t unused_argument_5, uint64_t bytes_remaining, uint64_t unused_argument_7, uintptr_t buffer_position, uint32_t direction, uint32_t unused_argument_10); /* 0x0092db0c */
uint64_t sd_controller_pio_read_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, void *response, uint32_t unused_argument_5, uint64_t bytes_remaining, uint32_t transfer_context, uintptr_t buffer); /* 0x0092e124 */
uint64_t sd_controller_pio_write_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, void *response, uint32_t unused_argument_5, uint64_t bytes_remaining, uint32_t transfer_context, uintptr_t buffer); /* 0x0092e1fc */
int sd_controller_set_block_count(uint32_t controller, uint32_t block_count); /* 0x0092e688 */
int sd_controller_initialize(uint32_t controller, int32_t *interface_mode); /* 0x0092f0cc */
int sd_controller_issue_request(uint32_t controller, uint32_t request_word); /* 0x0092ff14 */
void sd_controller_read_data_port(uint32_t controller, uint32_t channel, uint8_t *buffer, uint64_t byte_count); /* 0x009305e8 */
void sd_controller_write_data_port(uint32_t controller, uint32_t channel, const uint8_t *buffer, uint64_t byte_count); /* 0x009306b4 */
void sd_controller_write_block_count(uint32_t controller, uint16_t block_count); /* 0x00930fe8 */
uint64_t sd_media_read_blocks(uint32_t device, uint32_t lba, uint32_t sectors, void *buffer); /* 0x0094fac8 */
int media_probe_boot_sector(uint32_t device, uint32_t media_device, uint8_t *sector_buffer); /* 0x009501bc */
extern uint8_t language_text_bank[]; /* 0x00f41000 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x011c2914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x011c299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011c29dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x011c2aec */
int fs_dir_open(const char *path, int *directory); /* 0x011e257c */
int fs_dir_read(int drive, int directory, void *entry); /* 0x011e25fc */
int fs_dir_close(int directory); /* 0x011e26f4 */
int fs_path_mkdir(const char *path); /* 0x011e2714 */
int fs_file_open(const char *path, int mode, int *fd); /* 0x011e2a2c */
int fs_file_read(int fd, unsigned size, void *buffer, unsigned *done); /* 0x011e2b3c */
int fs_file_write(int fd, unsigned size, const void *buffer, unsigned *done); /* 0x011e2b70 */
int fs_file_close(int fd); /* 0x011e2ba4 */
int fs_file_seek(int fd, long long offset, int whence); /* 0x011e2bf8 */
int fs_path_unlink(const char *path); /* 0x011e2c1c */
int stock_file_write(const char *path, const void *buffer, int size, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument); /* 0x011e4980 */
int stock_file_read_async(const char *path, void *buffer, unsigned int size, unsigned long long offset, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument, unsigned long long reserved); /* 0x011e5824 */
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child); /* 0x011f3ccc */
int menu_report_mode_select(void); /* 0x011f44e4 */
void ui_menu_collect_current_report(struct menu_report *report); /* 0x011f4fe4 */
void ui_menu_snapshot_current_report(int index); /* 0x011f514c */
int ui_menu_get_report_result(void); /* 0x011f51dc */
int ui_menu_get_report_field_04(void); /* 0x011f5208 */
int ui_menu_get_report_field_08(void); /* 0x011f5234 */
int ui_menu_get_current_setting_id(void); /* 0x011f5260 */
int uicom_svc_setp2setpsize_pixel(int size); /* 0x011f5c4c */
int uicom_svc_setpsetmax2setp_iso(int value); /* 0x011f6544 */
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x011fa498 */
uint32_t ui_validate_shutter_setting(uint32_t mode, uint32_t id, uint32_t token); /* 0x011fad7c */
const char *ui_name_mode_record(int value); /* 0x01201ef0 */
const char *ui_name_mode_wb_com(int value); /* 0x01202aec */
const char *ui_name_mode_focus(int value); /* 0x01202c78 */
const char *ui_name_mode_contrast(int value); /* 0x0120350c */
const char *ui_name_mode_drange(int value); /* 0x01203a50 */
const char *ui_name_mode_through_exp_prev(int value); /* 0x01204728 */
const char *ui_name_mode_through_wb_prev(int value); /* 0x01204760 */
const char *ui_name_mode_multi_expo(int value); /* 0x01204798 */
const char *ui_name_af_area_pattern(int value); /* 0x01204b44 */
const char *ui_name_mode_disp(int value); /* 0x01206eb0 */
const char *ui_name_mode_lcdevf(int value); /* 0x012072fc */
const char *ui_name_mode_shutter_volume(int value); /* 0x012073cc */
const char *ui_name_mode_colorspace(int value); /* 0x012080d4 */
const char *ui_name_mode_advfilter(int value); /* 0x01208340 */
const char *ui_name_mode_standby(int value); /* 0x01208468 */
const char *ui_name_mode_manner(int value); /* 0x01208500 */
const char *ui_name_mode_mf_assist_peaking_strength(int value); /* 0x012085f8 */
const char *ui_name_mode_quick_init(int value); /* 0x0120873c */
const char *ui_name_mode_eye_sensor(int value); /* 0x01208774 */
const char *ui_name_mode_leq(int value); /* 0x01208868 */
const char *ui_name_mode_lens(int value); /* 0x01208c18 */
const char *ui_name_mode_aperture_ring(int value); /* 0x01208c50 */
const char *ui_name_mode_manual_zoom(int value); /* 0x01208c88 */
const char *ui_name_mode_lens_conv_setting(int value); /* 0x01208d34 */
const char *ui_name_mode_rec_nd_filter(int value); /* 0x01208d80 */
const char *ui_name_mode_lens_dist(int value); /* 0x01208e04 */
const char *ui_name_mode_lens_blurring_kind(int value); /* 0x01208ea0 */
const char *ui_name_mode_lens_ois_mode(int value); /* 0x01208ed8 */
const char *ui_name_mode_media_write(int value); /* 0x01209420 */
const char *ui_name_mode_live_view(int value); /* 0x01209480 */
const char *ui_name_mode_finder_zoom(int value); /* 0x01209574 */
const char *ui_name_ui_red_eye_status(int value); /* 0x01222e24 */
const char *ui_name_ui_rec_status(int value); /* 0x0122342c */
const char *ui_name_ui_ret(int value); /* 0x0122474c */
const char *ui_name_ui_play_red_eye_zoom(int value); /* 0x01226d84 */
const char *ui_name_frame_scene(int value); /* 0x01226e40 */
const char *ui_name_ui_play_pic_search(int value); /* 0x012271c0 */
const char *ui_name_bkup_play_dispmode(int value); /* 0x012272bc */
const char *ui_name_wifi_notify_remote(int value); /* 0x01227d80 */
const char *ui_name_backup_language_id(int value); /* 0x01231548 */
const char *ui_name_err(int value); /* 0x01251470 */
const char *ui_name_ui_setp_kind(int value); /* 0x01255b24 */
const char *ui_name_ui_beep(int value); /* 0x01255bfc */
const char *ui_name_exwifi_cmd(int value); /* 0x01289b98 */
const char *ui_evtid_name(int value); /* 0x012b53cc */
const char *ui_name_key_state(int value); /* 0x012b67dc */
void ui_setting_set_current_profile_value(int setting, int value, int flag); /* 0x0138bae8 */
int ui_setting_get_current_profile_value(int setting, int index); /* 0x013b94bc */
int ui_read_scan_backup(void *buffer, unsigned int index); /* 0x013bf358 */
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind); /* 0x013c9930 */
void ui_report_api_error(const char *message); /* 0x013ccc78 */
int ui_apply_changed_display_selection_commands(void); /* 0x013cd0d4 */
uint32_t movie_shutter_special_mode(void); /* 0x013f64c8 */
uint64_t settings_apply_after_write(uint64_t argument); /* 0x01414c34 */
void ui_aspect_write_back(void); /* 0x01416eb8 */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x0146feb0 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x0147054c */
uint64_t flash_window_address(uint32_t offset); /* 0x014706ac */
int32_t xm5_i2c_read(void *desc, uint32_t nw, const void *wbuf, uint32_t nr, void *rbuf); /* 0x01473594 */
void *xm5_i2c_sel(uint32_t index); /* 0x014736e8 */
int stock_status_lamp_stop(uint32_t channel); /* 0x14beae4 */
int stock_status_lamp_set(uint32_t channel, uint32_t mode, uint32_t on_ms, uint32_t off_ms); /* 0x14bec30 */
int service_create_sampling_task(void); /* 0x014ce4d0 */
int keytimer_worker_start(void); /* 0x014e10e8 */
int hot_shoe_flash_worker_start(void); /* 0x014e3068 */
int built_in_flash_create_service_task(unsigned int context); /* 0x014ead9c */
int built_in_flash_shutdown_request(void); /* 0x014eae90 */
void tracking_task(void *argument); /* 0x015121f0 */
int osd_install_plane(int index, const void *size, void *rows, uint16_t *lengths, int zero, int present); /* 0x0154de8c */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x01556b34 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x0156464c */
int32_t timer_delete_impl(uint32_t handle); /* 0x01564870 */
int language_bank_load(uint32_t lang); /* 0x0156b930 */
void kernel_get_tick(uint32_t *tick); /* 0x0159b7e8 */
int32_t get_time_ms(uint32_t *out); /* 0x0159b850 */
size_t strlen(const char *text); /* 0x0159e4dc */
void memset_words(uint32_t *dst, uint32_t word, uint32_t words); /* 0x0159e890 */
void *memset(void *dst, int value, uint32_t count); /* 0x0159e8b0 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x0159f494 */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x0159f914 */
void event_log_mark(uint32_t code); /* 0x015aa3e0 */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x015aa554 */
int overlay_unit_wait_loaded(unsigned int unit, int timeout); /* 0x015aceac */
int elfloader_initialize(void); /* 0x015ad540 */
struct overlay_unit_table *overlay_unit_table(void); /* 0x015ae1dc */
struct overlay_unit_record *overlay_unit_record(unsigned int unit); /* 0x015ae1e8 */
void cpu_exception_report(unsigned int context,unsigned int value); /* 0x015ae36c */
int dispatch_device_notification(const void *packet); /* 0x015af8b8 */
uint32_t movie_shutter_token_to_fine(uint32_t token); /* 0x015b1f54 */
uint32_t xm5_get_video_width(uint32_t pixel, uint32_t kind); /* 0x015bbd08 */
uint32_t xm5_get_video_height(uint32_t pixel, uint32_t kind); /* 0x015bbddc */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x01606690 */
void af_lens_table_initialize(int32_t); /* 0x0160ebd8 */
void graphics_service_payload_messages(void); /* 0x016b9348 */
void* runtime_get_reentrancy(void); /* 0x016bcb28 */
void *malloc(size_t size); /* 0x016bcb38 */
void free(void *block); /* 0x016bcb48 */
extern uint8_t *volatile finder_state_ptr; /* 0x02315ba0 */
extern const volatile uint32_t osd_menu_active; /* 0x0249a2f8 */
extern uint8_t *volatile gui_state_ptr; /* 0x0249af20 */
extern uint8_t ui_settings_bank0[0x127dc]; /* 0x0278d198 */
extern uint8_t ui_settings_bank1[0x127dc]; /* 0x0279f974 */
extern volatile uint32_t ui_input_eaPixel; /* 0x027f7a20 */
extern volatile uint32_t ui_input_eAspect; /* 0x027f7a2c */
extern const volatile uint32_t osd_ui_mode; /* 0x0283bcd8 */
void menu_report_mode_query(void); /* 0x02bd560c */
unsigned int menu_tree_count_children(int kind, const struct menu_node *node, const int *flags); /* 0x02be19f8 */
unsigned int menu_cursor_count_children(int kind); /* 0x02be1a9c */
int ui_menu_find_visible_child_index(int key, const struct menu_node *node, const int *flags, int skip_hidden); /* 0x02be1ac0 */
int menu_cursor_row_for_key(int key, int skip_hidden); /* 0x02be1bd0 */
void menu_cursor_save_selection(int id); /* 0x02be1bf8 */
int ui_menu_cursor_move_by_page(unsigned int event, int report_option, unsigned int row_count); /* 0x02be261c */
int menu_cursor_handle_selection(int key, int arg, int value, int kind, int count, int extra); /* 0x02be2a84 */
int menu_cursor_dispatch_event(int key, int arg, int count, int extra); /* 0x02be2dd4 */
int ui_menu_rebuild_visible_rows(int first, int event, int arg, int direction); /* 0x02be33f8 */
int menu_cursor_change_level(int key, int level, int arg, int code, int count); /* 0x02be37fc */
int ui_dps_abort_job(void); /* 0x02c22ec8 */
int ui_dps_continue_job(void); /* 0x02c23074 */
int ui_playback_dps_deinit(void); /* 0x02c23108 */
int ui_ptp_deinit(void); /* 0x02c2319c */
int ui_state_000a_event_0_state_0_00f8a84c(void); /* 0x02c2322c */
int ui_playback_dps_init(void); /* 0x02c23320 */
int ui_dps_start_job(void); /* 0x02c2340c */
int ui_state_000e_event_0_state_0_00f8aac4(void); /* 0x02c234a0 */
int ui_state_0022_event_9_state_0_00f8f450(void); /* 0x02c28874 */
int ui_machine_23_action_5(void); /* 0x02c2d488 */
int ui_setup_display_entry(void); /* 0x02c335e8 */
int ui_state_0046_event_0_state_0_00f984e8(void); /* 0x02c33858 */
int ui_state_004c_event_0_state_0_00f98660(void); /* 0x02c33a8c */
int ui_update_deinit_action(void); /* 0x02c3413c */
int ui_state_0054_event_0_state_0_00f98ab4(void); /* 0x02c341e8 */
int ui_update_start_action(void); /* 0x02c34344 */
int ui_update_write_action(void); /* 0x02c343d4 */
int ui_vendor_deinit_action(void); /* 0x02c345a0 */
int ui_vendor_init_action(void); /* 0x02c34638 */
int playback_histogram_request(void); /* 0x02d560c4 */
int record_dust_reduction_setup(void); /* 0x02d5f3b8 */
int record_dust_reduction_power_on(void); /* 0x02d5f44c */
void ui_system_initialize(void); /* 0x02da5008 */
int ui_system_format_action(void); /* 0x02da513c */
int ui_sys_dsc_sleep(void); /* 0x02da52b8 */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02da6c94 */
int ui_sys_stop_timer(int handle); /* 0x02da6d74 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02da7efc */
int ui_sys_background(int value); /* 0x02da807c */
void auto_power_off_timer_update(void); /* 0x02da83e4 */
int ui_sys_chroma(int channel, int chroma); /* 0x02dab660 */
void ui_enqueue_execution_command(int id, int argument1, int argument2, int argument3, int argument4, int machine_id, int event, int pending); /* 0x02dbabdc */
void ui_apply_s1(uint32_t message); /* 0x02deb684 */
int ui_update_playback_copy_count(int action); /* 0x02e13854 */
void ui_playback_update_candidate(void); /* 0x02e16a34 */
int ui_playback_star_append_candidate(void); /* 0x02e19d68 */
int ui_state_00ca_event_00_state_0_01013fcc_helper_2(void); /* 0x02e19e54 */
int ui_playback_face_still(void); /* 0x02e19fa0 */
int ui_playback_redeye(int image); /* 0x02e1a358 */
int ui_wifi_deinit_candidate(void); /* 0x02e251b0 */
int ui_submit_playback_carrier_request(void); /* 0x02e25230 */
int ui_wifi_disconnect_candidate(void); /* 0x02e25480 */
int ui_change_wireless_record_mode(void); /* 0x02e25500 */
int ui_wifi_send(void); /* 0x02e2558c */
int ui_wifi_send_candidate(void); /* 0x02e25690 */
int ui_wifi_start_viewer_candidate(void); /* 0x02e257bc */
int ui_wifi_get_gps(void); /* 0x02e25898 */
int ui_abort_wireless_record_session(void); /* 0x02e25918 */
int ui_wifi_suspend(void); /* 0x02e25984 */
int ui_wifi_resume(void); /* 0x02e25a04 */
int ui_wifi_ap_scan(void); /* 0x02e25a84 */
int ui_wifi_ap_join_candidate(void); /* 0x02e25b04 */
int ui_search_wireless_record_peers(void); /* 0x02e25ca4 */
int ui_wifi_pc_register_candidate(void); /* 0x02e25d4c */
int ui_start_wireless_wps_request(void); /* 0x02e25e30 */
int ui_wifi_pc_backup_start(void); /* 0x02e25eec */
int ui_read_wireless_backup_request(void); /* 0x02e25f9c */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x02e261a0 */
int ui_wifi_delete_backup(void); /* 0x02e29544 */
void ui_exwifi_init(int request); /* 0x02e296f8 */
int ui_wifi_notify_request(int event,int value); /* 0x02e29ef0 */
int ui_power_off_wireless_record_key(void); /* 0x02e29fcc */
int ui_initialize_wireless_record_session(void); /* 0x02e2a06c */
int ui_initialize_instax_record_session(void); /* 0x02e2bd24 */
int ui_wifi_instax_deinit_candidate(void); /* 0x02e2be30 */
int ui_join_instax_record_session(void); /* 0x02e2beb0 */
int ui_wifi_instax_send(void); /* 0x02e2c014 */
int ui_abort_instax_record_session(void); /* 0x02e2c0e8 */
int ui_avout_dispatch(int *request); /* 0x02e39820 */
void ui_sys_bodytube(void); /* 0x02e3a4c8 */
void ui_sys_bodytube_with_parameters(int request, int value); /* 0x02e3a624 */
void ui_sys_avout_entry(void); /* 0x02e3ac00 */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x02e3b69c */
int ui_sys_lens_power_candidate(int request); /* 0x02e3c39c */
int ui_sys_lens_data(void); /* 0x02e3c478 */
int ui_sys_lens_key(void); /* 0x02e3c548 */
void ui_trace_record_operation_status(int index); /* 0x02e3d474 */
void ui_normalize_and_trace_return_status(int *request); /* 0x02e3d558 */
void ui_shutter_menu_refresh(void); /* 0x02e44ec0 */
void ui_update_selected_menu_snapshot(int event); /* 0x02e6502c */
int menu_rebuild_selected_key(int mode, int action, int index, int setting); /* 0x02eb4620 */
void ui_menu_update_input_state(int key, int arg, int code, int id); /* 0x02eb64ac */
void ui_render_configuration_byte_editor(int initialize); /* 0x02eb6f78 */
int ui_request_playback_yc(int unused, int first, int second); /* 0x02eb72e4 */
void ui_draw_custom_white_balance(int initialize); /* 0x02eb73a4 */
int32_t xm5_file_write_sync(char *path, uint32_t mode, const void *buf, uint32_t len); /* 0x02eb89ac */
void ui_flush_debug_log(void); /* 0x02eb8b08 */
void sdhost_submit_request(uint32_t request_code, void *buffer, uint32_t byte_count, uint32_t controller, uint32_t request_mode); /* 0x02ebe9d0 */
int file_scan_update_discovery(unsigned int source,const char *name,unsigned int kind); /* 0x02edb758 */
int ptp_print_configure_service(char *output); /* 0x02ee1d54 */
int ptp_print_start_job(char *output); /* 0x02ee1f78 */
int ptp_print_abort_job(char *output, int cancel_immediately); /* 0x02ee2180 */
void ptp_transfer_service(void); /* 0x02ee2318 */
int ptp_print_file_id(char *output,int file_id); /* 0x02ee2974 */
int ptp_read_device_status(void); /* 0x02ee35e4 */
void ptp_read_job_status(void); /* 0x02ee3850 */
void ptp_process_dps_request(void); /* 0x02ee38c8 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x02ee4360 */
void service_network_connection_callback(unsigned int result); /* 0x02f49648 */
int service_network_wps_command(const unsigned short *keys); /* 0x02f49d30 */
int service_network_station_command(const unsigned short *keys); /* 0x02f4a200 */
int memory_event_complete_transition(void); /* 0x02f87840 */
int multiple_display_finish_copy(void); /* 0x02f92c08 */
int multiple_display_finish_exposure(void); /* 0x02f92d68 */
int multiple_transition_finish_request(void); /* 0x02f938f0 */
void record_store_current_message(void); /* 0x02fa0394 */
void record_remove_oldest_stored_message(unsigned int id,unsigned int sub); /* 0x02fa1510 */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x02fa3f28 */
int record_find_parameter_task(const char *task); /* 0x02fa3fd4 */
int record_route_saved_frame_notification(int notification,int argument); /* 0x02fb4a60 */
int record_start_single_memory_capture(void); /* 0x02fc75a0 */
int record_analyze_memory_stream_message(void); /* 0x02fc7b58 */
void record_set_memory_action_27(void); /* 0x02fc830c */
int record_route_memory_message(int notification,int argument); /* 0x02fc897c */
void record_enable_memory_capture_action(void); /* 0x02fca518 */
void record_import_memory_frame_payloads(void); /* 0x02fcb23c */
int still_jpeg_encode_start(void *context, const uint8_t *params, const uint8_t *descriptor, void *arg3, uint32_t *status, void *arg5); /* 0x02fdc688 */
uint64_t still_exif_build(void *shot, const uint8_t *info, uint8_t *output, uint64_t extra); /* 0x02fe63b8 */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x03012640 */
void record_current_start_display_operation(void); /* 0x0301f58c */
void saclac_debug_state_trace(void); /* 0x0302fae4 */
void record_current_clone_id_error(int index); /* 0x0302fe90 */
void record_current_frame_id_error(int index); /* 0x030304ac */
void record_current_check_encoded_markers(unsigned int index, unsigned int plane); /* 0x03030928 */
void record_current_system_error(int error); /* 0x03030ea8 */
void record_current_report_unknown_error(void); /* 0x03031058 */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x03044da8 */
int still_compress(void *context, int primary, int secondary); /* 0x0305297c */
int still_exif_head(void *context, unsigned int image, unsigned int sub); /* 0x03053190 */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x03063f78 */
int dcfu_report_usb_status(int status); /* 0x030a2d68 */
uint32_t usb_vbus_change_handler(void); /* 0x030a3a1c */
void dcfu_notify_system_mujin(int status); /* 0x030a48e8 */
int console_command_not_found(int argument_count, const char *const *arguments); /* 0x030b3f74 */
int console_command_parse_error(void); /* 0x030b3fb0 */
int console_command_hello(void); /* 0x030b4978 */
int console_command_key(int argument_count, const char *const *arguments); /* 0x030b4a34 */
unsigned int linux_active_query(void); /* 0x030ef390 */
void processing_parameters_build(void *out, const void *context); /* 0x03132398 */
int still_nr_group1(void *context, void *out); /* 0x03143650 */
unsigned int s54u_update_selection_static_status(int handle,int advance); /* 0x0323eb10 */
void s54u_draw_scene_selection(unsigned int selection,unsigned int flags); /* 0x03240dd4 */
void adjustment_adapt_output_query_classification(const unsigned char *pixels,const unsigned char *edges,int crop_mode,int rotation, const short *values,const short *column_edges,const short *row_edges,int accumulate_values,int region_count,const void *regions,int reset,int *category); /* 0x032b36d0 */
unsigned int adjustment_cluster_output_grid(const unsigned char *pixels, int columns, int rows, unsigned short *labels); /* 0x032b5bb0 */
void control_report_comparison_status(void); /* 0x0331807c */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x03372b30 */
struct AfResultRecord *af_result_current(void); /* 0x03374f04 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x033764fc */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x03376554 */
uint16_t af_result_ring_counter(void); /* 0x0337b4cc */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x0337b4d8 */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x0337b828 */
void report_redeye_unexpected_error(void); /* 0x033a4ab4 */
void run_redeye_task(void); /* 0x033a4ae8 */
extern const uint32_t still_nr_normal_keys[9]; /* 0x0366b810 */
uint64_t gui_setting_value(uint32_t id); /* 0x05ab194c */
uint8_t *gui_draw_object_init(uint8_t *obj, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f); /* 0x05ab5fe4 */
void finder_bright_frame_box(uint32_t id, uint32_t finder, uint32_t flag, int32_t box[6]); /* 0x05abd38c */
uint32_t gui_layout_convert_x(uint32_t pixels); /* 0x05ac808c */
uint32_t gui_layout_convert_y(uint32_t pixels); /* 0x05ac80d8 */
uint32_t finder_grid_gate_a(void); /* 0x05ad676c */
uint32_t finder_grid_gate_b(uint32_t zero); /* 0x05ad78fc */
void finder_grid_draw_canvas(int32_t x, int32_t y_minus_1b, uint64_t arg2); /* 0x05d71b54 */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x05e97060 */
extern uint8_t finder_grid_line_objects[0x4e0]; /* 0x06200310 */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits, void *state, void *out); /* 0x0635cab8 */
void boot_setup_initialize(void); /* 0xff800088 */
int setup_bank_c9_update(uint32_t index, uint32_t mask, uint32_t set); /* 0xff800478 */
int setup_bank_c3_update(uint32_t index, uint32_t mask, uint32_t set); /* 0xff800744 */
void setup_wait_busy_clear(uint32_t base); /* 0xff800840 */
int setup_ddr_initialize(uint32_t *unused_status); /* 0xff800b60 */
void setup_dma_initialize(void); /* 0xff80e064 */
int setup_dma_wait_and_enable(uint32_t channel); /* 0xff80e14c */
int setup_dma_query(uint32_t channel, void *status); /* 0xff80e248 */
uint32_t setup_flash_jedec_index(uint32_t jedec_id); /* 0xff80ed00 */
void setup_flash_initialize(const uint32_t *configuration, uint32_t *result); /* 0xff80fac4 */

#endif /* FM_AARCH64_API_GENERATED_H */
