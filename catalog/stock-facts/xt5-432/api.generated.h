/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>


uint32_t tx_queue_receive(void *queue, void *destination, uint32_t wait); /* 0x00043240 */
uint32_t tx_queue_send(void *queue, void *message, uint32_t wait); /* 0x000435b4 */
uint32_t tx_thread_create(void *thread, const char *name, void (*entry)(uint32_t), uint32_t input, void *stack, uint32_t stack_size, uint32_t priority, uint32_t preempt_threshold, uint32_t time_slice, uint32_t auto_start); /* 0x000442a0 */
uint32_t tx_thread_delete(void *thread); /* 0x00044490 */
uint32_t tx_thread_terminate(void *thread); /* 0x0004720c */
unsigned tx_time_get(void); /* 0x000476f4 */
uint32_t tx_timer_create(void *timer, const char *name, void (*expiration)(uint32_t), uint32_t input, uint32_t initial_ticks, uint32_t reschedule_ticks, uint32_t auto_activate); /* 0x000477f8 */
uint32_t tx_timer_deactivate(void *timer); /* 0x000478e8 */
uint32_t tx_timer_delete(void *timer); /* 0x00047a14 */
uint32_t tx_queue_create_checked(void *queue, const char *name, uint32_t message_words, void *area, uint32_t area_bytes, uint32_t control_bytes); /* 0x00049020 */
uint32_t tx_queue_delete(void *queue); /* 0x00049178 */
int32_t uisys_post(uint32_t function, uint32_t argument); /* 0x00055fbc */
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
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x0113a018 */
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
const char *ui_name_err(int value); /* 0x0118fbe4 */
const char *ui_name_ui_setp_kind(int value); /* 0x01193b8c */
const char *ui_name_ui_beep(int value); /* 0x01193c64 */
const char *ui_name_key_state(int value); /* 0x011daff8 */
void ui_request_set(unsigned int id, unsigned int setting, unsigned int key, unsigned int kind, unsigned int operation); /* 0x012e6748 */
void ui_report_api_error(const char *message); /* 0x012e7fd8 */
void ui_commit_pending_frame_mode(void); /* 0x01307940 */
int ui_requests_pending(int kind); /* 0x01313fc4 */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x0138494c */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x01384fe8 */
int built_in_flash_create_service_task(unsigned int context); /* 0x01415ecc */
int built_in_flash_shutdown_request(void); /* 0x01415fdc */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x01481a78 */
int32_t get_time_ms(uint32_t *out); /* 0x014c75c0 */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x014d62a4 */
void *malloc(size_t size); /* 0x015e1c60 */
extern volatile uint32_t ui_record_mode; /* 0x025bcb88 */
int ui_shooting_request_dispatch(void); /* 0x0295cddc */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02aec6d0 */
int ui_sys_stop_timer(int handle); /* 0x02aec7b0 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02aeda70 */
int ui_sys_background(int value); /* 0x02aedbf0 */
void ui_enqueue_execution_command(int id, int argument1, int argument2, int argument3, int argument4, int machine_id, int event, int pending); /* 0x02b002a4 */
int ui_update_playback_copy_count(int action); /* 0x02b572e8 */
int ui_state_00ca_event_00_state_0_01013fcc_helper_2(void); /* 0x02b5d910 */
int ui_playback_redeye(int image); /* 0x02b5de14 */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x02b68c78 */
int ui_wifi_notify_request(int event,int value); /* 0x02b6c660 */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x02b7ef08 */
void ui_normalize_and_trace_return_status(int *request); /* 0x02b80f60 */
unsigned int ui_property_current_option(unsigned int setting); /* 0x02bd5cb8 */
int ui_setting_availability(int setting, int key); /* 0x02bdcbfc */
void ui_flush_debug_log(void); /* 0x02bf55b8 */
int ptp_print_file_id(char *output,int file_id); /* 0x02c1f5c4 */
int ptp_read_device_status(void); /* 0x02c20234 */
void ptp_read_job_status(void); /* 0x02c204a0 */
void ptp_process_dps_request(void); /* 0x02c20518 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x02c20fb0 */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x02cdb1b0 */
int record_find_parameter_task(const char *task); /* 0x02cdb25c */
int record_route_memory_message(int notification,int argument); /* 0x02cff8e8 */
void record_import_memory_frame_payloads(void); /* 0x02d0210c */
long long display_set_geometry(unsigned slot, const void *geom); /* 0x02d07b8c */
uint64_t still_exif_build(void *shot, void *info, void *buffer, uint64_t x3); /* 0x02d1bd10 */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x02d46af8 */
void record_current_clone_id_error(int index); /* 0x02d622a0 */
void record_current_frame_id_error(int index); /* 0x02d628c0 */
void record_current_report_unknown_error(void); /* 0x02d63440 */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x02d75e74 */
int still_exif_head(void *ctx, unsigned image, unsigned sub); /* 0x02d8340c */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x02d940ec */
uint32_t af_movie_tick_waiting(void); /* 0x02ee9380 */
uint32_t af_movie_tick_measuring(void); /* 0x02ee93b4 */
uint32_t af_movie_measure_begin(void); /* 0x02ee94a8 */
extern volatile uint8_t movie_recording_state; /* 0x039501d4 */
extern volatile uint8_t af_movie_tracking_sensitivity; /* 0x044ce424 */
extern volatile uint32_t af_movie_lens_command_result; /* 0x0482e1c0 */
extern volatile uint32_t af_movie_measure_status; /* 0x0482e568 */
extern volatile uint16_t af_movie_state; /* 0x04a26b30 */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits_out, void *state_out, void *out); /* 0x0569eb08 */

#endif /* FM_AARCH64_API_GENERATED_H */
