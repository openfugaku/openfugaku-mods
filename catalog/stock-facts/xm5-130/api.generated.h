/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;
struct fm_menu_node;
struct menu_node;
struct menu_report;
struct overlay_unit_record;
struct overlay_unit_table;
struct reset_section;
struct reset_table;
struct sd_controller_request;

void reset_dispatch_core(uint64_t core); /* 0x00002924 */
uint64_t reset_copy_loader(void); /* 0x00002eb0 */
uint64_t reset_clear_loader_bss(void); /* 0x00002ef8 */
uint64_t reset_load_section(uint32_t id); /* 0x00002f30 */
uint64_t reset_clear_os_bss(void); /* 0x0000302c */
uint16_t reset_cached_boot_flags(void); /* 0x00003080 */
int32_t reset_install_section_table(struct reset_table *table); /* 0x000030d0 */
struct reset_section *reset_find_section(uint32_t id); /* 0x000030ec */
uint32_t reset_table_maintenance(void); /* 0x00003130 */
void reset_set_ram_boot(uint32_t enabled); /* 0x0000314c */
uintptr_t reset_flash_address(uint32_t offset); /* 0x0000aa68 */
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
int stock_task_start(int id); /* 0x0008c104 */
int can_act(int tskid); /* 0x0008c2fc */
int can_wup(int tskid); /* 0x0008c390 */
int chg_pri(int tskid, int pri); /* 0x0008c434 */
int stock_task_create(int id, const void *descriptor); /* 0x0008dec0 */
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
int stock_task_set_cores(int id, unsigned int mask); /* 0x00097b58 */
void boot_monitor_select_security_state(void); /* 0x0009a290 */
extern const uint32_t boot_monitor_lower_a64_sync_vector; /* 0x0009bc00 */
void loader_save_os_handoff(uintptr_t os_entry, const void *handoff); /* 0x0009c308 */
void loader_initialize_and_call_os(uintptr_t argument); /* 0x0009c338 */
int memcmp(const void *a, const void *b, size_t n); /* 0x0009ceb0 */
int sd_card_send_cmd0(uint32_t controller); /* 0x0092e0c8 */
int sd_card_send_cmd55(uint32_t controller, void *response_buffer, uint32_t argument_low, uint32_t argument_high); /* 0x0092e104 */
int sd_card_send_acmd41(uint32_t controller, void *response_buffer, const uint32_t *argument); /* 0x0092e144 */
uint32_t sd_card_initialize_ordinary(uint32_t device, uint64_t *capacity_bytes); /* 0x0092e5b8 */
uint64_t sd_read_request(uint32_t controller, uint32_t *response, uint32_t command_argument, uint64_t transfer_bytes, uintptr_t buffer, uint32_t transfer_context); /* 0x0092f8dc */
uint64_t sd_write_request(uint32_t controller, uint32_t *response, uint32_t command_argument, uint64_t transfer_bytes, uintptr_t buffer, uint32_t transfer_context); /* 0x0092f9c0 */
void sd_select_lba_request(uint32_t device, void *response, uint64_t buffer_address, uint32_t transfer_sectors, uint64_t transfer_bytes, uint32_t lba, uint32_t ocr_ccs, uint32_t direction); /* 0x0092faa4 */
int storage_read_blocks(uint32_t device, uint32_t lba, uint64_t sector_count, void *buffer); /* 0x009306c8 */
int storage_write_blocks(uint32_t device, uint32_t lba, uint64_t sector_count, const void *buffer); /* 0x009308fc */
void sd_controller_event_callback(uint32_t controller, uint32_t channel, uint32_t request_mode); /* 0x009325e8 */
uint32_t sd_wait_controller_completion(uint32_t controller, uint32_t timeout_ticks, uint32_t *completion_status, uint32_t channel); /* 0x0093299c */
int sd_controller_execute_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, uint16_t *response); /* 0x00932b24 */
int sd_wait_transfer_event(uint32_t controller, uint32_t timeout_ticks, uint32_t *event_status, uint32_t request_mode); /* 0x00932d14 */
int sd_controller_pio_transfer(uint32_t controller, const struct sd_controller_request *request, uint64_t unused_argument_3, uint16_t *response, uint64_t unused_argument_5, uint64_t bytes_remaining, uint64_t unused_argument_7, uintptr_t buffer_position, uint32_t direction, uint32_t unused_argument_10); /* 0x00932eac */
uint64_t sd_controller_pio_read_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, void *response, uint32_t unused_argument_5, uint64_t bytes_remaining, uint32_t transfer_context, uintptr_t buffer); /* 0x009334c4 */
uint64_t sd_controller_pio_write_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, void *response, uint32_t unused_argument_5, uint64_t bytes_remaining, uint32_t transfer_context, uintptr_t buffer); /* 0x0093359c */
int sd_controller_set_block_count(uint32_t controller, uint32_t block_count); /* 0x00933a28 */
int sd_controller_initialize(uint32_t controller, int32_t *interface_mode); /* 0x0093446c */
int sd_controller_issue_request(uint32_t controller, uint32_t request_word); /* 0x009352b4 */
void sd_controller_read_data_port(uint32_t controller, uint32_t channel, uint8_t *buffer, uint64_t byte_count); /* 0x00935988 */
void sd_controller_write_data_port(uint32_t controller, uint32_t channel, const uint8_t *buffer, uint64_t byte_count); /* 0x00935a54 */
void sd_controller_write_block_count(uint32_t controller, uint16_t block_count); /* 0x00936388 */
uint64_t sd_media_read_blocks(uint32_t device, uint32_t lba, uint32_t sectors, void *buffer); /* 0x00954cec */
uint64_t sd_media_write_blocks(uint32_t device, uint32_t lba, uint32_t sectors, const void *buffer); /* 0x00954d04 */
int media_probe_boot_sector(uint32_t device, uint32_t media_device, uint8_t *sector_buffer); /* 0x009553e0 */
int storage_dispatch_read(uint32_t device, uint32_t lba, uint32_t sectors, void *buffer); /* 0x0095678c */
int storage_dispatch_write(uint32_t device, uint32_t lba, uint32_t sectors, const void *buffer); /* 0x009568ac */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x011c2914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x011c299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011c29dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x011c2aec */
unsigned int media_drive_kind_get(int slot); /* 0x011c2fa4 */
int media_read_sectors(unsigned int lba, unsigned int count, void *buffer); /* 0x011c35d0 */
unsigned int mbr_first_start_lba(const unsigned char *sector); /* 0x011c3668 */
int fs_dir_open(const char *path, int *directory); /* 0x011e25d0 */
int fs_dir_read(int drive, int directory, void *entry); /* 0x011e2650 */
int fs_dir_close(int directory); /* 0x011e2748 */
int fs_path_mkdir(const char *path); /* 0x011e2768 */
int fs_file_open(const char *path, int mode, int *fd); /* 0x011e2a80 */
int fs_file_read(int fd, unsigned size, void *buffer, unsigned *done); /* 0x011e2b90 */
int fs_file_write(int fd, unsigned size, const void *buffer, unsigned *done); /* 0x011e2bc4 */
int fs_file_close(int fd); /* 0x011e2bf8 */
int fs_file_seek(int fd, long long offset, int whence); /* 0x011e2c4c */
int fs_path_unlink(const char *path); /* 0x011e2c70 */
int stock_file_open(int kind, const char *path, uint32_t mode, void *callback, uint32_t *handle_out); /* 0x011e3814 */
int stock_dir_open(const char *path, uint32_t *handle_out); /* 0x011e453c */
int stock_dir_read(uint32_t handle, void *entry_out); /* 0x011e4690 */
int stock_dir_close(uint32_t handle); /* 0x011e4798 */
int stock_file_delete(int kind, const char *path); /* 0x011e4880 */
int stock_file_write(const char *path, const void *buffer, int size, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument); /* 0x011e49d4 */
int stock_handle_write(int kind, const void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *done); /* 0x011e4e48 */
int stock_handle_close(int kind, uint32_t handle, void *callback, void *argument); /* 0x011e5510 */
int stock_handle_close_delete(int kind, uint32_t handle, void *callback, void *argument); /* 0x011e56b8 */
int stock_file_read_async(const char *path, void *buffer, unsigned int size, unsigned long long offset, void (*callback)(unsigned long long, unsigned int, int), unsigned long long argument, unsigned long long reserved); /* 0x011e5878 */
unsigned int media_state_get(unsigned long slot); /* 0x011eb3e8 */
void xm5_set_setting(uint32_t id, uint32_t value); /* 0x011f3778 */
int menu_setting_get_raw(int setting, int index); /* 0x011f37a0 */
uint32_t xm5_get_setting(uint32_t id, uint32_t arg); /* 0x011f37a0 */
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child); /* 0x011f3d84 */
int menu_report_mode_select(void); /* 0x011f467c */
void ui_menu_collect_current_report(struct menu_report *report); /* 0x011f517c */
void ui_menu_snapshot_current_report(int index); /* 0x011f52e4 */
int ui_menu_get_report_result(void); /* 0x011f5374 */
int ui_menu_get_report_field_04(void); /* 0x011f53a0 */
int ui_menu_get_report_field_08(void); /* 0x011f53cc */
int ui_menu_get_current_setting_id(void); /* 0x011f53f8 */
int menu_setting_value_map(unsigned int setting, int value, int mode, int kind); /* 0x011f5bd8 */
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x011fa6e4 */
uint32_t ui_validate_shutter_setting(uint32_t mode, uint32_t id, uint32_t token); /* 0x011fb308 */
const char *ui_name_mode_record(int value); /* 0x01202e94 */
const char *ui_name_mode_wb_com(int value); /* 0x01203a90 */
const char *ui_name_mode_focus(int value); /* 0x01203c1c */
const char *ui_name_mode_contrast(int value); /* 0x012044c4 */
const char *ui_name_mode_drange(int value); /* 0x01204a1c */
const char *ui_name_mode_through_exp_prev(int value); /* 0x012056f4 */
const char *ui_name_mode_through_wb_prev(int value); /* 0x0120572c */
const char *ui_name_mode_multi_expo(int value); /* 0x01205764 */
const char *ui_name_af_area_pattern(int value); /* 0x01205b10 */
const char *ui_name_mode_disp(int value); /* 0x01207e7c */
const char *ui_name_mode_lcdevf(int value); /* 0x012082c8 */
const char *ui_name_mode_shutter_volume(int value); /* 0x01208398 */
const char *ui_name_mode_mf_assist_peaking_strength(int value); /* 0x0120880c */
const char *ui_name_mode_advfilter(int value); /* 0x0120930c */
const char *ui_name_mode_standby(int value); /* 0x01209434 */
const char *ui_name_mode_manner(int value); /* 0x012094cc */
const char *ui_name_mode_quick_init(int value); /* 0x01209708 */
const char *ui_name_mode_eye_sensor(int value); /* 0x01209740 */
const char *ui_name_mode_leq(int value); /* 0x01209834 */
const char *ui_name_mode_colorspace(int value); /* 0x01209a30 */
const char *ui_name_mode_lens_conv_setting(int value); /* 0x01209d98 */
const char *ui_name_mode_rec_nd_filter(int value); /* 0x01209de4 */
const char *ui_name_mode_lens_dist(int value); /* 0x01209e68 */
const char *ui_name_mode_media_write(int value); /* 0x0120a4bc */
const char *ui_name_mode_live_view(int value); /* 0x0120a51c */
const char *ui_name_mode_finder_zoom(int value); /* 0x0120a610 */
const char *ui_name_ui_red_eye_status(int value); /* 0x01225e94 */
const char *ui_name_ui_rec_status(int value); /* 0x0122649c */
const char *ui_name_ui_ret(int value); /* 0x012277fc */
const char *ui_name_frame_scene(int value); /* 0x0122a344 */
const char *ui_name_ui_play_pic_search(int value); /* 0x0122a6c4 */
const char *ui_name_wifi_notify_remote(int value); /* 0x0122b284 */
const char *ui_name_err(int value); /* 0x01255048 */
const char *ui_name_ui_setp_kind(int value); /* 0x01259a2c */
const char *ui_name_ui_beep(int value); /* 0x01259b04 */
const char *ui_name_key_state(int value); /* 0x012bdd08 */
int menu_setting_get_raw_impl(int setting, int index); /* 0x012fea64 */
int ui_setting_get_current_profile_value(int setting, int index); /* 0x012fea64 */
void ui_setting_set_current_profile_value(int setting, int value, int flag); /* 0x013d7094 */
int ui_read_scan_backup(void *buffer, unsigned int index); /* 0x013dcf24 */
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind); /* 0x013e7f70 */
struct fm_menu_node *menu_registry_lookup(int id); /* 0x013e8248 */
int menu_msg_send(uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4); /* 0x013e9ae0 */
void ui_report_api_error(const char *message); /* 0x013eb374 */
int ui_send_event_payload(unsigned int key, int arg, const void *payload); /* 0x013eb64c */
uint32_t movie_shutter_special_mode(void); /* 0x014148b8 */
uint64_t settings_apply_after_write(uint64_t argument); /* 0x014369e8 */
uint32_t movie_shutter_token_offset(void); /* 0x0143c198 */
void xm5_fe_channel_enable(uint64_t a0, uint64_t a1, uint64_t a2); /* 0x0146e934 */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x0149381c */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x0149426c */
int flash_erase(uint64_t destination, uint32_t size, uint32_t wait); /* 0x0149429c */
uint64_t flash_window_address(uint32_t offset); /* 0x01494448 */
int32_t xm5_i2c_read(void *desc, uint32_t nw, const void *wbuf, uint32_t nr, void *rbuf); /* 0x0149c294 */
void *xm5_i2c_sel(uint32_t index); /* 0x0149c3e8 */
int stock_status_lamp_stop(uint32_t channel); /* 0x014e77c4 */
int stock_status_lamp_set(uint32_t channel, uint32_t mode, uint32_t on_ms, uint32_t off_ms); /* 0x014e7910 */
int fuji_native_rtc_read(unsigned char out[6], unsigned int *seconds); /* 0x014f0468 */
int built_in_flash_create_service_task(unsigned int context); /* 0x01526b60 */
int built_in_flash_shutdown_request(void); /* 0x01526c70 */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x0159256c */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x015a109c */
int32_t timer_delete_impl(uint32_t handle); /* 0x015a12c0 */
uint32_t config_map_key(uint32_t key); /* 0x015a60c4 */
uint32_t config_read_byte(uint32_t key); /* 0x015a6150 */
void config_write_byte(uint32_t key, uint32_t value); /* 0x015a6334 */
void usbh_xhci_isr(void); /* 0x015d27c8 */
unsigned int usbh_completion_error(unsigned int code); /* 0x015d2b74 */
void usbh_td_complete(uint64_t *td, uint64_t error, uint64_t length); /* 0x015d2bdc */
uint32_t *usbh_msg_alloc(int from_isr); /* 0x015d2dd8 */
int usbh_task_post(uint32_t *message); /* 0x015d46e8 */
void usbh_xhci_run(void); /* 0x015d4d78 */
uint64_t usbh_xhci_event_peek(void); /* 0x015d4de0 */
int stock_task_queue_create(int id, const int *shape); /* 0x015d8ef8 */
void kernel_get_tick(uint32_t *tick); /* 0x015d9880 */
int32_t get_time_ms(uint32_t *out); /* 0x015d98e8 */
size_t strlen(const char *text); /* 0x015dc574 */
void *xm5_memcpy(void *dst, const void *src, uint64_t n); /* 0x015dc758 */
void memset_words(uint32_t *dst, uint32_t word, uint32_t words); /* 0x015dc928 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x015dd52c */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x015dd9ac */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x015e85ec */
int overlay_unit_wait_loaded(unsigned int unit, int timeout); /* 0x015eb15c */
struct overlay_unit_table *overlay_unit_table(void); /* 0x015ec5ac */
struct overlay_unit_record *overlay_unit_record(unsigned int unit); /* 0x015ec5b8 */
int dispatch_device_notification(const void *packet); /* 0x015edcc8 */
uint32_t movie_shutter_token_to_fine(uint32_t token); /* 0x015f0374 */
uint32_t xm5_get_video_width(uint32_t pixel, uint32_t kind); /* 0x015fa920 */
uint32_t xm5_get_video_height(uint32_t pixel, uint32_t kind); /* 0x015faa00 */
int usb_otg_init(void); /* 0x016088b0 */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x01645dd4 */
void af_lens_table_state_derive(void); /* 0x01653e70 */
void af_lens_table_state_reset(void); /* 0x01653f30 */
void af_lens_table_initialize(int32_t); /* 0x01653f80 */
uint32_t xm5_ccd_mode_get_444(void); /* 0x01661ff0 */
uint32_t xm5_ccd_mode_get_448(void); /* 0x0166202c */
uint32_t xm5_ccd_mode_get_44c(void); /* 0x01662068 */
void* runtime_get_reentrancy(void); /* 0x016f8880 */
void *malloc(size_t size); /* 0x016f8890 */
void free(void *block); /* 0x016f88a0 */
extern uint32_t media_drive_table[8]; /* 0x0170ca88 */
extern volatile uint32_t md_monitor_slot0_state; /* 0x020bb274 */
extern volatile uint64_t usbh_command_ring_enqueue; /* 0x023fe2b8 */
extern volatile uint32_t usbh_command_ring_cycle; /* 0x023fe2c0 */
extern volatile uint8_t usbh_event_ring_cycle; /* 0x023fe2c8 */
extern volatile uint16_t usbh_event_ring_segment; /* 0x023fe2ca */
extern volatile uint32_t usbh_msc_drive_state; /* 0x02403340 */
extern struct fm_menu_node *volatile menu_cursor; /* 0x026597d8 */
extern volatile uint32_t lcdc_publish_route; /* 0x02800630 */
extern const volatile uint32_t ui_record_mode; /* 0x02a005c0 */
void menu_report_mode_query(void); /* 0x02de149c */
unsigned int menu_tree_count_children(int kind, const struct menu_node *node, const int *flags); /* 0x02dedc5c */
unsigned int menu_cursor_count_children(int kind); /* 0x02dedd00 */
int ui_menu_find_visible_child_index(int key, const struct menu_node *node, const int *flags, int skip_hidden); /* 0x02dedd24 */
int menu_cursor_row_for_key(int key, int skip_hidden); /* 0x02dede34 */
void menu_cursor_save_selection(int id); /* 0x02dede5c */
int ui_menu_cursor_move_by_page(unsigned int event, int report_option, unsigned int row_count); /* 0x02dee880 */
int menu_cursor_handle_selection(int key, int arg, int value, int kind, int count, int extra); /* 0x02deece8 */
int menu_cursor_dispatch_event(int key, int arg, int count, int extra); /* 0x02def038 */
int menu_rebuild_visible_rows(int mode, int action, int index, int kind); /* 0x02def65c */
int ui_menu_rebuild_visible_rows(int first, int event, int arg, int direction); /* 0x02def65c */
int menu_cursor_change_level(int key, int level, int arg, int code, int count); /* 0x02defa60 */
int menu_cancel_action(void); /* 0x02ef2c1c */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02fc4aa4 */
int ui_sys_stop_timer(int handle); /* 0x02fc4b84 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02fc5e28 */
int ui_sys_background(int value); /* 0x02fc5fa8 */
void auto_power_off_timer_update(void); /* 0x02fc6310 */
int ui_sys_chroma(int channel, int chroma); /* 0x02fc959c */
int menu_event_post(uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7); /* 0x02fd9408 */
void ui_enqueue_execution_command(int id, int argument1, int argument2, int argument3, int argument4, int machine_id, int event, int pending); /* 0x02fd9408 */
void ui_apply_s1(uint32_t message); /* 0x030078f4 */
int ui_update_playback_copy_count(int action); /* 0x03034698 */
int ui_state_00ca_event_00_state_0_01013fcc_helper_2(void); /* 0x0303ac3c */
int ui_playback_redeye(int image); /* 0x0303b140 */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x03047228 */
int ui_wifi_notify_request(int event,int value); /* 0x0304b074 */
int ui_power_off_wireless_record_key(void); /* 0x0304b150 */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x0305cb10 */
void ui_trace_record_operation_status(int index); /* 0x0305ea74 */
void ui_normalize_and_trace_return_status(int *request); /* 0x0305eb58 */
void ui_shutter_menu_refresh(void); /* 0x03067258 */
void menu_setting_commit(uint32_t setting, uint32_t row_key, uint32_t source, uint32_t a3); /* 0x03072d88 */
void menu_submit_action(int action, int reason); /* 0x030730a4 */
void menu_select_publish_fn(void); /* 0x03074dd4 */
void menu_select_publish_fn2(void); /* 0x03075574 */
void ui_update_selected_menu_snapshot(int event); /* 0x03089130 */
int menu_setting_validity(int mode, int setting, int row); /* 0x030ae310 */
uint32_t xm5_ui_setting_avail(uint32_t sid, uint32_t value); /* 0x030c4eb8 */
int menu_rebuild_selected_key(int mode, int action, int index, int setting); /* 0x030dd8c8 */
void ui_menu_update_input_state(int key, int arg, int code, int id); /* 0x030dfb60 */
int32_t xm5_file_write_sync(char *path, uint32_t mode, const void *buf, uint32_t len); /* 0x030e2324 */
void ui_flush_debug_log(void); /* 0x030e2480 */
void sdhost_submit_request(uint32_t request_code, void *buffer, uint32_t byte_count, uint32_t controller, uint32_t request_mode); /* 0x030e84c0 */
unsigned int usb_cable_present_gpio(void); /* 0x030e99e8 */
int ptp_print_file_id(char *output,int file_id); /* 0x0310cb70 */
int ptp_read_device_status(void); /* 0x0310d7e0 */
void ptp_read_job_status(void); /* 0x0310da4c */
void ptp_process_dps_request(void); /* 0x0310dac4 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x0310e55c */
uint32_t ccdrwGetCorrectCaseFmS(uint32_t ccd_mode); /* 0x03129180 */
void imgdc_device_resource_request(uint64_t a0, uint32_t mask); /* 0x0315b2f4 */
void xm5_fe_power_off(uint64_t a0, uint32_t mask); /* 0x0315b954 */
void imgdc_device_submit(void); /* 0x0315bd14 */
void imgdc_device_halt(void); /* 0x0315c13c */
void imgdc_change_submit(void *config_block); /* 0x0315cf2c */
int uicom_svc_setp2setpsize_pixel(int size); /* 0x031b6714 */
void record_store_current_message(void); /* 0x031ccfc0 */
void record_remove_oldest_stored_message(unsigned int id,unsigned int sub); /* 0x031ce13c */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x031d0c3c */
int record_find_parameter_task(const char *task); /* 0x031d0ce8 */
int record_route_saved_frame_notification(int notification,int argument); /* 0x031e196c */
int record_route_memory_message(int notification,int argument); /* 0x031f5a9c */
void record_import_memory_frame_payloads(void); /* 0x031f8388 */
uint32_t xm5_hdmi_priority_lookup(void); /* 0x031fcd38 */
int still_jpeg_encode_start(void *context, const uint8_t *params, const uint8_t *descriptor, void *arg3, uint32_t *status, void *arg5); /* 0x03209984 */
uint64_t still_exif_build(void *shot, const uint8_t *info, uint8_t *output, uint64_t extra); /* 0x03213308 */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x0323fce4 */
void record_current_clone_id_error(int index); /* 0x0325d8e4 */
void record_current_frame_id_error(int index); /* 0x0325df00 */
void record_current_system_error(int error); /* 0x0325e8fc */
void record_current_report_unknown_error(void); /* 0x0325eaac */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x0327287c */
int still_compress(void *context, int primary, int secondary); /* 0x0328042c */
int still_exif_head(void *context, unsigned int image, unsigned int sub); /* 0x03280c40 */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x032920a8 */
int xm5_movie_rec_sm(int kind, const void *message); /* 0x032c0304 */
void dcfu_notify_system_mujin(int status); /* 0x032d41bc */
void xm5_fe_channel_config(uint32_t fe_idx, uint64_t a1, const void *request, void *channel_block, uint32_t channel); /* 0x0339836c */
uint32_t xm5_fe_index_select(void); /* 0x0339a07c */
void imgdc_change_prepare_a(uint32_t flags, void *config_block); /* 0x033b6744 */
void xm5_fe_config_ch2(void); /* 0x033b74c4 */
unsigned int s54u_update_selection_static_status(int handle,int advance); /* 0x034738d8 */
void s54u_draw_scene_selection(unsigned int selection,unsigned int flags); /* 0x03475bd0 */
uint32_t af_alt_mode_adjust_exposure_window(void); /* 0x034a7d18 */
void xm5_fe_size_setup(void); /* 0x035628c4 */
void xm5_fe_size_clamp(void); /* 0x03562bbc */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x035b6980 */
struct AfResultRecord *af_result_current(void); /* 0x035b9024 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x035ba62c */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x035ba674 */
uint16_t af_result_ring_counter(void); /* 0x035bf618 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x035bf624 */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x035bfc68 */
extern volatile uint8_t xm5_rec_state; /* 0x04556d94 */
const uint16_t *xm5_get_msg_line(uint64_t id, uint32_t line); /* 0x0651ba94 */
uint32_t xm5_get_ico_width(uint64_t id); /* 0x0651bc3c */
uint32_t xm5_get_ico_height(uint64_t id); /* 0x0651bc8c */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x0651bd2c */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits, void *state, void *out); /* 0x06a05ab8 */
int32_t xm5_play_size_code(int32_t width, int32_t height); /* 0x06a51498 */
int setup_dma_wait_and_enable(uint32_t channel); /* 0xff80e3e4 */
int setup_dma_query(uint32_t channel, void *status); /* 0xff80e4e0 */
uint32_t setup_flash_jedec_index(uint32_t jedec_id); /* 0xff80ef90 */

#endif /* FM_AARCH64_API_GENERATED_H */
