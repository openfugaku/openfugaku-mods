/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;
struct configuration_message;
struct menu_node;
struct menu_report;
struct overlay_unit_record;
struct overlay_unit_table;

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
void _txe_thread_relinquish(void); /* 0x00049d14 */
int act_tsk(int tskid); /* 0x0004b0fc */
int can_act(int tskid); /* 0x0004b2f4 */
int can_wup(int tskid); /* 0x0004b388 */
int chg_pri(int tskid, int pri); /* 0x0004b42c */
int32_t cre_tsk(int32_t task_id, const void *creation); /* 0x0004ceb8 */
int del_tsk(int tskid); /* 0x0004e7dc */
int get_pri(int tskid, int* pri); /* 0x0004f3f8 */
int iwup_tsk(int tskid); /* 0x0004fc78 */
int frsm_tsk(int tskid); /* 0x00051e10 */
int sus_tsk(int tskid); /* 0x00052e18 */
int ter_tsk(int tskid); /* 0x000538fc */
void *stock_task_object(int id); /* 0x00055cb8 */
void uisys_thread_loop(void *queue); /* 0x00055f68 */
int32_t uisys_post(uint32_t function, uint32_t argument); /* 0x00055fbc */
int wup_tsk(int tskid); /* 0x00056950 */
int rtos_kernel_task_affinity_get(int id, unsigned int *mask); /* 0x00056a9c */
int memcmp(const void *a, const void *b, size_t n); /* 0x0005be70 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x01102914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x0110299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011029dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x01102aec */
int fs_dir_open(const char *path, int *directory); /* 0x011225b0 */
int fs_dir_read(int drive, int directory, void *entry); /* 0x01122630 */
int fs_dir_close(int directory); /* 0x01122728 */
int fs_path_mkdir(const char *path); /* 0x01122748 */
int fs_file_open(const char *path, int mode, int *fd); /* 0x01122a60 */
int fs_file_read(int fd, unsigned size, void *buffer, unsigned *done); /* 0x01122b70 */
int fs_file_write(int fd, unsigned size, const void *buffer, unsigned *done); /* 0x01122ba4 */
int fs_file_close(int fd); /* 0x01122bd8 */
int fs_file_seek(int fd, long long offset, int whence); /* 0x01122c2c */
int fs_path_unlink(const char *path); /* 0x01122c50 */
int fs_path_rename(const char *from, const char *to); /* 0x01122cb4 */
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child); /* 0x01133bc8 */
int menu_report_mode_select(void); /* 0x011343e4 */
void ui_menu_collect_current_report(struct menu_report *report); /* 0x01134eb0 */
void ui_menu_snapshot_current_report(int index); /* 0x01135018 */
int ui_menu_get_report_result(void); /* 0x011350a8 */
int ui_menu_get_report_field_04(void); /* 0x011350d4 */
int ui_menu_get_report_field_08(void); /* 0x01135100 */
int ui_menu_get_current_setting_id(void); /* 0x0113512c */
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x0113a018 */
uint32_t ui_validate_shutter_setting(uint32_t mode, uint32_t id, uint32_t token); /* 0x0113a78c */
const char *ui_name_mode_record(int value); /* 0x01141ef0 */
const char *ui_name_mode_wb_com(int value); /* 0x01142aec */
const char *ui_name_mode_focus(int value); /* 0x01142c78 */
const char *ui_name_mode_contrast(int value); /* 0x01143480 */
const char *ui_name_mode_drange(int value); /* 0x011439b0 */
const char *ui_name_mode_through_exp_prev(int value); /* 0x01144688 */
const char *ui_name_mode_through_wb_prev(int value); /* 0x011446c0 */
const char *ui_name_mode_multi_expo(int value); /* 0x011446f8 */
const char *ui_name_af_area_pattern(int value); /* 0x01144aa4 */
const char *ui_name_mode_disp(int value); /* 0x01146d70 */
const char *ui_name_bkup_play_dispmode(int value); /* 0x011470dc */
const char *ui_name_mode_lcdevf(int value); /* 0x011471bc */
const char *ui_name_mode_shutter_volume(int value); /* 0x0114728c */
const char *ui_name_mode_colorspace(int value); /* 0x01147f80 */
const char *ui_name_mode_advfilter(int value); /* 0x011481a0 */
const char *ui_name_mode_standby(int value); /* 0x011482c8 */
const char *ui_name_mode_manner(int value); /* 0x01148360 */
const char *ui_name_mode_mf_assist_peaking_strength(int value); /* 0x01148444 */
const char *ui_name_mode_quick_init(int value); /* 0x01148588 */
const char *ui_name_mode_eye_sensor(int value); /* 0x011485c0 */
const char *ui_name_mode_leq(int value); /* 0x011486b4 */
const char *ui_name_mode_lens_conv_setting(int value); /* 0x011489f0 */
const char *ui_name_mode_rec_nd_filter(int value); /* 0x01148a3c */
const char *ui_name_mode_lens_dist(int value); /* 0x01148ac0 */
const char *ui_name_mode_media_write(int value); /* 0x011490dc */
const char *ui_name_mode_live_view(int value); /* 0x0114913c */
const char *ui_name_mode_finder_zoom(int value); /* 0x01149230 */
const char *ui_name_ui_red_eye_status(int value); /* 0x01162594 */
const char *ui_name_ui_rec_status(int value); /* 0x01162b9c */
const char *ui_name_ui_ret(int value); /* 0x01163ea8 */
const char *ui_name_wifi_notify_remote(int value); /* 0x0116722c */
const char *ui_name_ui_play_red_eye_zoom(int value); /* 0x0116d2e0 */
const char *ui_name_err(int value); /* 0x0118fbe4 */
const char *ui_name_ui_setp_kind(int value); /* 0x01193b8c */
const char *ui_name_ui_beep(int value); /* 0x01193c64 */
const char *ui_evtid_name(int value); /* 0x011d9c90 */
const char *ui_name_key_state(int value); /* 0x011daff8 */
void ui_setting_set_current_profile_value(int setting, int value, int flag); /* 0x012aa62c */
int ui_setting_get_current_profile_value(int setting, int index); /* 0x012d518c */
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind); /* 0x012e48b0 */
void ui_report_api_error(const char *message); /* 0x012e7fd8 */
int ui_send_event_payload(unsigned int key, int arg, const void *payload); /* 0x012e82a4 */
uint32_t movie_shutter_special_mode(void); /* 0x01311264 */
uint64_t settings_apply_after_write(uint64_t argument); /* 0x0132d678 */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x0138494c */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x01384fe8 */
uint64_t flash_window_address(uint32_t offset); /* 0x01385148 */
void *xm5_i2c_sel(uint32_t index); /* 0x013881e0 */
int stock_status_lamp_stop(uint32_t channel); /* 0x013d3c0c */
int stock_status_lamp_set(uint32_t channel, uint32_t mode, uint32_t on_ms, uint32_t off_ms); /* 0x013d3d58 */
void lens_command_send(const uint8_t *record, void (*completion)(uint64_t, const uint16_t *)); /* 0x013e510c */
int built_in_flash_create_service_task(unsigned int context); /* 0x01415ecc */
int built_in_flash_shutdown_request(void); /* 0x01415fdc */
int osd_install_plane(int index, const void *size, void *rows, uint16_t *lengths, int zero, int arg5); /* 0x1478dc8 */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x01481a70 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x0148fec0 */
int32_t timer_delete_impl(uint32_t handle); /* 0x014900e4 */
int dispatch_poll_message(unsigned int channel, struct configuration_message *output); /* 0x014c710c */
void kernel_get_tick(uint32_t *tick); /* 0x014c7550 */
int32_t get_time_ms(uint32_t *out); /* 0x014c75b8 */
size_t strlen(const char *text); /* 0x014ca248 */
void memset_words(uint32_t *dst, uint32_t word, uint32_t words); /* 0x014ca5fc */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x014cb200 */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x014cb680 */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x014d629c */
int overlay_unit_wait_loaded(unsigned int unit, int timeout); /* 0x014d8a94 */
struct overlay_unit_table *overlay_unit_table(void); /* 0x014d9b00 */
struct overlay_unit_record *overlay_unit_record(unsigned int unit); /* 0x014d9b0c */
uint32_t movie_shutter_token_to_fine(uint32_t token); /* 0x014dd484 */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x01532c58 */
void af_lens_table_state_derive(void); /* 0x01540408 */
void af_lens_table_state_reset(void); /* 0x015404c8 */
void af_lens_table_initialize(int32_t); /* 0x01540518 */
uint32_t display_aspect_column(const uint16_t *aspect, uint32_t mode, uint32_t running); /* 0x015778a0 */
void* runtime_get_reentrancy(void); /* 0x015e1c48 */
void *malloc(size_t size); /* 0x015e1c58 */
void free(void *block); /* 0x015e1c68 */
extern const volatile uint32_t osd_menu_active; /* 0x023ac1d0 */
extern const volatile uint32_t osd_ui_mode; /* 0x025f4f18 */
void menu_report_mode_query(void); /* 0x029315f8 */
unsigned int menu_tree_count_children(int kind, const struct menu_node *node, const int *flags); /* 0x0293c1fc */
unsigned int menu_cursor_count_children(int kind); /* 0x0293c2a0 */
int ui_menu_find_visible_child_index(int key, const struct menu_node *node, const int *flags, int skip_hidden); /* 0x0293c2c4 */
int menu_cursor_row_for_key(int key, int skip_hidden); /* 0x0293c3d4 */
void menu_cursor_save_selection(int id); /* 0x0293c3fc */
int ui_menu_cursor_move_by_page(unsigned int event, int report_option, unsigned int row_count); /* 0x0293cdd4 */
int menu_cursor_handle_selection(int key, int arg, int value, int kind, int count, int extra); /* 0x0293d23c */
int menu_cursor_dispatch_event(int key, int arg, int count, int extra); /* 0x0293d58c */
int ui_menu_rebuild_visible_rows(int first, int event, int arg, int direction); /* 0x0293dbb0 */
int menu_cursor_change_level(int key, int level, int arg, int code, int count); /* 0x0293df70 */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02aec6d0 */
int ui_sys_stop_timer(int handle); /* 0x02aec7b0 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02aeda70 */
int ui_sys_background(int value); /* 0x02aedbf0 */
void auto_power_off_timer_update(void); /* 0x02aedf5c */
int ui_sys_chroma(int channel, int chroma); /* 0x02af10a8 */
void ui_enqueue_execution_command(int id, int argument1, int argument2, int argument3, int argument4, int machine_id, int event, int pending); /* 0x02b002a4 */
int ui_update_playback_copy_count(int action); /* 0x02b572e8 */
int ui_state_00ca_event_00_state_0_01013fcc_helper_2(void); /* 0x02b5d910 */
int ui_playback_redeye(int image); /* 0x02b5de14 */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x02b68c78 */
int ui_wifi_notify_request(int event,int value); /* 0x02b6c660 */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x02b7ef08 */
void ui_trace_record_operation_status(int index); /* 0x02b80e7c */
void ui_normalize_and_trace_return_status(int *request); /* 0x02b80f60 */
void ui_shutter_menu_refresh(void); /* 0x02b88740 */
void menu_submit_action(int action, int reason); /* 0x02b91824 */
void menu_select_publish_fn2(void); /* 0x02b93b60 */
void ui_menu_update_input_state(int key, int arg, int code, int id); /* 0x02bd3bfc */
int menu_rebuild_selected_key(int mode, int action, int index, int setting); /* 0x02bf188c */
int32_t xm5_file_write_sync(char *path, uint32_t mode, const void *buf, uint32_t len); /* 0x02bf545c */
void ui_flush_debug_log(void); /* 0x02bf55b8 */
void sdhost_submit_request(uint32_t request_code, void *buffer, uint32_t byte_count, uint32_t controller, uint32_t request_mode); /* 0x02bfb7c8 */
int ptp_print_file_id(char *output,int file_id); /* 0x02c1f5c4 */
int ptp_read_device_status(void); /* 0x02c20234 */
void ptp_read_job_status(void); /* 0x02c204a0 */
void ptp_process_dps_request(void); /* 0x02c20518 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x02c20fb0 */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x02cdb130 */
int record_find_parameter_task(const char *task); /* 0x02cdb1dc */
int record_route_memory_message(int notification,int argument); /* 0x02cff868 */
void record_import_memory_frame_payloads(void); /* 0x02d0208c */
int still_jpeg_encode_start(void *context, const uint8_t *params, const uint8_t *descriptor, void *arg3, uint32_t *status, void *arg5); /* 0x02d14a38 */
uint64_t still_exif_build(void *shot, const uint8_t *info, uint8_t *output, uint64_t extra); /* 0x02d1bc80 */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x02d46a34 */
void record_current_clone_id_error(int index); /* 0x02d621f0 */
void record_current_frame_id_error(int index); /* 0x02d62810 */
void record_current_report_unknown_error(void); /* 0x02d63390 */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x02d75dc4 */
int still_compress(void *context, int primary, int secondary); /* 0x02d82b6c */
int still_exif_head(void *context, unsigned int image, unsigned int sub); /* 0x02d8335c */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x02d9403c */
unsigned int linux_active_query(void); /* 0x02e18744 */
void processing_parameters_build(void *out, const void *context); /* 0x02e56fa4 */
int still_nr_group1(void *context, void *out); /* 0x02e689f0 */
int dispatch_device_notification(const void *packet); /* 0x02ea9d4c */
void drive_row_aspect(uint32_t row, uint16_t *aspect); /* 0x02ebdad0 */
void movie_resolve_aspect(uint32_t profile, uint16_t *aspect); /* 0x02ec06dc */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x0308998c */
struct AfResultRecord *af_result_current(void); /* 0x0308bd70 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x0308d1e8 */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x0308d240 */
struct AfResultRecord *af_result_work_slot(int32_t id); /* 0x0308d49c */
uint16_t af_result_ring_counter(void); /* 0x030921d0 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x030921dc */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x0309252c */
extern const uint32_t still_nr_normal_keys[9]; /* 0x03370690 */
extern const volatile uint32_t readout20_active_size; /* 0x03381f90 */
extern const volatile uint32_t movie_size_profile; /* 0x04ab70a0 */
extern const volatile uint8_t movie_mode_active; /* 0x04ab717c */
extern const volatile uint32_t live_view_drive_row; /* 0x04ba0f78 */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x05255464 */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits, void *state, void *out); /* 0x0569eb08 */

#endif /* FM_AARCH64_API_GENERATED_H */
