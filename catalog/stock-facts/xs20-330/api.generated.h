/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;
struct configuration_message;
struct fm_menu_node;
struct fuji_settings_request;
struct menu_node;
struct menu_report;
struct overlay_unit_record;
struct overlay_unit_table;

uint32_t _tx_block_allocate(int64_t param_1, int64_t *param_2, int32_t param_3); /* 0x00040040 */
uint64_t _tx_block_pool_create(uint32_t *param_1, uint64_t param_2, int32_t param_3, int64_t *param_4, uint32_t param_5); /* 0x00040274 */
uint64_t _tx_block_pool_delete(uint32_t *param_1); /* 0x000403ac */
uint64_t _tx_block_pool_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint32_t *param_4, uint64_t *param_5, uint32_t *param_6, uint64_t *param_7); /* 0x000404b4 */
uint64_t _tx_block_release(int64_t param_1); /* 0x000406a4 */
uint32_t _tx_byte_allocate(int64_t param_1, int64_t *param_2, int32_t param_3, int32_t param_4); /* 0x00040754 */
uint64_t _tx_byte_pool_create(uint32_t *param_1, uint64_t param_2, uint64_t *param_3, uint32_t param_4); /* 0x000409ac */
uint64_t _tx_byte_pool_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint32_t *param_4, uint64_t *param_5, uint32_t *param_6, uint64_t *param_7); /* 0x00040b98 */
int64_t *_tx_byte_pool_search(int64_t param_1, uint32_t param_2); /* 0x00040d88 */
uint32_t _tx_byte_release(int64_t param_1); /* 0x00040f80 */
uint64_t _tx_event_flags_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint64_t *param_4, uint32_t *param_5, uint64_t *param_6); /* 0x00041584 */
uint64_t _tx_event_flags_set_notify(int64_t param_1, uint64_t param_2); /* 0x00041960 */
void _tx_initialize_low_level(void); /* 0x00041ad0 */
void _tx_mutex_thread_release(int64_t param_1); /* 0x00041c18 */
uint64_t _tx_mutex_delete(uint32_t *param_1); /* 0x00041d40 */
uint32_t _tx_mutex_get(int64_t param_1, int32_t param_2); /* 0x00041e78 */
uint64_t _tx_mutex_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint64_t *param_4, uint64_t *param_5, uint32_t *param_6, uint64_t *param_7); /* 0x00042068 */
uint64_t _tx_mutex_prioritize(int64_t param_1); /* 0x0004212c */
void _tx_mutex_priority_change(int64_t param_1, uint32_t param_2); /* 0x00042384 */
uint32_t _tx_mutex_put(int64_t param_1); /* 0x00042678 */
uint64_t _tx_queue_create(uint32_t *param_1, uint64_t param_2, int32_t param_3, int64_t param_4, uint32_t param_5); /* 0x00042b10 */
uint64_t _tx_queue_delete(uint32_t *param_1); /* 0x00042be8 */
uint64_t _tx_queue_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint32_t *param_4, uint64_t *param_5, uint32_t *param_6, uint64_t *param_7); /* 0x00043050 */
uint32_t tx_queue_receive(void *queue, void *destination, uint32_t wait); /* 0x00043240 */
uint32_t tx_queue_send(void *queue, void *message, uint32_t wait); /* 0x000435b4 */
uint64_t _tx_queue_send_notify(int64_t param_1, uint64_t param_2); /* 0x00043820 */
uint64_t _tx_semaphore_delete(uint32_t *param_1); /* 0x00043ac8 */
uint32_t _tx_semaphore_get(int64_t param_1, int32_t param_2); /* 0x00043bd0 */
uint64_t _tx_semaphore_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint64_t *param_4, uint32_t *param_5, uint64_t *param_6); /* 0x00043ce0 */
uint64_t _tx_semaphore_put_notify(int64_t param_1, uint64_t param_2); /* 0x00043f78 */
uint32_t tx_thread_create(void *thread, const char *name, void (*entry)(uint32_t), uint32_t input, void *stack, uint32_t stack_size, uint32_t priority, uint32_t preempt_threshold, uint32_t time_slice, uint32_t auto_start); /* 0x000442a0 */
uint32_t tx_thread_delete(void *thread); /* 0x00044490 */
uint64_t _tx_thread_entry_exit_notify(int64_t param_1, uint64_t param_2); /* 0x00044520 */
void kernel_task_enable_fp(void); /* 0x00044588 */
uint64_t _tx_thread_identify(void); /* 0x000445c4 */
uint64_t _tx_thread_info_get(int64_t param_1, uint64_t *param_2, uint32_t *param_3, uint32_t *param_4, uint32_t *param_5, uint32_t *param_6, uint32_t *param_7, uint64_t *param_8, uint64_t *param_9); /* 0x000445f8 */
uint64_t _tx_thread_interrupt_control(uint64_t param_1); /* 0x00044788 */
uint32_t _tx_thread_preemption_change(int64_t param_1, uint32_t param_2, uint32_t *param_3); /* 0x000447c0 */
void _tx_thread_relinquish(void); /* 0x00044dc8 */
uint64_t _tx_thread_reset(int64_t param_1); /* 0x00045038 */
uint32_t tx_thread_sleep(uint32_t ticks); /* 0x000453c8 */
uint64_t _tx_thread_smp_core_exclude_get(int32_t *param_1, int32_t *param_2); /* 0x000455d0 */
uint64_t _tx_thread_smp_core_get(void); /* 0x00045618 */
void _tx_thread_smp_core_preempt(uint32_t param_1); /* 0x00045628 */
uint32_t tx_system_state(void); /* 0x00045650 */
void *tx_thread_identify(void); /* 0x00045698 */
uint64_t _tx_thread_smp_protect(void); /* 0x000457b0 */
void _tx_thread_smp_rebalance_execute_list(int32_t param_1); /* 0x00045820 */
void _tx_thread_smp_unprotect(uint64_t param_1); /* 0x00045c70 */
void _tx_thread_stack_analyze(int32_t *param_1); /* 0x00045cf0 */
void _tx_thread_stack_build(int64_t param_1, uint64_t param_2); /* 0x00045e00 */
uint32_t _tx_thread_suspend(int64_t param_1); /* 0x00045e98 */
void _tx_thread_system_preempt_check(void); /* 0x00045f7c */
int64_t _tx_thread_smp_remap_solution_find(int64_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4); /* 0x00046040 */
void _tx_thread_smp_core_interrupt(int64_t param_1, uint32_t param_2, uint32_t param_3); /* 0x00046178 */
void _tx_thread_smp_execute_list_setup(uint32_t param_1); /* 0x000461d0 */
void _tx_thread_system_resume(int64_t param_1); /* 0x00046228 */
void _tx_thread_system_return(void); /* 0x00046940 */
void _tx_thread_system_suspend(int64_t param_1); /* 0x00046a50 */
uint32_t tx_thread_terminate(void *thread); /* 0x0004720c */
void _tx_thread_time_slice(void); /* 0x00047360 */
unsigned tx_time_get(void); /* 0x000476f4 */
void _tx_time_set(uint32_t param_1); /* 0x00047720 */
uint32_t tx_timer_activate(void *timer); /* 0x0004774c */
uint64_t _tx_timer_change(int64_t param_1, uint32_t param_2, uint32_t param_3); /* 0x000477ac */
uint32_t tx_timer_create(void *timer, const char *name, void (*expiration)(uint32_t), uint32_t input, uint32_t initial_ticks, uint32_t reschedule_ticks, uint32_t auto_activate); /* 0x000477f8 */
uint32_t tx_timer_deactivate(void *timer); /* 0x000478e8 */
uint32_t tx_timer_delete(void *timer); /* 0x00047a14 */
void _tx_timer_system_activate(uint32_t *param_1); /* 0x00047edc */
void _tx_timer_system_deactivate(int64_t param_1); /* 0x00047f68 */
void _tx_timer_thread_entry_loop(void); /* 0x00047fd0 */
uint32_t tx_queue_create_checked(void *queue, const char *name, uint32_t message_words, void *area, uint32_t area_bytes, uint32_t control_bytes); /* 0x00049020 */
uint32_t tx_queue_delete(void *queue); /* 0x00049178 */
void _txe_thread_relinquish(void); /* 0x00049d14 */
int act_tsk(int tskid); /* 0x0004b0fc */
int stock_task_start(int id); /* 0x0004b0fc */
int can_act(int tskid); /* 0x0004b2f4 */
int can_wup(int tskid); /* 0x0004b388 */
int chg_pri(int tskid, int pri); /* 0x0004b42c */
int rtos_kernel_event_flag_create(int id, const unsigned int *flags); /* 0x0004bdec */
int32_t cre_tsk(int32_t task_id, const void *creation); /* 0x0004ceb8 */
int stock_task_create(int id, const void *descriptor); /* 0x0004ceb8 */
int rtos_kernel_queue_delete(int id); /* 0x0004d3b8 */
int stock_task_queue_delete(int id); /* 0x0004d3b8 */
int del_tsk(int tskid); /* 0x0004e7dc */
void stock_task_delete_object(void *task); /* 0x0004eb08 */
int get_pri(int tskid, int* pri); /* 0x0004f3f8 */
int iwup_tsk(int tskid); /* 0x0004fc78 */
int frsm_tsk(int tskid); /* 0x00051e10 */
int sus_tsk(int tskid); /* 0x00052e18 */
int ter_tsk(int tskid); /* 0x000538fc */
void *stock_task_object(int id); /* 0x00055cb8 */
void uisys_thread_loop(void *queue); /* 0x00055f68 */
int32_t uisys_post(uint32_t function, uint32_t argument); /* 0x00055fbc */
int wup_tsk(int tskid); /* 0x00056950 */
int rtos_kernel_task_affinity_set(int id, unsigned int mask); /* 0x00056b50 */
int stock_task_set_cores(int id, unsigned int mask); /* 0x00056b50 */
uint32_t threadx_tick_counter_init(void); /* 0x0005b398 */
int memcmp(const void *a, const void *b, size_t n); /* 0x0005be70 */
int32_t volume_info_get(uint32_t volume, uint32_t query, void *answer); /* 0x01101520 */
uint32_t volume_base_path_get(uint32_t volume, const char *prefix, char *path); /* 0x01101b68 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x01102914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x0110299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011029dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x01102aec */
int32_t fs_format_fat_geometry(int64_t param_1); /* 0x01119a7c */
uint64_t fs_format_exfat(int64_t param_1); /* 0x01119ec4 */
uint64_t fs_request_status_set(uint32_t *param_1, uint32_t param_2); /* 0x0111a9a8 */
uint32_t libfuji_fs_open(uint32_t param_1, char *param_2, uint32_t param_3, uint64_t param_4, uint32_t *param_5); /* 0x011211f0 */
int32_t libfuji_fs_close(int32_t param_1, uint32_t param_2); /* 0x01121374 */
int32_t libfuji_fs_read(int32_t handle, uint32_t size, void *buffer, uint32_t *transferred); /* 0x011213f0 */
int32_t libfuji_fs_write(int32_t param_1, uint32_t param_2, int64_t param_3, uint32_t *param_4); /* 0x01121494 */
int32_t libfuji_fs_seek(int32_t param_1, uint64_t param_2, int32_t param_3, uint64_t *param_4); /* 0x01121538 */
uint32_t libfuji_fs_rename(uint32_t param_1, char *param_2, char *param_3); /* 0x01121978 */
int32_t libfuji_fs_unlink(uint32_t param_1, char *param_2); /* 0x01121c98 */
int32_t libfuji_fs_opendir(uint32_t param_1, char *param_2, int64_t param_3); /* 0x0112208c */
int32_t libfuji_fs_closedir(uint64_t param_1); /* 0x01122204 */
_Bool libfuji_path_volume(uint8_t *param_1, uint64_t param_2); /* 0x011222a4 */
int fs_dir_open(const char *path, int *directory); /* 0x0112257c */
int fs_dir_read(int drive, int directory, void *entry); /* 0x011225fc */
int fs_dir_close(int directory); /* 0x011226f4 */
int fs_path_mkdir(const char *path); /* 0x01122714 */
int fs_file_open(const char *path, int mode, int *fd); /* 0x01122a2c */
int fs_file_read(int fd, unsigned size, void *buffer, unsigned *done); /* 0x01122b3c */
int fs_file_write(int fd, unsigned size, const void *buffer, unsigned *done); /* 0x01122b70 */
int fs_file_close(int fd); /* 0x01122ba4 */
int fs_file_seek(int fd, long long offset, int whence); /* 0x01122bf8 */
int fs_path_unlink(const char *path); /* 0x01122c1c */
int fs_path_rename(const char *from, const char *to); /* 0x01122c80 */
int stock_file_open(int kind, const char *path, uint32_t mode, void *callback, uint32_t *handle_out); /* 0x011237c0 */
int stock_file_delete(int kind, const char *path); /* 0x0112482c */
int stock_file_write(const char *path, const void *buffer, int size, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument); /* 0x01124980 */
int storage_request_write_whole(const char *path, const void *buffer, int size, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument); /* 0x01124980 */
int stock_handle_write(int kind, const void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *done); /* 0x01124df4 */
int stock_handle_close(int kind, uint32_t handle, void *callback, void *argument); /* 0x011254bc */
int stock_file_read_async(const char *path, void *buffer, unsigned int size, unsigned long long offset, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument, unsigned long long reserved); /* 0x01125824 */
void dcf_folder_suffix_set(const char *characters); /* 0x011292f4 */
uint64_t libfuji_fs_timestamp(int32_t *param_1); /* 0x0113043c */
void fuji_native_property_write(void); /* 0x011335b0 */
int menu_setting_get_raw(int setting, int index); /* 0x011335d8 */
void fuji_get_property_byte(void); /* 0x011335ec */
_Bool fuji_property_context(void); /* 0x01133804 */
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child); /* 0x01133b94 */
int menu_report_mode_select(void); /* 0x011343b4 */
uint64_t fuji_native_menu_set_navigation(uint64_t param_1, int32_t param_2); /* 0x0113462c */
uint32_t menu_cursor_saved_selection_get(uint64_t param_1); /* 0x011349c8 */
void fuji_native_menu_set_selection(uint64_t param_1, uint32_t param_2); /* 0x011349dc */
uint32_t fuji_native_menu_active(void); /* 0x011349f0 */
void ui_menu_collect_current_report(struct menu_report *report); /* 0x01134e80 */
void ui_menu_snapshot_current_report(int index); /* 0x01134fe8 */
int ui_menu_get_report_result(void); /* 0x01135078 */
int ui_menu_get_report_field_04(void); /* 0x011350a4 */
int ui_menu_get_report_field_08(void); /* 0x011350d0 */
int ui_menu_get_current_setting_id(void); /* 0x011350fc */
int menu_setting_value_map(unsigned int setting, int value, int mode, int kind); /* 0x01135918 */
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x0113a000 */
uint32_t ui_validate_shutter_setting(uint32_t mode, uint32_t id, uint32_t token); /* 0x0113a5f8 */
void fuji_calculate_exposure(uint64_t param_1, uint64_t param_2, int64_t param_3, void *param_4); /* 0x0113d6f0 */
const char *ui_name_mode_record(int value); /* 0x01141930 */
const char *ui_name_mode_wb_com(int value); /* 0x0114252c */
const char *ui_name_mode_focus(int value); /* 0x011426b8 */
char *fuji_film_name(int32_t param_1); /* 0x01143214 */
const char *ui_name_mode_drange(int value); /* 0x01143404 */
const char *ui_name_mode_through_exp_prev(int value); /* 0x011440dc */
const char *ui_name_mode_through_wb_prev(int value); /* 0x01144114 */
const char *ui_name_mode_multi_expo(int value); /* 0x0114414c */
const char *ui_name_mode_shutter(int value); /* 0x011443e8 */
const char *ui_name_af_area_pattern(int value); /* 0x011444f8 */
const char *ui_name_mode_disp(int value); /* 0x0114683c */
const char *ui_name_mode_lcdevf(int value); /* 0x01146c88 */
const char *ui_name_mode_shutter_volume(int value); /* 0x01146d58 */
const char *ui_name_mode_colorspace(int value); /* 0x01147a4c */
const char *ui_name_mode_grain_size(int value); /* 0x01147b08 */
const char *ui_name_mode_super_resolution_zoom_step(int value); /* 0x01147c20 */
const char *ui_name_mode_advfilter(int value); /* 0x01147c6c */
const char *ui_name_mode_standby(int value); /* 0x01147d94 */
const char *ui_name_mode_manner(int value); /* 0x01147e2c */
const char *ui_name_mode_mf_assist_peaking_strength(int value); /* 0x01147f10 */
const char *ui_name_mode_quick_init(int value); /* 0x01148054 */
const char *ui_name_mode_eye_sensor(int value); /* 0x0114808c */
const char *ui_name_mode_leq(int value); /* 0x01148180 */
const char *ui_name_mode_lens_conv_setting(int value); /* 0x0114852c */
const char *ui_name_mode_rec_nd_filter(int value); /* 0x01148578 */
const char *ui_name_mode_lens_dist(int value); /* 0x011485fc */
const char *ui_name_mode_media_write(int value); /* 0x01148c50 */
const char *ui_name_mode_live_view(int value); /* 0x01148cb0 */
const char *ui_name_mode_finder_zoom(int value); /* 0x01148da4 */
const char *ui_name_ui_red_eye_status(int value); /* 0x011622d4 */
const char *ui_name_ui_rec_status(int value); /* 0x011628dc */
char *fuji_command_flags_name(int32_t param_1); /* 0x01162ef4 */
const char *ui_name_ui_ret(int value); /* 0x01163c14 */
const char *ui_name_wifi_notify_remote(int value); /* 0x01167070 */
const char *ui_name_err(int value); /* 0x0118fef4 */
const char *fuji_origin_name(int value); /* 0x0119409c */
const char *ui_name_ui_setp_kind(int value); /* 0x0119409c */
const char *ui_name_ui_beep(int value); /* 0x01194174 */
const char *ui_name_key_state(int value); /* 0x011dc194 */
void fuji_media_state(void); /* 0x011dc504 */
void fuji_media_slot(void); /* 0x011dc644 */
uint64_t fuji_value_name(uint64_t param_1, uint64_t param_2); /* 0x011dcfb0 */
int32_t fuji_property_unlock(uint64_t param_1); /* 0x011dd87c */
int32_t fuji_property_lock(uint64_t param_1); /* 0x011dda0c */
void ui_setting_set_current_profile_value(int setting, int value, int flag); /* 0x012ac23c */
int menu_setting_get_raw_impl(int setting, int index); /* 0x012d6f04 */
int ui_setting_get_current_profile_value(int setting, int index); /* 0x012d6f04 */
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind); /* 0x012e6610 */
struct fm_menu_node *menu_registry_lookup(int id); /* 0x012e68e8 */
int menu_msg_send(uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4); /* 0x012e81a8 */
uint64_t fuji_transaction_pending(uint64_t param_1); /* 0x012e8ccc */
void fuji_assert(const char *message); /* 0x012e999c */
void ui_report_api_error(const char *message); /* 0x012e999c */
int32_t fuji_post_ui(uint32_t param_1, uint32_t param_2); /* 0x012e9a70 */
int ui_send_event_payload(unsigned int key, int arg, const void *payload); /* 0x012e9c68 */
void setting_native_dependency_flag(uint32_t param_1); /* 0x012f7360 */
void fuji_native_set_record_mode_active(uint32_t param_1); /* 0x012f7c58 */
void fuji_set_shot_timer(uint32_t param_1); /* 0x012f8b6c */
void fuji_native_set_hi_freq_flickerless(uint32_t param_1); /* 0x01304750 */
void fuji_native_set_is_movie(uint32_t param_1); /* 0x01306438 */
uint32_t movie_shutter_special_mode(void); /* 0x01312fc0 */
uint64_t fuji_native_control_restricted(int32_t param_1); /* 0x01315cc4 */
uint32_t fuji_native_aperture_input_active(void); /* 0x01316658 */
uint32_t fuji_native_shutter_speed_input_active(void); /* 0x01316714 */
uint32_t fuji_native_exposure_input_mode(uint64_t param_1); /* 0x013201ac */
int32_t fuji_native_exposure_mode_for_event(uint32_t param_1); /* 0x013201cc */
uint32_t fuji_native_exposure_input_event(uint32_t param_1); /* 0x01321634 */
void fuji_prepare_exposure(uint32_t *param_1); /* 0x0132733c */
void fuji_exposure_mode(void); /* 0x0132a3c8 */
int32_t fuji_drive_mode(int32_t param_1); /* 0x0132a3fc */
uint64_t settings_apply_after_write(uint64_t argument); /* 0x0132f634 */
void fuji_record_prepare_metadata(uint32_t param_1); /* 0x01331e14 */
uint64_t fuji_property_bank(void); /* 0x01331e5c */
void movie_shutter_set_fine(uint32_t value, uint32_t mode, uint32_t selector); /* 0x01335f64 */
uint32_t movie_shutter_token_offset(void); /* 0x0133600c */
uint32_t movie_shutter_set_coarse(uint32_t token, uint32_t mode, uint32_t selector); /* 0x0133619c */
_Bool setting_863_code_is_11(uint32_t param_1); /* 0x01337830 */
void fuji_log(char *param_1, uint8_t *param_2); /* 0x0133be00 */
int exif_parse_ifd_chain(uint8_t *tiff, void *parser); /* 0x01346878 */
uint64_t reccf_usb_develop_read_entry(int64_t param_1, uint64_t param_2, int64_t param_3, uint32_t param_4); /* 0x01347998 */
int raf_write_tag_records(const uint8_t *source, uint8_t *destination, const uint16_t *tags, uint32_t tag_count); /* 0x01348074 */
int exif_should_write_tag(int kind, uint16_t tag, const void *source); /* 0x0134d210 */
uint32_t exif_write_filtered_directory(uint32_t kind, void *source, uint8_t *destination, uint8_t *base); /* 0x0134f668 */
void film_table_pack(const void *table, void *hardware); /* 0x0137ce3c */
void fuji_native_power_cut(void); /* 0x0138262c */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x01386bf8 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x01387294 */
uint64_t flash_window_address(uint32_t offset); /* 0x013873f4 */
void *xm5_i2c_sel(uint32_t index); /* 0x0138a488 */
uint32_t sd_card_initialize_ordinary(uint32_t param_1, int64_t *param_2); /* 0x013a2490 */
void sd_host_interrupt_handler(uint32_t param_1, int32_t param_2, int32_t param_3); /* 0x013a64cc */
int32_t sd_slot_open(uint32_t param_1, uint32_t *param_2, uint32_t param_3); /* 0x013a85f4 */
uint32_t sd_card_detect_level(int32_t param_1); /* 0x013a9258 */
uint32_t lens_command_prepare(uint32_t param_1, int32_t param_2); /* 0x013ad434 */
int stock_status_lamp_stop(uint32_t channel); /* 0x013d5be0 */
int stock_status_lamp_set(uint32_t channel, uint32_t mode, uint32_t on_ms, uint32_t off_ms); /* 0x013d5d2c */
_Bool usb_port_attached(void); /* 0x013d78e8 */
int32_t calendar_read_wrapper(uint8_t *fields); /* 0x013dc790 */
void fuji_native_rtc_set_local(uint64_t param_1, uint32_t param_2, uint64_t param_3); /* 0x013dc7f4 */
uint64_t fuji_native_local_to_utc(uint8_t *param_1); /* 0x013dcff0 */
uint64_t usb_vbus_attach_gate(void); /* 0x013e3fb4 */
uint64_t usb_vbus_attach_mode_get(uint32_t *param_1); /* 0x013e3fbc */
uint64_t usb_vbus_detach_mode_get(uint32_t *param_1); /* 0x013e3fc8 */
uint64_t usb_vbus_detach_hook(void); /* 0x013e3fe8 */
void lens_dispatch_callback_run(void); /* 0x013e487c */
void lens_command_mask_table_load(void); /* 0x013e4950 */
uint64_t lens_pending_peek(uint64_t *param_1); /* 0x013e4ed4 */
void lens_task_fail_log(char param_1, char param_2, char param_3); /* 0x013e4f48 */
void lens_message_send_18d7(uint64_t param_1, uint64_t param_2); /* 0x013e50d4 */
void lens_message_send_18d8(uint64_t param_1); /* 0x013e5148 */
void lens_command_send(const uint8_t *record, void (*completion)(uint64_t, const uint16_t *)); /* 0x013e5824 */
void lens_message_send_18e8(char *param_1, uint64_t param_2); /* 0x013e5a6c */
void lens_focus_drive_request_send(const uint16_t *request, void (*done)(void)); /* 0x013e6464 */
void lens_message_send_1902(uint8_t *param_1, uint64_t param_2); /* 0x013e6fd0 */
void lens_message_send(uint8_t *param_1, uint64_t param_2); /* 0x013e7274 */
void lens_message_send_1908(uint8_t *param_1, uint64_t param_2); /* 0x013e732c */
void lens_message_send_1943(uint8_t *param_1, uint64_t param_2); /* 0x013e9c08 */
uint32_t lens_reply_note_current_command(void); /* 0x013ea1c4 */
uint64_t lens_reply_callback_a_dispatch(void); /* 0x013ea2c4 */
uint64_t lens_reply_callback_b_dispatch(void); /* 0x013ea388 */
void lens_reply_decode(uint16_t *param_1, uint32_t param_2, int64_t param_3); /* 0x013ea770 */
uint64_t lens_reply_decode_current(void); /* 0x013eb11c */
uint64_t lens_frame_enqueue(uint64_t *param_1); /* 0x013eb8e4 */
void lens_comm_fail_log(char param_1, char param_2, char param_3); /* 0x013ec2f0 */
void lens_transmit_advance(uint32_t param_1); /* 0x013ec398 */
void lens_tx_drain(void); /* 0x013ec5a0 */
void lens_frame_build(uint32_t param_1, uint32_t param_2); /* 0x013ec6bc */
void lens_link_mode_select(int32_t param_1); /* 0x013ec98c */
void lens_timer_expired(void); /* 0x013eca00 */
void lens_serial_transfer_start(uint32_t param_1); /* 0x013ece98 */
uint64_t lens_pattern_word_send(void); /* 0x013ed0e4 */
uint32_t fuji_lens_data_native(uint32_t param_1, uint64_t param_2); /* 0x013ef8a4 */
void lens_id_read_config(uint8_t *param_1); /* 0x013efa00 */
void lens_id_bytes_read_12(uint8_t *param_1); /* 0x013efc8c */
uint64_t lens_comm_record_read(uint64_t param_1); /* 0x013f4794 */
uint32_t lens_comm_state_read(void); /* 0x013f47f0 */
void fuji_lens_start_native(uint64_t param_1, int32_t param_2, int16_t param_3, uint32_t param_4); /* 0x013f4dc0 */
void lens_comm_state_get(void); /* 0x013f4ef8 */
uint64_t lens_comm_status_flag_reply_get(uint8_t *param_1, uint64_t param_2); /* 0x013f51c8 */
uint64_t lens_comm_status_subbyte_get(uint8_t *param_1); /* 0x013f53b0 */
_Bool lens_comm_value_read(int16_t *param_1); /* 0x013f5f28 */
uint64_t lens_comm_cached_byte_get(uint8_t *param_1); /* 0x013f6174 */
uint64_t lens_comm_status_byte_read(uint8_t *param_1); /* 0x013f666c */
char lens_state_byte_current(void); /* 0x01406dcc */
uint8_t lens_state_byte_c(void); /* 0x01406df4 */
uint8_t lens_state_byte_b(void); /* 0x01406e00 */
int built_in_flash_create_service_task(unsigned int context); /* 0x014161bc */
int built_in_flash_shutdown_request(void); /* 0x014162b0 */
void touch_panel_contact_state(void *contacts); /* 0x01417734 */
void touch_panel_event_post(unsigned int code); /* 0x0141855c */
void touch_panel_gesture_step(unsigned int gesture, int *contacts); /* 0x01418b18 */
void touch_panel_report_dispatch(int *contacts); /* 0x014198a4 */
uint64_t fuji_display_configure(int64_t param_1, void *param_2); /* 0x0141a9c4 */
uint64_t fuji_native_panel_power(uint32_t param_1, uint32_t param_2, void *param_3); /* 0x0141ce48 */
void display_frame_commit(uint32_t param_1); /* 0x0142fab0 */
void vglib_install_osd_buffers(uint32_t layer, const void *geometry, uint64_t rle, uint64_t lengths, uint64_t zero, uint32_t present); /* 0x01477d7c */
int32_t vglib_present_osd(uint32_t param_1, uint32_t param_2); /* 0x01477fa0 */
int64_t vglib_image_node_create(int64_t attributes, uint8_t *pixels, uint16_t *size, int32_t format, uint32_t flag); /* 0x0147cdf0 */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x01480a24 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x0148f4a4 */
int32_t timer_delete_impl(uint32_t handle); /* 0x0148f6c8 */
uint32_t config_map_key(uint32_t key); /* 0x01494454 */
uint32_t config_read_byte(uint32_t key); /* 0x014944e0 */
uint32_t config_default_identity(void); /* 0x01494598 */
void config_write_byte(uint32_t key, uint32_t value); /* 0x014946c4 */
int64_t config_data_pointer(void); /* 0x01494898 */
uint64_t configuration_copy_text_16f(int64_t param_1); /* 0x014949b0 */
uint64_t configuration_copy_text_15c(int64_t param_1); /* 0x014949ec */
uint64_t config_reload_bank(uint32_t param_1); /* 0x01494a9c */
void config_save_range(uint32_t param_1, uint32_t param_2); /* 0x01494b34 */
void config_save_all(void); /* 0x01494b5c */
int32_t config_flash_commit_range(int64_t param_1, uint32_t param_2, uint64_t param_3); /* 0x01497c50 */
uint64_t fuji_native_settings_save(void); /* 0x0149a224 */
uint64_t fuji_native_settings_export(uint64_t param_1, uint32_t param_2, uint32_t param_3); /* 0x0149a7ac */
uint64_t fuji_native_settings_import(uint64_t param_1, uint32_t param_2, uint32_t param_3); /* 0x0149a904 */
void fuji_run_on_cpu(uint32_t param_1, uint32_t param_2, uint64_t param_3, int64_t param_4, char param_5); /* 0x0149d9ac */
int dispatch_device_notification(const void *packet); /* 0x0149e190 */
void fuji_current_task(void); /* 0x014c593c */
int32_t fuji_native_sleep(int32_t param_1); /* 0x014c5950 */
int rtos_queue_create(int id, const int *shape); /* 0x014c6248 */
int stock_task_queue_create(int id, const int *shape); /* 0x014c6248 */
int32_t fuji_send_message(int32_t param_1, uint16_t *param_2); /* 0x014c65c0 */
int dispatch_poll_message(unsigned int channel, struct configuration_message *output); /* 0x014c6744 */
void kernel_get_tick(uint32_t *tick); /* 0x014c6b88 */
int32_t get_time_ms(uint32_t *out); /* 0x014c6bf0 */
void lens_critical_enter(void); /* 0x014c8904 */
void lens_critical_exit(void); /* 0x014c8918 */
void lens_ring_lock(uint64_t param_1); /* 0x014c8a84 */
void lens_ring_unlock(uint64_t param_1, uint32_t param_2); /* 0x014c8ab0 */
void fuji_native_cache_clean(void); /* 0x014c8de4 */
uint64_t dma_cache_sync_range(void *address, uint64_t bytes); /* 0x014c8fd0 */
int fuji_native_map_memory(uint64_t address, uint64_t size, uint32_t flags); /* 0x014c9050 */
size_t strlen(const char *text); /* 0x014c9880 */
void fuji_copy(uint32_t *param_1, uint32_t *param_2, uint32_t param_3); /* 0x014c9a64 */
void memset_words(uint32_t *dst, uint32_t word, uint32_t words); /* 0x014c9c34 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x014ca838 */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x014cacb8 */
int32_t fuji_native_calendar_to_seconds(uint16_t *param_1); /* 0x014cae54 */
void event_log_mark(uint32_t code); /* 0x014d5760 */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x014d58d4 */
int overlay_unit_wait_loaded(unsigned int unit, int timeout); /* 0x014d80cc */
struct overlay_unit_table *overlay_unit_table(void); /* 0x014d9138 */
struct overlay_unit_record *overlay_unit_record(unsigned int unit); /* 0x014d9144 */
uint32_t fuji_native_post_input(uint32_t *param_1); /* 0x014da22c */
int fuji_settings_export_checked(const struct fuji_settings_request *request); /* 0x014da33c */
int fuji_settings_import_checked(const struct fuji_settings_request *request); /* 0x014da368 */
uint32_t movie_shutter_token_to_fine(uint32_t token); /* 0x014dcb08 */
void fuji_lens_aperture_native(void); /* 0x014dcb48 */
int32_t configuration_expand_flag_bits(uint32_t param_1); /* 0x014eaa78 */
uint32_t volume_remaining_files_after_reserve(uint32_t volume, uint32_t reserve); /* 0x014f21ec */
void configuration_copy_selected_words(int64_t param_1, int64_t param_2, int64_t *param_3, int32_t param_4); /* 0x015268d4 */
uint32_t configuration_find_threshold_bucket(uint32_t param_1); /* 0x01528e2c */
void config_read_byte_wrapper(void); /* 0x01530048 */
void config_write_byte_checked(int32_t param_1, uint8_t param_2); /* 0x0153005c */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x01530b54 */
_Bool lens_is_zoom_capable(void); /* 0x015321b8 */
_Bool lens_drive_ready(void); /* 0x015324c8 */
void lens_focus_position_send(uint64_t param_1, uint8_t param_2, uint8_t param_3, uint8_t param_4); /* 0x01533424 */
void af_lens_focus_drive_stop(void (*done)(void), int16_t target, uint8_t flag2, uint8_t flag3, uint8_t flag4, uint8_t flag7, uint8_t flag6, uint8_t flag8, uint8_t flag5, uint8_t flag12); /* 0x0153365c */
void af_lens_focus_drive(void (*done)(void), uint16_t speed, int16_t target, uint8_t positioned, uint8_t flag3, uint8_t flag4, uint8_t flag7, uint8_t flag6, uint8_t flag8, uint8_t flag5, uint8_t flag12); /* 0x01533710 */
void lens_state_save_and_notify(int32_t param_1); /* 0x015342b4 */
void lens_comm_status_read(uint32_t *param_1); /* 0x015347cc */
void lens_platform_value_get(void); /* 0x01534e1c */
void lens_id_get(void); /* 0x01534e88 */
_Bool lens_cfg_7200ae_is_1(void); /* 0x01534f70 */
_Bool lens_cfg_720315_is_1(void); /* 0x01534f98 */
int32_t lens_row_table_byte(int32_t param_1, uint32_t param_2, uint32_t param_3, int64_t param_4); /* 0x01535504 */
void lens_row_curve_expand(uint64_t param_1, uint32_t param_2, int32_t *param_3, int32_t *param_4); /* 0x01535704 */
int32_t lens_temperature_delta(int32_t param_1, uint64_t param_2, int32_t param_3, uint32_t param_4); /* 0x01535838 */
_Bool lens_code_validate(uint32_t param_1, int32_t param_2); /* 0x01535c58 */
uint16_t lens_f_number_x100(uint64_t param_1, int32_t param_2); /* 0x01535d48 */
void lens_aperture_value_x100(void); /* 0x01535e08 */
uint32_t lens_row_code_bound_for_code_upper(int32_t param_1, uint16_t param_2); /* 0x01536334 */
uint64_t lens_row_code_upper_bound(uint64_t param_1, int16_t param_2); /* 0x015363a8 */
uint32_t lens_row_code_bound_for_code_lower(int32_t param_1, uint16_t param_2); /* 0x015363e4 */
uint64_t lens_row_code_lower_bound(int32_t param_1, int16_t param_2); /* 0x01536494 */
_Bool lens_key_matches_state(int32_t param_1, int32_t param_2); /* 0x01536d80 */
void lens_row_config_halfword(int32_t param_1); /* 0x01536e54 */
int32_t lens_calibration_base_offset(int32_t param_1, int32_t param_2); /* 0x01536e78 */
uint32_t lens_row_table_value(int32_t param_1, int16_t param_2); /* 0x01536fa4 */
uint64_t lens_row_level_pair(uint64_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, uint16_t *param_6, uint16_t *param_7); /* 0x01537298 */
int32_t lens_temperature_compensate(int32_t param_1, uint32_t param_2, uint32_t param_3, int16_t param_4); /* 0x01537340 */
int32_t lens_row_level(int32_t param_1, uint32_t param_2); /* 0x0153792c */
void lens_row_table_value_default(uint64_t param_1); /* 0x01537aa4 */
int32_t lens_offset_adjust(int16_t param_1, int32_t param_2, int32_t param_3); /* 0x01537ad4 */
int32_t lens_convert_target(int32_t param_1, uint32_t param_2, int16_t param_3); /* 0x01537c3c */
void lens_position_tolerance(uint32_t param_1, int32_t param_2, uint32_t param_3, uint32_t param_4); /* 0x0153836c */
void lens_code_correct(uint64_t param_1, int32_t param_2, uint32_t param_3, uint32_t param_4, uint64_t param_5, uint64_t param_6, uint32_t param_7); /* 0x015393d8 */
void lens_calibration_offset(uint64_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint16_t *param_5, uint16_t *param_6); /* 0x015395b4 */
int32_t lens_calibration_level_term(int16_t param_1, uint32_t param_2, int32_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6); /* 0x01539678 */
_Bool lens_row_in_range(int32_t param_1); /* 0x015397bc */
_Bool lens_calibration_enabled(void); /* 0x0153ad68 */
uint32_t lens_position_to_distance_code(int16_t param_1, int32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6); /* 0x0153ad8c */
uint64_t lens_distance_code_to_position(uint32_t param_1, int32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6); /* 0x0153b3e0 */
uint16_t lens_position_to_distance_code_fractional(int16_t param_1, int32_t param_2, uint16_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6, uint32_t param_7); /* 0x0153b5cc */
int32_t lens_distance_code_to_position_interpolated(uint16_t param_1, int32_t param_2, uint16_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6, uint32_t param_7); /* 0x0153b980 */
void lens_position_convert_core(int32_t param_1, int32_t param_2, int32_t param_3, int32_t param_4, int16_t param_5, uint64_t param_6, uint64_t param_7, uint16_t param_8, int16_t param_9, uint64_t param_10, uint64_t param_11, uint32_t param_12, uint32_t param_13, int32_t param_14, uint32_t param_15, uint32_t param_16, int64_t *param_17, int32_t *param_18, int32_t *param_19); /* 0x0153cecc */
void af_lens_table_state_derive(void); /* 0x0153e2cc */
void af_lens_table_state_reset(void); /* 0x0153e38c */
void af_lens_table_initialize(int32_t); /* 0x0153e3dc */
void lens_calibration_56(uint64_t param_1, uint32_t param_2); /* 0x01545c54 */
void lens_calibration_54(uint64_t param_1, uint32_t param_2); /* 0x01546254 */
void lens_event_state_dispatch(int32_t param_1, uint32_t param_2); /* 0x015594b8 */
void lens_position_record_notify(int32_t *param_1); /* 0x01562e9c */
void lens_focus_move_to_position(int16_t param_1, int32_t param_2, int32_t param_3, uint32_t param_4); /* 0x01563070 */
_Bool lens_axis_ready_query(int32_t param_1, uint32_t param_2); /* 0x015633c0 */
_Bool lens_zoom_faulted(void); /* 0x01563498 */
_Bool lens_focus_faulted(void); /* 0x015634ec */
uint32_t lens_axis_fault_word(void); /* 0x01563508 */
void lens_focus_drive_current_frame(int32_t param_1); /* 0x015635b8 */
void lens_axis_state_event(uint32_t param_1); /* 0x0156368c */
void lens_slot_update(uint32_t param_1, int32_t param_2); /* 0x015637d0 */
void lens_slot_17_cancel(void); /* 0x01563968 */
void lens_command_dispatch(uint32_t param_1); /* 0x01563adc */
void lens_axis_hooks_run(void); /* 0x01563bec */
int32_t lens_axis_request(int32_t param_1); /* 0x01563c98 */
int32_t lens_axis_request_if_idle(int32_t param_1); /* 0x01563cf8 */
void lens_notify_position_event(int32_t param_1, uint32_t param_2); /* 0x01564130 */
void lens_comm_status_check_row(void); /* 0x01564374 */
void lens_move_request_reset(void); /* 0x015644fc */
void lens_zone_from_comm_status(uint32_t *param_1, uint16_t *param_2); /* 0x01564964 */
void lens_position_convert_saved_args(uint32_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, int16_t param_6); /* 0x01564ae0 */
_Bool lens_ident_record_matches(uint16_t *param_1); /* 0x01564f68 */
void lens_control_reset_position_state(void); /* 0x015655f4 */
void lens_backlash_history_record(uint32_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint16_t param_5, uint16_t param_6, uint16_t param_7, uint16_t param_8, uint16_t param_9, uint16_t *param_10, uint16_t *param_11, uint32_t param_12); /* 0x01565858 */
void lens_profile_trace_label(uint32_t param_1); /* 0x01565a7c */
void lens_focus_timer_set(int32_t param_1); /* 0x01565c4c */
void lens_caf_receive_latest_position(void); /* 0x01565cdc */
void lens_pending_pair_flush(void); /* 0x01565d80 */
void lens_event_pre_dispatch(uint32_t param_1, uint32_t param_2); /* 0x01565dd0 */
void lens_slot_15_complete(uint32_t param_1); /* 0x015666b8 */
void lens_slot_14_complete(void); /* 0x01566cd8 */
void lens_row_report(void); /* 0x01567dc4 */
void lens_iris_code_record(void); /* 0x01567fa0 */
void lens_send_command_16c3(void); /* 0x015684c0 */
void lens_zoom_state(void); /* 0x01568550 */
void lens_row_index(void); /* 0x01568564 */
uint32_t lens_focus_default_or_param(void); /* 0x01568578 */
uint32_t lens_row_index_checked(void); /* 0x015685b8 */
void lens_row_index_valid(void); /* 0x0156864c */
void lens_prepare_state_a(void); /* 0x01568660 */
void lens_iris_state(void); /* 0x01568770 */
void lens_iris_position_current(void); /* 0x015687ac */
void lens_iris_idle_check(void); /* 0x01568800 */
uint32_t lens_queue_send_16cb(uint64_t param_1, uint32_t param_2, uint32_t param_3); /* 0x01568ab4 */
uint32_t lens_queue_send_move_c(uint64_t param_1, uint32_t param_2, uint32_t param_3, uint16_t param_4, uint32_t param_5, uint32_t param_6, uint32_t param_7, uint32_t param_8); /* 0x01568d6c */
uint32_t lens_queue_send_move_a(uint64_t param_1, uint16_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6, uint32_t param_7); /* 0x01568ec4 */
uint64_t lens_queue_send_delta(uint64_t param_1, int16_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6, int32_t param_7, uint32_t param_8); /* 0x015690d0 */
uint32_t lens_queue_send_value_16d1(uint32_t param_1, uint32_t param_2); /* 0x0156930c */
uint32_t lens_send_prepare_special(uint64_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6); /* 0x01569848 */
uint64_t lens_send_prepare(uint64_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5, int32_t param_6); /* 0x01569900 */
void lens_queue_send_16f4_16fb(int32_t param_1, uint32_t param_2, uint32_t param_3); /* 0x01569d0c */
uint64_t lens_axis_ready_latch(void); /* 0x0156a494 */
uint32_t lens_calibration_temperature_c(void); /* 0x0156a5d0 */
uint32_t lens_queue_send_unit_update(uint32_t param_1, uint32_t param_2, uint32_t param_3); /* 0x0156a5f8 */
void lens_zone_query_zoom(int32_t *param_1, uint16_t *param_2); /* 0x0156af90 */
void lens_zone_query_impl(uint32_t *param_1, uint16_t *param_2); /* 0x0156afec */
uint32_t lens_control_initialize_task(void); /* 0x0156b090 */
void lens_handler_47(uint32_t param_1); /* 0x0156b2b8 */
_Bool lens_focus_word_matches(uint64_t param_1, int32_t param_2); /* 0x0156b834 */
void lens_position_convert(uint64_t param_1, uint32_t param_2, int32_t param_3, int32_t param_4, int16_t param_5, uint64_t param_6, uint64_t param_7); /* 0x0156b8fc */
uint32_t lens_fault_mask(void); /* 0x0156bb7c */
_Bool lens_focus_backlash_offset(uint64_t param_1, uint64_t param_2, int32_t param_3, int16_t *param_4); /* 0x0156c0e4 */
void lens_focus_snapshot_get(uint16_t *param_1); /* 0x0156c1d8 */
uint32_t lens_queue_send_16ee(uint32_t param_1); /* 0x0156c748 */
uint8_t lens_zoom_state_raw(void); /* 0x0156d0e4 */
uint32_t lens_row_index_raw(void); /* 0x0156d110 */
_Bool lens_focus_idle_raw(void); /* 0x0156d188 */
uint8_t lens_focus_state_raw(void); /* 0x0156d1c8 */
uint16_t lens_current_position(void); /* 0x0156d218 */
uint32_t lens_focus_direction_raw(void); /* 0x0156d224 */
_Bool lens_iris_idle_raw(void); /* 0x0156d250 */
uint8_t lens_iris_state_raw(void); /* 0x0156d290 */
void lens_code_primary(void); /* 0x0156d2d8 */
void lens_code_alternate(void); /* 0x0156d2f4 */
uint32_t lens_iris_f_number_current(void); /* 0x0156d310 */
uint32_t lens_iris_position_primary(void); /* 0x0156d32c */
uint32_t lens_iris_position_alternate(void); /* 0x0156d338 */
void lens_focus_position_request(uint64_t param_1, uint8_t param_2); /* 0x0156d5dc */
void lens_iris_reply_decode(int64_t param_1, int32_t param_2, uint32_t *param_3, uint32_t *param_4); /* 0x0156dcbc */
void lens_position_wait(uint32_t param_1); /* 0x0156de4c */
uint64_t lens_status_refresh(void); /* 0x0156de80 */
uint32_t lens_focus_position_read(uint8_t limit); /* 0x0156e5c0 */
void lens_status_and_position_refresh(void); /* 0x0156f978 */
void lens_drive_done_position_read(void); /* 0x0156ff58 */
void lens_drive_done_position_update(int32_t checked, int16_t direction, uint32_t kind); /* 0x0156fffc */
void lens_focus_backlash_update(void); /* 0x01570ca4 */
void lens_zoom_refresh(void); /* 0x01570fb0 */
uint64_t lens_focus_active_begin(void *param_1, uint64_t param_2, int32_t param_3); /* 0x015712b0 */
uint32_t lens_iris_position_query(void); /* 0x01571e74 */
uint32_t lens_focus_position_query(void); /* 0x01571f50 */
void lens_exposure_tables_refresh(void); /* 0x015723c0 */
void lens_drive_limit_distance(int16_t *param_1, int16_t param_2); /* 0x015742e8 */
uint64_t *graphics_context_get(void); /* 0x015cad3c */
uint64_t graphics_object_attribute_get(uint64_t param_1, int64_t param_2, uint32_t param_3, uint32_t *param_4); /* 0x015d1da0 */
uint8_t *graphics_large_node_take(void); /* 0x015d24dc */
int64_t graphics_heap_physical_to_virtual(int64_t param_1); /* 0x015d2e60 */
int64_t graphics_heap_virtual_to_physical(int64_t param_1); /* 0x015d2ed4 */
uint32_t graphics_attribute_apply(uint32_t param_1, int64_t param_2, uint64_t param_3, int32_t *param_4); /* 0x015d8a14 */
uint32_t graphics_attribute_apply_child_only(uint32_t param_1, int64_t param_2, uint64_t param_3, int32_t *param_4); /* 0x015d8cc0 */
int32_t graphics_object_unref(uint32_t param_1, int16_t *param_2); /* 0x015d94dc */
void graphics_object_destroy(int64_t *param_1); /* 0x015da9dc */
_Bool graphics_payload_submit(uint64_t param_1, uint64_t param_2); /* 0x015db4f0 */
uint32_t graphics_register_read_lanes(uint64_t param_1, uint64_t param_2); /* 0x015dba88 */
void graphics_register_write_lanes(uint32_t param_1, uint32_t param_2, uint32_t param_3); /* 0x015dbacc */
uint64_t graphics_register_init(void); /* 0x015dbcf0 */
void graphics_register_deinit(void); /* 0x015dbe10 */
void graphics_service_payload_messages(void); /* 0x015dc44c */
uint32_t graphics_start_event_tasks(void); /* 0x015dc600 */
uint64_t graphics_payload_create(void); /* 0x015dc6cc */
uint64_t graphics_payload_release(void); /* 0x015dc79c */
void* runtime_get_reentrancy(void); /* 0x015dfc30 */
void *malloc(size_t size); /* 0x015dfc40 */
void free(void *block); /* 0x015dfc50 */
extern const int film_sim_value_rows[26][4]; /* 0x01774cb8 */
extern const int *const setting_value_maps[3572]; /* 0x01bc82d8 */
extern uint8_t film_tables[]; /* 0x01c15b30 */
extern volatile uint32_t film_table_count; /* 0x01c43430 */
extern volatile int16_t lens_focus_position; /* 0x0225baa4 */
extern struct fm_menu_node *volatile menu_cursor; /* 0x023e9b90 */
extern volatile uint16_t lensdc_message; /* 0x02564088 */
extern const volatile uint32_t ui_focus_magnification_policy; /* 0x025a2570 */
extern volatile int16_t lens_focus_position_reply; /* 0x025a25a8 */
extern volatile uint32_t lcdc_publish_route; /* 0x025eb2c4 */
extern const volatile uint32_t ui_record_mode; /* 0x025ec9e0 */
extern const volatile uint32_t ui_focus_mode; /* 0x025ecaec */
extern const volatile uint32_t ui_display_mode; /* 0x025ecb9c */
extern const volatile uint32_t ui_lcd_evf_mode; /* 0x025ecbcc */
void section7_init(void); /* 0x0295ffa4 */
int menu_row_descriptor_get(uint32_t list, uint32_t row, uint32_t *descriptor); /* 0x02960668 */
int menu_node_row_descriptor_get(uint32_t unused, uint32_t setting, uint32_t row, uint32_t *descriptor); /* 0x02960a74 */
void menu_cursor_row_for_key_forward(void); /* 0x029610bc */
void menu_cursor_count_children_forward(void); /* 0x0296110c */
void menu_report_mode_query(void); /* 0x0296165c */
void config_3e68_slot_table_build(char *param_1); /* 0x0296681c */
uint32_t fuji_read_setting(void); /* 0x02969790 */
unsigned int menu_tree_count_children(int kind, const struct menu_node *node, const int *flags); /* 0x0296cad4 */
unsigned int menu_cursor_count_children(int kind); /* 0x0296cb78 */
int ui_menu_find_visible_child_index(int key, const struct menu_node *node, const int *flags, int skip_hidden); /* 0x0296cb9c */
int menu_cursor_row_for_key(int key, int skip_hidden); /* 0x0296ccac */
void menu_cursor_save_selection(int id); /* 0x0296ccd4 */
int ui_menu_cursor_move_by_page(unsigned int event, int report_option, unsigned int row_count); /* 0x0296d6ac */
int menu_cursor_handle_selection(int key, int arg, int value, int kind, int count, int extra); /* 0x0296db14 */
int menu_cursor_dispatch_event(int key, int arg, int count, int extra); /* 0x0296de64 */
int menu_rebuild_visible_rows(int mode, int action, int index, int kind); /* 0x0296e488 */
int ui_menu_rebuild_visible_rows(int first, int event, int arg, int direction); /* 0x0296e488 */
int menu_cursor_change_level(int key, int level, int arg, int code, int count); /* 0x0296e848 */
void fuji_native_ui_stack_select(uint64_t param_1, uint64_t param_2, uint16_t param_3); /* 0x0297117c */
uint32_t fuji_dispatch_setting(void); /* 0x02976fd0 */
uint32_t fuji_native_record_dispatch(void); /* 0x02981ce0 */
uint32_t fuji_native_menu_dispatch(void); /* 0x02985130 */
uint32_t fuji_native_playback_enter(void); /* 0x0298863c */
uint32_t fuji_native_s_rec_dispatch(void); /* 0x0298d5a0 */
void fuji_native_ui_stack_enter(int16_t param_1); /* 0x029a7648 */
void fuji_native_ui_stack_exit(int16_t param_1); /* 0x029a7738 */
void fuji_native_ui_stack_commit(int16_t param_1); /* 0x029a780c */
uint64_t fuji_native_psam_action(void); /* 0x02a33ee4 */
int menu_cancel_action(void); /* 0x02a5a8a4 */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02b1d050 */
int ui_sys_stop_timer(int handle); /* 0x02b1d130 */
_Bool fuji_native_ui_timer_active(uint64_t param_1); /* 0x02b1e3c8 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02b1e3f0 */
int ui_sys_background(int value); /* 0x02b1e570 */
void auto_power_off_timer_update(void); /* 0x02b1e8dc */
void fuji_native_fsm_trace(uint16_t param_1, uint16_t param_2, uint16_t param_3); /* 0x02b21894 */
int ui_sys_chroma(int channel, int chroma); /* 0x02b21a68 */
void fuji_record_prepare_mode(uint32_t param_1); /* 0x02b28c88 */
uint32_t ui_expansion_cancel_mask(uint32_t event); /* 0x02b2c538 */
uint32_t ui_record_s1(void); /* 0x02b2c78c */
void fuji_native_command_queue_append(int id, int argument1, int argument2, int argument3, int argument4, int machine_id, int event, int pending); /* 0x02b31234 */
int menu_event_post(uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7); /* 0x02b31234 */
void ui_enqueue_execution_command(int id, int argument1, int argument2, int argument3, int argument4, int machine_id, int event, int pending); /* 0x02b31234 */
_Bool fuji_native_command_queue_begin(uint32_t param_1); /* 0x02b312e0 */
_Bool fuji_native_mode_event_permitted(void); /* 0x02b34024 */
void fuji_native_queue_movie_mode_change(void); /* 0x02b39784 */
_Bool setting_14e_check(uint32_t param_1); /* 0x02b3efa4 */
void ui_apply_s1(uint32_t message); /* 0x02b5fc28 */
void setting_native_finish(uint32_t param_1); /* 0x02b77264 */
int ui_update_playback_copy_count(int action); /* 0x02b86878 */
int ui_state_00ca_event_00_state_0_01013fcc_helper_2(void); /* 0x02b8cd4c */
int ui_playback_redeye(int image); /* 0x02b8d250 */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x02b980b4 */
int ui_wifi_notify_request(int event,int value); /* 0x02b9ba60 */
int ui_mode_request_allowed(unsigned int request); /* 0x02ba2ac0 */
uint32_t fuji_native_transaction_begin(uint64_t param_1); /* 0x02ba5750 */
void setting_native_show_screen(uint32_t param_1, int32_t param_2); /* 0x02baa164 */
void fuji_native_set_osd_screen(uint32_t param_1, uint64_t param_2); /* 0x02baaa3c */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x02bae5e8 */
void ui_trace_record_operation_status(int index); /* 0x02bb077c */
void ui_normalize_and_trace_return_status(int *request); /* 0x02bb0860 */
int32_t fuji_network_function_active(int32_t param_1); /* 0x02bb4bec */
uint64_t fuji_background_transfer_control(int32_t param_1, int32_t param_2); /* 0x02bb748c */
void ui_shutter_menu_refresh(void); /* 0x02bb86ec */
void setting_native_transition_to(uint32_t param_1); /* 0x02bbc0a4 */
void setting_native_transition_from(int32_t param_1); /* 0x02bbc8c0 */
void menu_setting_commit(uint32_t setting, uint32_t row_key, uint32_t source, uint32_t a3); /* 0x02bc18bc */
void fuji_setting_command_simple(void); /* 0x02bc1990 */
void menu_submit_action(int action, int reason); /* 0x02bc1bd8 */
void setting_native_resume(void); /* 0x02bc2e2c */
void menu_select_publish_fn(void); /* 0x02bc38b0 */
void menu_select_publish_fn2(void); /* 0x02bc3fc0 */
void setting_native_reply_first(int32_t param_1); /* 0x02bd77b0 */
void ui_api_sys_set_dirname(void); /* 0x02bdc624 */
uint32_t fuji_native_menu_open_root(uint32_t param_1, int32_t param_2); /* 0x02bdf75c */
void fuji_native_menu_prepare_root(void); /* 0x02bdfb28 */
void setting_native_reply_second(int32_t param_1); /* 0x02be461c */
int menu_setting_validity(int mode, int setting, int row); /* 0x02bf90ac */
void ui_menu_update_input_state(int key, int arg, int code, int id); /* 0x02bf9654 */
int menu_setting_value_get(int setting); /* 0x02c0786c */
extern uint32_t menu_choice_availability(uint32_t setting, uint32_t choice_key); /* 0x02c0e9d0 */
int menu_rebuild_selected_key(int mode, int action, int index, int setting); /* 0x02c25688 */
int32_t xm5_file_write_sync(char *path, uint32_t mode, const void *buf, uint32_t len); /* 0x02c29300 */
void ui_flush_debug_log(void); /* 0x02c2945c */
void sdhost_submit_request(uint32_t request_code, void *buffer, uint32_t byte_count, uint32_t controller, uint32_t request_mode); /* 0x02c2f554 */
void usb_controller_write_c408(void); /* 0x02c30938 */
uint8_t usb_bus_speed(void); /* 0x02c30a98 */
void usb_set_device_address(uint32_t param_1); /* 0x02c30c18 */
void usb_apply_configuration(int64_t param_1); /* 0x02c30c9c */
uint64_t usb_device_address(void); /* 0x02c31650 */
uint8_t usb_active_configuration(void); /* 0x02c31670 */
uint8_t usb_device_state(void); /* 0x02c3167c */
uint32_t usb_set_configuration_request(int32_t param_1); /* 0x02c346c8 */
int32_t usb_get_descriptor_request(int32_t param_1, uint64_t param_2, uint16_t *param_3); /* 0x02c34828 */
void usb_device_descriptor_build(int64_t *param_1, uint16_t *param_2, int32_t param_3); /* 0x02c351f8 */
uint32_t usb_config_descriptor_build(int64_t *param_1, uint16_t *param_2, int32_t param_3, int32_t param_4, uint8_t param_5); /* 0x02c3533c */
uint64_t usb_device_qualifier_build(int64_t *param_1, uint16_t *param_2); /* 0x02c3591c */
uint64_t usb_other_speed_config_build(uint64_t *param_1, uint16_t *param_2, int32_t param_3, int32_t param_4); /* 0x02c35980 */
void usb_bos_descriptor_build(int64_t *param_1, uint16_t *param_2, int32_t param_3); /* 0x02c35b3c */
void usb_commit_class_mode(uint32_t param_1); /* 0x02c383e0 */
uint64_t usb_debug_command_callback(uint64_t param_1); /* 0x02c3d4a0 */
int ptp_print_file_id(char *output,int file_id); /* 0x02c53204 */
int ptp_read_device_status(void); /* 0x02c53e74 */
void ptp_read_job_status(void); /* 0x02c540e0 */
void ptp_process_dps_request(void); /* 0x02c54158 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x02c54bf0 */
uint64_t fuji_jpeg_scale_start(uint64_t *param_1); /* 0x02c57f10 */
void fuji_jpeg_scale_stop(void); /* 0x02c58618 */
void fuji_jpeg_decode_start(int64_t param_1, uint32_t param_2); /* 0x02c7695c */
void fuji_jpeg_decode_stop(void); /* 0x02c769c8 */
void fuji_jpeg_encode_stop(void); /* 0x02c76c3c */
void fuji_jpeg_encode_start(int64_t param_1, int32_t param_2); /* 0x02c76ca4 */
void fuji_jpeg_encode_setup(void); /* 0x02c770e8 */
void fuji_jpeg_encode_init(void); /* 0x02c77180 */
void fuji_jpeg_encode_deinit(void); /* 0x02c7721c */
void fuji_native_record_stop(uint32_t *param_1); /* 0x02caa294 */
void fuji_record_setparam(uint64_t *param_1); /* 0x02caa368 */
void fuji_record_focus_step(uint32_t *param_1); /* 0x02caa7ec */
void fuji_record_focus_position(uint16_t *param_1); /* 0x02caa84c */
void fuji_record_afon(uint32_t *param_1); /* 0x02caac64 */
void fuji_record_trace(uint64_t param_1); /* 0x02cabbcc */
void uilib_command_send(uint16_t *param_1); /* 0x02cb03dc */
uint32_t configuration_service_exchange_flags(uint16_t *param_1); /* 0x02cc5d18 */
uint32_t configuration_service_select_mode(uint16_t *param_1); /* 0x02cc61c8 */
uint64_t configuration_service_pack_options(void); /* 0x02cc633c */
uint32_t configuration_service_read_options(uint16_t *param_1); /* 0x02cc6358 */
uint64_t configuration_service_exchange_device9(int64_t param_1); /* 0x02cc65ac */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x02d0e230 */
int record_find_parameter_task(const char *task); /* 0x02d0e2dc */
int record_route_memory_message(int notification,int argument); /* 0x02d31a80 */
void record_import_memory_frame_payloads(void); /* 0x02d34280 */
void *recf_save_entry_get(void *picture, uint32_t volume, uint32_t type, uint32_t format, int32_t *entry); /* 0x02d43204 */
int still_jpeg_encode_start(void *context, const uint8_t *params, const uint8_t *descriptor, void *arg3, uint32_t *status, void *arg5); /* 0x02d46aa4 */
uint64_t still_exif_build(void *shot, const uint8_t *info, uint8_t *output, uint64_t extra); /* 0x02d4dd48 */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x02d78ab4 */
void record_current_clone_id_error(int index); /* 0x02d94258 */
void record_current_frame_id_error(int index); /* 0x02d94878 */
void record_current_report_unknown_error(void); /* 0x02d953f8 */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x02da7e04 */
int32_t record_still_preview_resize_stage(int64_t *param_1); /* 0x02db3e64 */
int32_t record_still_develop_sequencer(int64_t *param_1, int32_t param_2, uint32_t param_3); /* 0x02db4ba4 */
int still_compress(void *context, int primary, int secondary); /* 0x02db4ba4 */
int still_exif_head(void *context, unsigned int image, unsigned int sub); /* 0x02db5394 */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x02dc609c */
void usb_debug_enabled_latch_set(void); /* 0x02dc6f8c */
void reccf_get_develop_para_wb_shift(uint32_t param_1, uint32_t *param_2); /* 0x02dd265c */
void reccf_set_develop_para_wb_shift(uint32_t param_1, uint32_t *param_2); /* 0x02dd2768 */
void usb_store_word_58cc_if_changed(int32_t param_1, int32_t param_2); /* 0x02dfbe20 */
void usb_store_word_5a44_if_changed(int32_t param_1); /* 0x02dfbea8 */
void usb_post_event_message(uint32_t param_1, uint32_t param_2); /* 0x02e0218c */
void usb_post_message_9409(uint32_t param_1, uint32_t param_2); /* 0x02e02688 */
int32_t usb_vbus_attach_check(void); /* 0x02e02d20 */
void usb_vbus_line_clear(void); /* 0x02e02d6c */
uint32_t usb_vbus_change_handler(void); /* 0x02e02d88 */
void usb_post_message(uint8_t param_1, uint16_t param_2, uint32_t param_3, uint64_t param_4); /* 0x02e0319c */
void usb_post_connect_message(uint64_t param_1, uint64_t param_2); /* 0x02e032a0 */
void usb_post_disconnect_message(uint64_t param_1, uint64_t param_2); /* 0x02e032c4 */
_Bool usb_debug_event_name_callback(uint64_t param_1, uint64_t param_2); /* 0x02e03fd8 */
int still_nr_group1(void *context, void *out); /* 0x02e997f4 */
void movie_resolve_aspect(uint32_t profile, uint16_t *aspect); /* 0x02ef2078 */
int32_t config_signed_byte_table_a(uint32_t param_1, int32_t param_2, int32_t param_3, int32_t param_4); /* 0x02f8e05c */
int32_t config_signed_byte_table_b(uint32_t param_1, int32_t param_2, int32_t param_3, int32_t param_4); /* 0x02f8e0d0 */
void lens_target_correction_thunk(void); /* 0x02f8eee8 */
int32_t lens_target_correction(uint64_t param_1, uint64_t param_2, int16_t param_3, uint32_t param_4, uint32_t param_5, int32_t param_6); /* 0x02fe6668 */
void lens_prepare_state_b_set(uint32_t param_1); /* 0x03042144 */
void config_a8_gate(void); /* 0x0307fd90 */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x030b5dd4 */
struct AfResultRecord *af_result_current(void); /* 0x030b81c0 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x030b9638 */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x030b9690 */
struct AfResultRecord *af_result_work_slot(int32_t id); /* 0x030b98ec */
uint16_t af_result_ring_counter(void); /* 0x030be620 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x030be62c */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x030be980 */
void af_group_select_target(uint32_t *param_1, uint8_t *param_2, uint32_t *param_3, int32_t *param_4, uint16_t *param_5, uint64_t *param_6, int32_t param_7, uint64_t param_8); /* 0x030dedd4 */
void af_nms_and_select(uint64_t param_1, uint64_t *param_2, int64_t *param_3); /* 0x030dff2c */
void report_redeye_unexpected_error(void); /* 0x030e4360 */
void run_redeye_task(void); /* 0x030e4394 */
extern void *film_table_hardware[7]; /* 0x04bd9e38 */
extern void *film_table_sources[7]; /* 0x04bf13b8 */
void uilib_draw_af_box(uint32_t mode, int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t arm_width, int16_t arm_height, uint16_t thickness, const uint8_t *rgb, uint8_t alpha); /* 0x04ea47ac */
void uilib_draw_overlays(void); /* 0x04eb4258 */
uint64_t uilib_image_node_destroy(int64_t node); /* 0x0528af50 */
uint64_t uilib_image_node_show(int64_t node, uint8_t visible); /* 0x0528b170 */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x0528c7e8 */
int metadata_write_raf_tags(void *destination, const void *source); /* 0x056dd8b0 */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits, void *state, void *out); /* 0x056deb08 */

#endif /* FM_AARCH64_API_GENERATED_H */
