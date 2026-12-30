/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;
struct configuration_message;
struct menu_node;
struct menu_report;
struct ov48b_resource_record;
struct overlay_unit_record;
struct overlay_unit_table;
struct x70_menu_node;

uint32_t tx_queue_receive(void *queue, void *destination, uint32_t wait); /* 0x00043240 */
uint32_t tx_queue_send(void *queue, void *message, uint32_t wait); /* 0x000435b4 */
uint32_t tx_thread_create(void *thread, const char *name, void (*entry)(uint32_t), uint32_t input, void *stack, uint32_t stack_size, uint32_t priority, uint32_t preempt_threshold, uint32_t time_slice, uint32_t auto_start); /* 0x000442a0 */
uint32_t tx_thread_delete(void *thread); /* 0x00044490 */
void kernel_task_enable_fp(void); /* 0x00044588 */
uint32_t tx_thread_sleep(uint32_t ticks); /* 0x000453c8 */
uint32_t tx_system_state(void); /* 0x00045650 */
void *tx_thread_identify(void); /* 0x00045698 */
uint32_t tx_thread_terminate(void *thread); /* 0x0004720c */
unsigned tx_time_get(void); /* 0x000476f4 */
uint32_t tx_timer_activate(void *timer); /* 0x0004774c */
uint32_t tx_timer_create(void *timer, const char *name, void (*expiration)(uint32_t), uint32_t input, uint32_t initial_ticks, uint32_t reschedule_ticks, uint32_t auto_activate); /* 0x000477f8 */
uint32_t tx_timer_deactivate(void *timer); /* 0x000478e8 */
uint32_t tx_timer_delete(void *timer); /* 0x00047a14 */
uint32_t tx_queue_create_checked(void *queue, const char *name, uint32_t message_words, void *area, uint32_t area_bytes, uint32_t control_bytes); /* 0x00049020 */
uint32_t tx_queue_delete(void *queue); /* 0x00049178 */
int act_tsk(int tskid); /* 0x0004b0fc */
int can_act(int tskid); /* 0x0004b2f4 */
int can_wup(int tskid); /* 0x0004b388 */
int chg_pri(int tskid, int pri); /* 0x0004b42c */
int32_t cre_tsk(int32_t task_id, const void *creation); /* 0x0004ceb8 */
int del_tsk(int tskid); /* 0x0004e7dc */
void task_exit_cleanup(void *thread); /* 0x0004eb08 */
int rsm_tsk(int tskid); /* 0x0004ec4c */
int get_pri(int tskid, int* pri); /* 0x0004f3f8 */
int iact_tsk(int tskid); /* 0x0004f5b8 */
int irel_wai(int tskid); /* 0x0004f918 */
int iwup_tsk(int tskid); /* 0x0004fc78 */
int rel_wai(int tskid); /* 0x00051a8c */
int frsm_tsk(int tskid); /* 0x00051e10 */
int sta_tsk(int tskid, long stacd); /* 0x00052bf4 */
int sus_tsk(int tskid); /* 0x00052e18 */
int ter_tsk(int tskid); /* 0x000538fc */
void *stock_task_object(int id); /* 0x00055cb8 */
void uisys_thread_loop(void *queue); /* 0x00055f68 */
int32_t uisys_post(uint32_t function, uint32_t argument); /* 0x00055fbc */
int uisys_thread_create(void); /* 0x00055ff0 */
int wup_tsk(int tskid); /* 0x00056950 */
int memcmp(const void *a, const void *b, size_t n); /* 0x0005be70 */
extern unsigned char ui_action_thread[0x230]; /* 0x00074490 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x01422914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x0142299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x014229dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x01422aec */
int32_t libfuji_fs_open(uint32_t volume, const char *path, uint32_t flags, uint32_t attributes, int32_t *handle); /* 0x014411f4 */
int32_t libfuji_fs_read(int32_t handle, uint32_t size, void *buffer, uint32_t *transferred); /* 0x014413f4 */
int32_t libfuji_fs_write(int32_t handle, uint32_t size, const void *buffer, uint32_t *transferred); /* 0x01441498 */
int32_t libfuji_fs_seek(int32_t handle, int64_t offset, uint32_t whence, uint64_t *position); /* 0x0144153c */
int libfuji_path_volume(const char *path, int *volume); /* 0x014422a8 */
int fs_dir_open(const char *path, int *directory); /* 0x01442580 */
int fs_dir_read(int drive, int directory, void *entry); /* 0x01442600 */
int fs_dir_close(int directory); /* 0x014426f8 */
int fs_path_mkdir(const char *path); /* 0x01442718 */
int fs_file_open(const char *path, int mode, int *fd); /* 0x01442a30 */
int fs_file_read(int fd, unsigned size, void *buffer, unsigned *done); /* 0x01442b40 */
int fs_file_write(int fd, unsigned size, const void *buffer, unsigned *done); /* 0x01442b74 */
int fs_file_close(int fd); /* 0x01442ba8 */
int fs_file_seek(int fd, long long offset, int whence); /* 0x01442bfc */
int fs_path_unlink(const char *path); /* 0x01442c20 */
int fs_path_rename(const char *from, const char *to); /* 0x01442c84 */
void ui_setting_set_current_profile_value_forward(int setting, int value, int flag); /* 0x014535c4 */
int ui_setting_get_current_profile_value_forward(int setting, int index); /* 0x014535ec */
int ui_setting_get_current_profile_default_forward(int setting); /* 0x01453600 */
int menu_report_mode_select(void); /* 0x014543c4 */
uint64_t ui_setting_kind_cache_reset(unsigned kind, int mode); /* 0x0145463c */
int fuji_native_menu_active(void); /* 0x01454a00 */
void ui_menu_collect_current_report(struct menu_report *report); /* 0x01454e90 */
void ui_menu_snapshot_current_report(int index); /* 0x01454ff8 */
int ui_menu_get_report_result(void); /* 0x01455088 */
int ui_menu_get_report_field_04(void); /* 0x014550b4 */
int ui_menu_get_report_field_08(void); /* 0x014550e0 */
int ui_menu_get_current_setting_id(void); /* 0x0145510c */
int uicom_map_setting_code(unsigned int setting, int value, int mode, int kind); /* 0x01455930 */
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x01459eb0 */
uint32_t ui_validate_shutter_setting(uint32_t mode, uint32_t id, uint32_t token); /* 0x0145a65c */
const char *ui_name_mode_record(int value); /* 0x01461984 */
const char *ui_name_mode_wb_com(int value); /* 0x01462580 */
const char *ui_name_mode_focus(int value); /* 0x0146270c */
const char *ui_name_mode_drange(int value); /* 0x01463444 */
const char *ui_name_mode_multi_expo(int value); /* 0x014641c4 */
const char *ui_name_mode_contrast(int value); /* 0x01464384 */
const char *ui_name_mode_disp(int value); /* 0x014666c0 */
const char *ui_name_mode_lcdevf(int value); /* 0x01466b0c */
const char *ui_name_mode_shutter_volume(int value); /* 0x01466bdc */
const char *ui_name_bkup_play_dispmode(int value); /* 0x01466fe0 */
const char *ui_name_mode_lens(int value); /* 0x014678f4 */
const char *ui_name_mode_through_exp_prev(int value); /* 0x01467a20 */
const char *ui_name_mode_advfilter(int value); /* 0x01467b14 */
const char *ui_name_mode_standby(int value); /* 0x01467c3c */
const char *ui_name_mode_mf_assist_peaking_strength(int value); /* 0x01467db8 */
const char *ui_name_mode_manner(int value); /* 0x01467efc */
const char *ui_name_mode_eye_sensor(int value); /* 0x01467f34 */
const char *ui_name_mode_leq(int value); /* 0x01468028 */
const char *ui_name_mode_lens_conv_setting(int value); /* 0x01468364 */
const char *ui_name_mode_rec_nd_filter(int value); /* 0x014683b0 */
const char *ui_name_mode_lens_dist(int value); /* 0x01468434 */
const char *ui_name_mode_finder_zoom(int value); /* 0x01468ba4 */
const char *ui_name_ui_red_eye_status(int value); /* 0x01481300 */
const char *ui_name_ui_rec_status(int value); /* 0x0148191c */
const char *ui_name_ui_ret(int value); /* 0x01482c14 */
const char *ui_name_wifi_notify_remote(int value); /* 0x01485f5c */
const char *ui_name_err(int value); /* 0x014ae658 */
const char *ui_name_ui_beep(int value); /* 0x014b25c4 */
const char *ui_name_key_state(int value); /* 0x014f79ac */
int ui_profile_setting_write(int setting_id, int value, int index, int sub); /* 0x0150532c */
void ui_setting_set_current_profile_value(int setting, int value, int flag); /* 0x015c8cb0 */
int ui_profile_setting_read(int setting_id, int image_index, int use_default, int custom_index); /* 0x015c8db8 */
int ui_setting_get_current_profile_value(int setting, int index); /* 0x015f51bc */
int ui_read_scan_backup(void *buffer, unsigned int index); /* 0x015faae0 */
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind); /* 0x01604da0 */
struct x70_menu_node *menu_registry_lookup(int id); /* 0x01605078 */
int ui_key_flag_is_set(uint32_t key); /* 0x01606d44 */
int fuji_transaction_pending(uint32_t request); /* 0x01607690 */
void ui_report_api_error(const char *text); /* 0x01608354 */
int ui_send_event(unsigned int key, int arg); /* 0x01608428 */
int ui_send_event_payload(unsigned int key, int arg, const void *payload); /* 0x01608620 */
void ui_commit_pending_frame_mode(void); /* 0x016278b8 */
int ui_event_gate(void); /* 0x0162b1cc */
uint32_t movie_shutter_special_mode(void); /* 0x01630ad0 */
void ui_input_refresh_flash_inputs(uint32_t mode); /* 0x016370f0 */
void ui_input_apply_shutter_type(uint32_t mode); /* 0x0163b48c */
void ui_input_refresh_shutter_volume(uint32_t mode); /* 0x0163b748 */
void ui_input_apply_af_assist_led_mode(uint32_t mode); /* 0x0163b7c8 */
void ui_input_apply_manner_mode(uint32_t mode); /* 0x0163c79c */
uint64_t settings_apply_after_write(uint64_t argument); /* 0x0164dddc */
void movie_shutter_set_fine(uint32_t value, uint32_t mode, uint32_t selector); /* 0x01654950 */
uint32_t movie_shutter_token_offset(void); /* 0x016549f8 */
uint32_t movie_shutter_set_coarse(uint32_t token, uint32_t mode, uint32_t selector); /* 0x01654b84 */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x016a44b4 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x016a4b50 */
uint64_t flash_window_address(uint32_t offset); /* 0x016a4cb0 */
void *xm5_i2c_sel(uint32_t index); /* 0x016a7d20 */
int stock_status_lamp_stop(uint32_t channel); /* 0x016f31a4 */
int stock_status_lamp_set(uint32_t channel, uint32_t mode, uint32_t on_ms, uint32_t off_ms); /* 0x016f32f0 */
void battery_capacity_refresh(void); /* 0x016f5e80 */
void lens_command_send(const uint8_t *record, void (*completion)(uint64_t, const uint16_t *)); /* 0x017045b4 */
int ui_scanner_set_key_repeat(uint32_t physical_key, int delay_ms, int interval_ms); /* 0x0172bc44 */
int built_in_flash_create_service_task(unsigned int context); /* 0x01738c54 */
int built_in_flash_shutdown_request(void); /* 0x01738d64 */
void uilib_present_lock(void); /* 0x017a3c54 */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x017a67a8 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x017b5984 */
int32_t timer_delete_impl(uint32_t handle); /* 0x017b5ba8 */
uint32_t config_map_key(uint32_t key); /* 0x017ba934 */
uint32_t config_read_byte(uint32_t key); /* 0x017ba9c0 */
int read_config_signed_byte_alt(uint32_t key); /* 0x017bad48 */
uint8_t *config_data_pointer(uint32_t key); /* 0x017bad78 */
int flashloader_action0(void); /* 0x017bb9ec */
int settings_record_load(void); /* 0x017c3198 */
int dispatch_current_task(void); /* 0x017ee0a8 */
int fc_graphics_lock(unsigned lock, int wait); /* 0x017ee864 */
int dispatch_send_message(unsigned int channel, const struct configuration_message *message); /* 0x017eecb8 */
int dispatch_poll_message(unsigned int channel, struct configuration_message *output); /* 0x017eee3c */
int dispatch_receive_message(unsigned int channel, struct configuration_message *output, unsigned int timeout); /* 0x017eeee8 */
void kernel_get_tick(uint32_t *tick); /* 0x017ef20c */
int32_t get_time_ms(uint32_t *out); /* 0x017ef274 */
size_t strlen(const char *text); /* 0x017f1ee4 */
void app_copy_bytes(void *destination, const void *source, size_t length); /* 0x017f20c8 */
void *memcpy(void *destination, const void *source, size_t n); /* 0x017f20c8 */
void memset_words(uint32_t *dst, uint32_t word, uint32_t words); /* 0x017f2298 */
void *memset(void *destination, int value, size_t n); /* 0x017f22b8 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x017f2e9c */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x017f331c */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x017fdf38 */
int overlay_unit_wait_loaded(unsigned int unit, int timeout); /* 0x0180074c */
int overlay_unit_run_when_loaded(unsigned int unit, void (*fn)(void)); /* 0x018007e8 */
void overlay_unit_loader_task(void); /* 0x01800b54 */
struct overlay_unit_table *overlay_unit_table(void); /* 0x018017a0 */
struct overlay_unit_record *overlay_unit_record(unsigned int unit); /* 0x018017ac */
int ui_post_event(const void *packet); /* 0x01802944 */
int dispatch_device_notification(const void *packet); /* 0x01802c8c */
uint32_t movie_shutter_token_to_fine(uint32_t token); /* 0x018051c4 */
int startup_settings_phase(void); /* 0x0181e878 */
int initcont_start_and_join(void); /* 0x0181fa90 */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x0185c86c */
int af_scale_to_stops_x100(uint32_t value_x100); /* 0x0186271c */
void af_lens_table_state_derive(void); /* 0x01869fa0 */
void af_lens_table_state_reset(void); /* 0x0186a060 */
void af_lens_table_initialize(int32_t); /* 0x0186a0b0 */
void* runtime_get_reentrancy(void); /* 0x0190af08 */
void *malloc(size_t size); /* 0x0190af18 */
void free(void *block); /* 0x0190af28 */
extern const volatile uint32_t ui_repeat_mode_current; /* 0x0236b6d0 */
extern const volatile uint32_t battery_values_ready; /* 0x023936b4 */
extern const volatile uint32_t battery_attached[3]; /* 0x023936d8 */
extern const volatile uint16_t power_mcu_status_40; /* 0x02393754 */
extern const volatile uint16_t power_mcu_status_41; /* 0x02393756 */
extern const volatile uint16_t battery_percent[3]; /* 0x023937b8 */
extern const volatile uint16_t battery_full_mah[3]; /* 0x023937be */
extern const volatile uint16_t battery_remaining_mah[3]; /* 0x023937c4 */
extern const volatile uint8_t battery_health[3]; /* 0x023937ca */
extern const volatile uint32_t rec_published_focal_length_x100; /* 0x025b6e54 */
extern const volatile uint32_t ui_focus_magnification_policy; /* 0x02936970 */
extern volatile uint32_t lcdc_publish_route; /* 0x0299abbc */
extern const volatile uint32_t ui_record_mode; /* 0x0299c2c8 */
extern const volatile uint32_t ui_input_continuous_mode; /* 0x0299c2d8 */
extern const volatile uint32_t ui_focus_mode; /* 0x0299c3d4 */
extern const volatile uint32_t ui_input_shutter_type; /* 0x0299c440 */
extern const volatile uint32_t ui_display_mode; /* 0x0299c488 */
extern const volatile uint32_t ui_lcd_evf_mode; /* 0x0299c4b8 */
extern const volatile uint32_t ui_input_self_timer; /* 0x0299c500 */
extern const volatile uint32_t ui_input_rec_fps; /* 0x0299c870 */
extern const volatile uint32_t ui_input_rec_crop_mode; /* 0x0299cb8c */
extern const volatile uint32_t ui_event_code; /* 0x029c3100 */
extern const volatile uint16_t ui_event_phase; /* 0x029c3108 */
extern const volatile uint32_t ui_frame_mode; /* 0x029d48b0 */
extern const volatile uint32_t ui_top_light_on; /* 0x029e218c */
void menu_report_mode_query(void); /* 0x02d10674 */
unsigned int menu_tree_count_children(int kind, const struct menu_node *node, const int *flags); /* 0x02d1b810 */
unsigned int menu_cursor_count_children(int kind); /* 0x02d1b8b4 */
int ui_menu_find_visible_child_index(int key, const struct menu_node *node, const int *flags, int skip_hidden); /* 0x02d1b8d8 */
int menu_cursor_row_for_key(int key, int skip_hidden); /* 0x02d1b9e8 */
void menu_cursor_save_selection(int id); /* 0x02d1ba10 */
int ui_menu_cursor_move_by_page(unsigned int event, int report_option, unsigned int row_count); /* 0x02d1c3e8 */
int menu_cursor_handle_selection(int key, int arg, int value, int kind, int count, int extra); /* 0x02d1c850 */
int menu_cursor_dispatch_event(int key, int arg, int count, int extra); /* 0x02d1cba0 */
int ui_menu_rebuild_visible_rows(int first, int event, int arg, int direction); /* 0x02d1d1c4 */
int menu_cursor_change_level(int key, int level, int arg, int code, int count); /* 0x02d1d5c8 */
int menu_cancel_action(void); /* 0x02e04b98 */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02ec43f8 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02ec5798 */
int ui_sys_background(int value); /* 0x02ec5918 */
void ui_toggle_top_light(void); /* 0x02ec5bc0 */
void auto_power_off_timer_update(void); /* 0x02ec5c80 */
int ui_sys_chroma(int channel, int chroma); /* 0x02ec8d7c */
uint32_t ui_expansion_cancel_mask(uint32_t event); /* 0x02ed37fc */
uint32_t ui_record_s1(void); /* 0x02ed3a50 */
int ui_rec_setparam(void); /* 0x02ed627c */
void ui_apply_s1(uint32_t message); /* 0x02f03a8c */
int ui_update_playback_copy_count(int action); /* 0x02f2d2b8 */
int ui_playback_redeye(int image); /* 0x02f33d84 */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x02f3f11c */
int ui_wifi_notify_request(int event,int value); /* 0x02f42af0 */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x02f54eac */
void ui_log_operation_status_changes(void); /* 0x02f56c38 */
void ui_trace_record_operation_status(int index); /* 0x02f56e2c */
void ui_normalize_and_trace_return_status(int *request); /* 0x02f56f10 */
void ui_shutter_menu_refresh(void); /* 0x02f5e268 */
void menu_submit_action(int action, int reason); /* 0x02f6826c */
void ui_menu_update_input_state(int key, int arg, int code, int id); /* 0x02f9e8a4 */
int ui_setting_availability(int setting, int key); /* 0x02fb2c94 */
int menu_rebuild_selected_key(int mode, int action, int index, int setting); /* 0x02fc93f0 */
int32_t xm5_file_write_sync(char *path, uint32_t mode, const void *buf, uint32_t len); /* 0x02fccfd4 */
void ui_flush_debug_log(void); /* 0x02fcd130 */
void sdhost_submit_request(uint32_t request_code, void *buffer, uint32_t byte_count, uint32_t controller, uint32_t request_mode); /* 0x02fd31ec */
int ptp_print_file_id(char *output,int file_id); /* 0x02ff7364 */
int ptp_read_device_status(void); /* 0x02ff7fd4 */
void ptp_read_job_status(void); /* 0x02ff8240 */
void ptp_process_dps_request(void); /* 0x02ff82b8 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x02ff8d50 */
void uilib_request_redraw(int mode); /* 0x0305645c */
int console_command_hello(void); /* 0x030aeddc */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x030b62c4 */
int record_find_parameter_task(const char *task); /* 0x030b6370 */
int record_route_memory_message(int notification,int argument); /* 0x030da368 */
void record_import_memory_frame_payloads(void); /* 0x030dcb28 */
int still_jpeg_encode_start(void *context, const uint8_t *params, const uint8_t *descriptor, void *arg3, uint32_t *status, void *arg5); /* 0x030eead0 */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x03120710 */
void record_current_start_display_operation(void); /* 0x0312df70 */
void record_current_clone_id_error(int index); /* 0x0313b978 */
void record_current_frame_id_error(int index); /* 0x0313bf98 */
void record_current_report_unknown_error(void); /* 0x0313cb18 */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x0314f5f8 */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x0316cf68 */
int32_t aiproc_hw_copy_verify(void *destination, const void *source, uint32_t bytes); /* 0x031bacd4 */
int rpmsg_socket_send_to(int socket, const void *data, int bytes, int flags, const void *address, int address_bytes); /* 0x031fac1c */
void linux_transport_set(int other); /* 0x03205990 */
int linux_transport_get(void); /* 0x032059a8 */
void processing_parameters_build(void *out, const void *context); /* 0x03232c50 */
unsigned int s54u_update_selection_static_status(int handle,int advance); /* 0x03333b24 */
int af_drive_range_value_clamped(uint32_t context, uint32_t lens_row); /* 0x033461b0 */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x0345c588 */
struct AfResultRecord *af_result_current(void); /* 0x0345ea00 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x0345fe78 */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x0345fed0 */
uint16_t af_result_ring_counter(void); /* 0x03464e60 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x03464e6c */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x034651c0 */
extern volatile uint32_t linux_transport; /* 0x03e0cac0 */
extern const volatile uint8_t usb_vbus_present; /* 0x0418b2e8 */
extern const volatile uint32_t record_current_capture_total; /* 0x041d33c0 */
extern const volatile uint32_t record_current_shot_number; /* 0x04204ba4 */
extern const volatile uint16_t uilib_layout_width; /* 0x04e2351a */
extern const volatile uint16_t uilib_layout_height; /* 0x04e2351e */
extern const volatile uint16_t uilib_screen_height; /* 0x04e3f474 */
extern const volatile uint8_t uilib_text_ready; /* 0x04ef0370 */
extern const volatile uint16_t movie_shutter_scene; /* 0x04ef0720 */
extern const volatile uint16_t uilib_screen_width; /* 0x04ef19e0 */
void uilib_set_tag(int tag); /* 0x04ff8cf8 */
void uilib_clear_tag(void); /* 0x04ff8d0c */
void uilib_draw_widget(const void *widget); /* 0x04ffa0f8 */
void movie_shutter_render_evf(uint16_t style, uint16_t context); /* 0x053dcdbc */
void movie_shutter_render_lcd(uint16_t style, uint16_t context); /* 0x053dcfe4 */
void movie_shutter_render_evf_alt(uint16_t style, uint16_t context); /* 0x053dd20c */
void movie_shutter_render_lcd_alt(uint16_t style, uint16_t context); /* 0x053dd3f0 */
int ov48b_lookup_resource_attributes(unsigned int resource,unsigned char *attribute_out,unsigned short *value_out); /* 0x053fd850 */
int ov48b_resource_width(unsigned int resource); /* 0x05403094 */
int ov48b_resource_height(unsigned int resource); /* 0x05403110 */
void ov48b_lookup_resource_pair(int resource, unsigned short *width_out, unsigned short *height_out); /* 0x05403190 */
unsigned short ov48b_resource_cell_width(unsigned int resource); /* 0x054031f0 */
unsigned short ov48b_resource_cell_height(unsigned int resource); /* 0x05403270 */
unsigned short ov48b_resource_style(unsigned int resource); /* 0x054032f0 */
int ov48b_resource_variants(unsigned int resource); /* 0x05403370 */
int ov48b_maximum_text_width(unsigned int resource, const void *text, int encoding, unsigned int height, unsigned short width, unsigned short *maximum); /* 0x054033b0 */
unsigned char ov48b_any_resource_variants(unsigned int resource); /* 0x05403568 */
int ov48b_resource_advance(unsigned int resource); /* 0x054035e8 */
struct ov48b_resource_record *ov48b_resource_record(unsigned int resource); /* 0x05403640 */
const unsigned short *ov48b_catalog_text(unsigned int resource,int variant); /* 0x05403664 */
int ov48b_resource_metric(unsigned int resource, int index, int enabled); /* 0x054036e4 */
void ov48b_resource_scales(unsigned int resource, int variant, short *scale_x, short *scale_y); /* 0x05403750 */
unsigned short ov48b_bitmap_width(unsigned int resource); /* 0x05403810 */
unsigned short ov48b_bitmap_height(unsigned int resource); /* 0x05403860 */
int ov48b_bitmap_kind(unsigned int resource); /* 0x054038b0 */
unsigned short *ov48b_bitmap_data(unsigned int resource); /* 0x05403900 */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x05403900 */
void ov48b_resource_extents(unsigned int resource, unsigned short *dimensions); /* 0x05403950 */
void ov48b_resource_variant_widths(unsigned int resource, unsigned short *widths); /* 0x05403aa0 */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits, void *state, void *out); /* 0x05874b08 */
int rpmsg_socket_send_to_staged(int socket, const void *data, int bytes, int flags, const void *address, int address_bytes); /* 0x059974e0 */
int rpmsg_socket_connect(int socket, const void *address, int bytes); /* 0x05997768 */
int rpmsg_socket_error(int socket); /* 0x059977a4 */
void fp16net_init_defaults(void *model); /* 0x059980bc */
void fp16net_reserve_layers(void *model, int32_t count); /* 0x05998260 */
void fp16net_reserve_outputs(void *model, int32_t count); /* 0x059982b0 */
void *fp16net_get_layer(void *model, int32_t index); /* 0x059982f8 */
uint32_t aiproc_model_run_layers(void *model); /* 0x059984d0 */
uint8_t aiproc_model_input_lut_build(void *model); /* 0x0599978c */
void *dv_mem_map(void *handle); /* 0x059a746c */
void aiproc_pool0_block_release(void *handle); /* 0x059a754c */
uint8_t dv_pool_init(void *pool, void *base, uint64_t bytes); /* 0x059a7800 */
void *aiproc_pool_alloc(void *pool, uint64_t bytes, uint32_t align); /* 0x059a79bc */
extern uint8_t graphics_pool0_heap[0xa00000]; /* 0x29941000 */
extern uint8_t movdc_movie_pictures[7][0x3a9800]; /* 0x30227000 */
int setup_dma_wait_and_enable(uint32_t channel); /* 0xff80e150 */
int setup_dma_query(uint32_t channel, void *status); /* 0xff80e24c */
uint32_t setup_flash_jedec_index(uint32_t jedec_id); /* 0xff80ed04 */

#endif /* FM_AARCH64_API_GENERATED_H */
