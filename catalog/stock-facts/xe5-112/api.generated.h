/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;
struct FM_PopupContext;
struct configuration_message;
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
uintptr_t reset_flash_address(uint32_t offset); /* 0x0000aa78 */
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
int stock_task_data_queue_delete(int id); /* 0x0008e3c0 */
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
void loader_save_os_handoff(uintptr_t os_entry, const void *handoff); /* 0x0009c308 */
void loader_initialize_and_call_os(uintptr_t argument); /* 0x0009c338 */
int memcmp(const void *a, const void *b, size_t n); /* 0x0009ced0 */
extern uint64_t mmu_ttbr0_root; /* 0x000eee98 */
int sd_card_send_cmd0(uint32_t controller); /* 0x00930dfc */
int sd_card_send_cmd55(uint32_t controller, void *response_buffer, uint32_t argument_low, uint32_t argument_high); /* 0x00930e38 */
int sd_card_send_acmd41(uint32_t controller, void *response_buffer, const uint32_t *argument); /* 0x00930e78 */
uint64_t sd_read_request(uint32_t controller, uint32_t *response, uint32_t command_argument, uint64_t transfer_bytes, uintptr_t buffer, uint32_t transfer_context); /* 0x00932610 */
uint64_t sd_write_request(uint32_t controller, uint32_t *response, uint32_t command_argument, uint64_t transfer_bytes, uintptr_t buffer, uint32_t transfer_context); /* 0x009326f4 */
void sd_select_lba_request(uint32_t device, void *response, uint64_t buffer_address, uint32_t transfer_sectors, uint64_t transfer_bytes, uint32_t lba, uint32_t ocr_ccs, uint32_t direction); /* 0x009327d8 */
uint32_t sd_wait_controller_completion(uint32_t controller, uint32_t timeout_ticks, uint32_t *completion_status, uint32_t channel); /* 0x009356dc */
int sd_controller_execute_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, uint16_t *response); /* 0x00935864 */
int sd_wait_transfer_event(uint32_t controller, uint32_t timeout_ticks, uint32_t *event_status, uint32_t request_mode); /* 0x00935a54 */
int sd_controller_pio_transfer(uint32_t controller, const struct sd_controller_request *request, uint64_t unused_argument_3, uint16_t *response, uint64_t unused_argument_5, uint64_t bytes_remaining, uint64_t unused_argument_7, uintptr_t buffer_position, uint32_t direction, uint32_t unused_argument_10); /* 0x00935bec */
uint64_t sd_controller_pio_read_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, void *response, uint32_t unused_argument_5, uint64_t bytes_remaining, uint32_t transfer_context, uintptr_t buffer); /* 0x00936204 */
uint64_t sd_controller_pio_write_request(uint32_t controller, const struct sd_controller_request *request, uint32_t *request_status, void *response, uint32_t unused_argument_5, uint64_t bytes_remaining, uint32_t transfer_context, uintptr_t buffer); /* 0x009362dc */
int sd_controller_set_block_count(uint32_t controller, uint32_t block_count); /* 0x00936768 */
int sd_controller_initialize(uint32_t controller, int32_t *interface_mode); /* 0x00937254 */
int sd_controller_issue_request(uint32_t controller, uint32_t request_word); /* 0x00938150 */
void sd_controller_read_data_port(uint32_t controller, uint32_t channel, uint8_t *buffer, uint64_t byte_count); /* 0x00938824 */
void sd_controller_write_data_port(uint32_t controller, uint32_t channel, const uint8_t *buffer, uint64_t byte_count); /* 0x009388f0 */
void sd_controller_write_block_count(uint32_t controller, uint16_t block_count); /* 0x00939224 */
uint64_t sd_media_read_blocks(uint32_t device, uint32_t lba, uint32_t sectors, void *buffer); /* 0x00957c28 */
uint64_t sd_media_write_blocks(uint32_t device, uint32_t lba, uint32_t sectors, const void *buffer); /* 0x00957c40 */
int media_probe_boot_sector(uint32_t device, uint32_t media_device, uint8_t *sector_buffer); /* 0x0095831c */
int storage_dispatch_read(uint32_t device, uint32_t lba, uint32_t sectors, void *buffer); /* 0x009596c8 */
int storage_dispatch_write(uint32_t device, uint32_t lba, uint32_t sectors, const void *buffer); /* 0x009597e8 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x011c2914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x011c299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011c29dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x011c2aec */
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
int menu_setting_get_raw(int setting, int index); /* 0x011f37a0 */
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child); /* 0x011f3d98 */
int menu_report_mode_select(void); /* 0x011f4680 */
void ui_menu_collect_current_report(struct menu_report *report); /* 0x011f51a0 */
void ui_menu_snapshot_current_report(int index); /* 0x011f5308 */
int ui_menu_get_report_result(void); /* 0x011f5398 */
int ui_menu_get_report_field_04(void); /* 0x011f53c4 */
int ui_menu_get_report_field_08(void); /* 0x011f53f0 */
int ui_menu_get_current_setting_id(void); /* 0x011f541c */
int menu_setting_value_map(unsigned int setting, int value, int mode, int kind); /* 0x011f5c18 */
int uicom_svc_get_recinput_recpreferopt(int mode, int pref); /* 0x011fa688 */
uint32_t ui_validate_shutter_setting(uint32_t mode, uint32_t id, uint32_t token); /* 0x011fb254 */
const char *ui_name_mode_record(int value); /* 0x01203088 */
const char *ui_name_mode_wb_com(int value); /* 0x01203c84 */
const char *ui_name_mode_contrast(int value); /* 0x012046b8 */
const char *ui_name_mode_drange(int value); /* 0x01204c10 */
const char *ui_name_af_area_pattern(int value); /* 0x01205d04 */
const char *ui_name_mode_disp(int value); /* 0x01208070 */
const char *ui_name_mode_lcdevf(int value); /* 0x012084bc */
const char *ui_name_mode_shutter_volume(int value); /* 0x0120858c */
const char *ui_name_mode_eye_sensor(int value); /* 0x01208824 */
const char *ui_name_mode_advfilter(int value); /* 0x01209514 */
const char *ui_name_mode_standby(int value); /* 0x0120963c */
const char *ui_name_mode_manner(int value); /* 0x0120976c */
const char *ui_name_mode_mf_assist_peaking_strength(int value); /* 0x01209864 */
const char *ui_name_mode_leq(int value); /* 0x01209ad4 */
const char *ui_name_mode_lens_conv_setting(int value); /* 0x0120a038 */
const char *ui_name_mode_rec_nd_filter(int value); /* 0x0120a084 */
const char *ui_name_mode_lens_dist(int value); /* 0x0120a108 */
const char *ui_name_mode_media_write(int value); /* 0x0120a75c */
const char *ui_name_mode_lens(int value); /* 0x0120a7bc */
const char *ui_name_mode_through_exp_prev(int value); /* 0x0120a840 */
const char *ui_name_mode_through_wb_prev(int value); /* 0x0120a878 */
const char *ui_name_mode_colorspace(int value); /* 0x0120a8b0 */
const char *ui_name_ui_red_eye_status(int value); /* 0x012275d4 */
const char *ui_name_ui_rec_status(int value); /* 0x01227bdc */
const char *ui_name_ui_ret(int value); /* 0x01228f10 */
const char *ui_name_ui_play_red_eye_zoom(int value); /* 0x0122bafc */
const char *ui_name_frame_scene(int value); /* 0x0122bbb8 */
const char *ui_name_ui_play_pic_search(int value); /* 0x0122bf38 */
const char *ui_name_wifi_notify_remote(int value); /* 0x0122caf8 */
const char *ui_name_err(int value); /* 0x01256a9c */
const char *ui_name_ui_setp_kind(int value); /* 0x0125b4cc */
const char *ui_name_ui_beep(int value); /* 0x0125b5a4 */
const char *ui_name_key_state(int value); /* 0x012c19e0 */
void ui_setting_set_current_profile_value(int setting, int value, int flag); /* 0x013b0478 */
int menu_setting_get_raw_impl(int setting, int index); /* 0x013e22dc */
int ui_read_scan_backup(void *buffer, unsigned int index); /* 0x013e799c */
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind); /* 0x013f27e0 */
struct fm_menu_node *menu_registry_lookup(int id); /* 0x013f2abc */
int menu_msg_send(uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4); /* 0x013f424c */
int ui_send_event_payload(unsigned int key, int arg, const void *payload); /* 0x013f537c */
void ui_report_api_error(const char *message); /* 0x013f5ef4 */
void ui_aspect_apply(uint32_t aspect); /* 0x013f76d0 */
void ui_menu_input_state_apply(uint32_t variant); /* 0x014137f0 */
void ui_commit_pending_frame_mode(void); /* 0x01416570 */
uint32_t movie_shutter_special_mode(void); /* 0x0141f81c */
uint64_t settings_apply_after_write(uint64_t argument); /* 0x0143f0e8 */
void ui_aspect_sync_setting(void); /* 0x0144194c */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x0149e5a8 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x149eff8 */
uint64_t flash_window_address(uint32_t offset); /* 0x149f1d4 */
void flash_read_jedec_signature(uint8_t *manufacturer, uint8_t *capacity); /* 0x149f3c0 */
int flash_select_supported_jedec_id(uint32_t id, const void **row); /* 0x149f3dc */
void *xm5_i2c_sel(uint32_t index); /* 0x014a7190 */
int32_t core_clock_vote(uint32_t client, uint32_t level); /* 0x014c9e3c */
int32_t clock_divider_read(uint32_t divider, uint32_t *word); /* 0x014ca52c */
int stock_status_lamp_stop(uint32_t channel); /* 0x014f26d4 */
int stock_status_lamp_set(uint32_t channel, uint32_t mode, uint32_t on_ms, uint32_t off_ms); /* 0x014f2820 */
void rtc_get_raw(void *raw8); /* 0x014f9364 */
void rtc_format_str(char *out, const void *raw8, int fmt); /* 0x014f93f4 */
int fuji_native_rtc_read(unsigned char out[6], unsigned int *seconds); /* 0x014fb3c8 */
int built_in_flash_create_service_task(unsigned int context); /* 0x0153408c */
int built_in_flash_shutdown_request(void); /* 0x0153419c */
int osd_install_plane(int index, const void *size, void *rows, uint16_t *lengths, int zero, int arg5); /* 0x015998e8 */
int fixed10_cosine_degrees(unsigned int degrees); /* 0x015a2a18 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x015b06fc */
int32_t timer_delete_impl(uint32_t handle); /* 0x015b0920 */
uint32_t config_map_key(uint32_t key); /* 0x015b5724 */
uint32_t config_read_byte(uint32_t key); /* 0x015b57b0 */
void config_write_byte(uint32_t key, uint32_t value); /* 0x015b5994 */
int dispatch_current_task(void); /* 0x015e7a78 */
int rtos_sleep_ticks(unsigned int ticks); /* 0x015e7a8c */
int stock_task_queue_create(int id, const int *shape); /* 0x015e8384 */
int stock_task_queue_delete(int id); /* 0x015e8600 */
int dispatch_send_message(unsigned int channel, const struct configuration_message *message); /* 0x015e8744 */
int rtos_queue_receive(uint64_t queue, void *descriptor, int timeout); /* 0x015e8974 */
void kernel_get_tick(uint32_t *tick); /* 0x015e8d0c */
int32_t get_time_ms(uint32_t *out); /* 0x015e8d74 */
int32_t dma_dest_cache_helper_small(uint64_t address, uint64_t bytes); /* 0x015eb190 */
void string_append_impl(char *destination, const char *source); /* 0x015eb738 */
size_t strlen(const char *text); /* 0x015eba00 */
void memset_words(uint32_t *dst, uint32_t word, uint32_t words); /* 0x015ebdb4 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x015ec9b8 */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x015ece38 */
void event_log_mark(uint32_t code); /* 0x015f7904 */
void diagnostic_stream_driver_error(unsigned int unused, unsigned int error); /* 0x015f7a78 */
int overlay_unit_wait_loaded(unsigned int unit, int timeout); /* 0x015fa3d0 */
struct overlay_unit_table *overlay_unit_table(void); /* 0x015fb820 */
struct overlay_unit_record *overlay_unit_record(unsigned int unit); /* 0x015fb82c */
int dispatch_device_notification(const void *packet); /* 0x015fcf20 */
uint32_t movie_shutter_token_to_fine(uint32_t token); /* 0x015ff5cc */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x016552f0 */
void af_lens_table_state_derive(void); /* 0x016633d8 */
void af_lens_table_state_reset(void); /* 0x01663498 */
void af_lens_table_initialize(int32_t); /* 0x016634e8 */
void* runtime_get_reentrancy(void); /* 0x01708058 */
void *malloc(size_t size); /* 0x01708068 */
void free(void *block); /* 0x01708078 */
extern uint32_t still_buffer_sizes[425]; /* 0x01cb3d88 */
extern uint32_t still_crop_width[48]; /* 0x01cb7ae0 */
extern uint32_t still_crop_width_alt[48]; /* 0x01cb80b0 */
extern uint32_t still_crop_height[48]; /* 0x01cb8170 */
extern uint32_t still_crop_height_alt[48]; /* 0x01cb8740 */
extern uint32_t live_view_rect_lcd[154]; /* 0x01cdbf88 */
extern uint32_t live_view_rect_evf[154]; /* 0x01cdc1f0 */
extern const volatile uintptr_t app_heap_break; /* 0x01e18650 */
extern const volatile uint32_t xe5_sd_media_state; /* 0x0209b1b8 */
extern const uint32_t *volatile image_size_storage_state_pointer; /* 0x024bba08 */
extern struct fm_menu_node *volatile menu_cursor; /* 0x0263ef30 */
extern const volatile uint32_t osd_menu_active; /* 0x02640c28 */
extern const uint32_t *volatile aspect_ui_state_pointer; /* 0x02641618 */
extern volatile uint32_t lcdc_publish_route; /* 0x027e6350 */
extern const volatile uint32_t ui_focus_magnification_policy; /* 0x0296d500 */
extern const volatile uint32_t ui_record_mode; /* 0x029e5bc0 */
extern const volatile uint32_t ui_focus_mode; /* 0x029e5ccc */
extern const volatile uint32_t ui_still_aspect; /* 0x029e5cdc */
extern const volatile uint32_t ui_display_mode; /* 0x029e5d80 */
extern const volatile uint32_t ui_lcd_evf_mode; /* 0x029e5db0 */
extern const volatile uint32_t osd_ui_mode; /* 0x02a2c3a8 */
void section7_init(void); /* 0x02dc4fa4 */
int menu_row_descriptor_get(uint32_t list, uint32_t row, uint32_t *descriptor); /* 0x02dc5650 */
int menu_node_list_info(int index, int setting, uint32_t *info); /* 0x02dc586c */
int menu_node_row_descriptor_get(uint32_t unused, uint32_t setting, uint32_t row, uint32_t *descriptor); /* 0x02dc5a5c */
uint64_t menu_choice_record_field(int index, int setting, int key, unsigned int field); /* 0x02dc5df0 */
void menu_report_mode_query(void); /* 0x02dc642c */
uint32_t image_size_count_index(uint32_t flag, uint32_t bank, uint32_t size, uint32_t quality, uint32_t aspect); /* 0x02dcf278 */
unsigned int menu_tree_count_children(int kind, const struct menu_node *node, const int *flags); /* 0x02dd326c */
unsigned int menu_cursor_count_children(int kind); /* 0x02dd3310 */
int ui_menu_find_visible_child_index(int key, const struct menu_node *node, const int *flags, int skip_hidden); /* 0x02dd3334 */
int menu_cursor_row_for_key(int key, int skip_hidden); /* 0x02dd3444 */
void menu_cursor_save_selection(int id); /* 0x02dd346c */
int ui_menu_cursor_move_by_page(unsigned int event, int report_option, unsigned int row_count); /* 0x02dd3ec0 */
int menu_cursor_handle_selection(int key, int arg, int value, int kind, int count, int extra); /* 0x02dd4328 */
int menu_cursor_dispatch_event(int action, int index, int reason, int kind); /* 0x02dd4678 */
int menu_rebuild_visible_rows(int mode, int action, int index, int kind); /* 0x02dd4c9c */
int menu_cursor_change_level(int mode, int dir, int a2, int a3, int a4); /* 0x02dd50a0 */
int menu_cancel_action(void); /* 0x02eb2c90 */
int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle); /* 0x02f409b0 */
int ui_sys_stop_timer(int handle); /* 0x02f40a78 */
int ui_sys_selftimer_led(int mode, int count); /* 0x02f41ce8 */
int ui_sys_background(int value); /* 0x02f41e28 */
void auto_power_off_timer_update(void); /* 0x02f42110 */
int ui_sys_chroma(int channel, int chroma); /* 0x02f451e0 */
uint32_t ui_expansion_cancel_mask(uint32_t event); /* 0x02f4d710 */
uint32_t ui_record_s1(void); /* 0x02f4d954 */
int ui_rec_setparam(void); /* 0x02f4fa1c */
int menu_event_post(uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7); /* 0x02f517c8 */
void ui_apply_s1(uint32_t message); /* 0x02f6db08 */
int ui_playback_redeye(int image); /* 0x02fa927c */
int ui_clear_location_and_wifi_backup_settings(void); /* 0x02fb250c */
int ui_wifi_notify_request(int event,int value); /* 0x02fb61a4 */
int ui_power_off_wireless_record_key(void); /* 0x02fb6260 */
unsigned int wifi_profile_read(void *work_buf, void *req_out); /* 0x02fb9d88 */
void ui_enqueue_priority_record_event(unsigned int event, int command, unsigned short argument); /* 0x02fc6d30 */
void ui_trace_record_operation_status(int index); /* 0x02fc8aec */
void ui_normalize_and_trace_return_status(int *request); /* 0x02fc8bd0 */
void ui_shutter_menu_refresh(void); /* 0x02fd0b7c */
void menu_setting_commit(uint32_t setting, uint32_t row_key, uint32_t source, uint32_t a3); /* 0x02fdb664 */
void menu_submit_action(int action, int reason); /* 0x02fdb938 */
void menu_select_publish_fn(void); /* 0x02fdd590 */
void menu_select_publish_fn2(void); /* 0x02fddce0 */
void ui_update_selected_menu_snapshot(int event); /* 0x02fefdd4 */
int menu_setting_validity(int mode, int setting, int row); /* 0x0301da98 */
int menu_setting_value_get(int setting); /* 0x0301f8c0 */
extern uint32_t menu_choice_availability(uint32_t setting, uint32_t choice_key); /* 0x03026fdc */
int menu_rebuild_selected_key(int mode, int action, int index, int setting); /* 0x0303d07c */
void ui_menu_update_input_state(int key, int arg, int code, int id); /* 0x0303f298 */
int32_t xm5_file_write_sync(char *path, uint32_t mode, const void *buf, uint32_t len); /* 0x03041b38 */
void ui_flush_debug_log(void); /* 0x03041c94 */
int menu_select_validity_check(void); /* 0x03057a9c */
int ui_update_playback_copy_count(int action); /* 0x03061ac0 */
void sdhost_submit_request(uint32_t request_code, void *buffer, uint32_t byte_count, uint32_t controller, uint32_t request_mode); /* 0x030717e4 */
int ptp_print_file_id(char *output,int file_id); /* 0x03095f54 */
int ptp_read_device_status(void); /* 0x03096bc4 */
void ptp_read_job_status(void); /* 0x03096e30 */
void ptp_process_dps_request(void); /* 0x03096ea8 */
unsigned int ptp_dispatch_dps_packet(const char *path, char *packet, unsigned int length); /* 0x03097940 */
int console_command_hello(void); /* 0x0314292c */
void record_store_current_message(void); /* 0x031576f8 */
void record_remove_oldest_stored_message(unsigned int id,unsigned int sub); /* 0x03158874 */
unsigned short record_copy_parameter_label(unsigned int id,char *output); /* 0x0315b3a4 */
int record_find_parameter_task(const char *task); /* 0x0315b450 */
int record_route_saved_frame_notification(int notification,int argument); /* 0x0316c190 */
int record_route_memory_message(int notification,int argument); /* 0x03180318 */
void record_import_memory_frame_payloads(void); /* 0x03182c04 */
int still_jpeg_encode_start(void *context, const uint8_t *params, const uint8_t *descriptor, void *arg3, uint32_t *status, void *arg5); /* 0x0319402c */
uint64_t still_exif_build(void *shot, const uint8_t *info, uint8_t *output, uint64_t extra); /* 0x0319deac */
unsigned int record_current_action_processing_kind(unsigned int operation); /* 0x031ca400 */
void record_current_clone_id_error(int index); /* 0x031e86bc */
void record_current_frame_id_error(int index); /* 0x031e8cd8 */
void record_current_system_error(int error); /* 0x031e96d4 */
void record_current_report_unknown_error(void); /* 0x031e9884 */
void record_background_select_aspect_dimension(int kind, int aspect, int *dimension); /* 0x031fd780 */
int still_compress(void *context, int primary, int secondary); /* 0x0320b4ec */
int still_exif_head(void *context, unsigned int image, unsigned int sub); /* 0x0320bd00 */
void operation_information_error(const char *label, int line, const void *snapshot); /* 0x0321d0a0 */
int32_t record_change_memory_protect_type(uint32_t cached, uint64_t address, uint64_t bytes); /* 0x0321d960 */
uint32_t usb_vbus_change_handler(void); /* 0x0325e2f0 */
void dcfu_notify_system_mujin(int status); /* 0x0325f1bc */
void linux_load_task_wake(void); /* 0x03283f78 */
unsigned int linux_active_query(void); /* 0x032aed30 */
void processing_parameters_build(void *out, const void *context); /* 0x032f2544 */
int still_nr_group1(void *context, void *out); /* 0x0330401c */
unsigned int s54u_update_selection_static_status(int handle,int advance); /* 0x03404da0 */
void s54u_draw_scene_selection(unsigned int selection,unsigned int flags); /* 0x03407098 */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x0354bfe8 */
struct AfResultRecord *af_result_current(void); /* 0x0354e694 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x0354fc9c */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x0354fce4 */
uint16_t af_result_ring_counter(void); /* 0x03554c88 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x03554c94 */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x035552d8 */
extern const uint32_t still_nr_normal_keys[9]; /* 0x03889350 */
extern char image_size_dimensions_text[]; /* 0x05ed1d08 */
extern const volatile uint32_t xe5_uilib_ready; /* 0x05f8dc08 */
uint32_t image_size_stock_live_count(void); /* 0x060959fc */
void image_size_format_number(char *text, uint32_t value, uint32_t width, uint32_t style); /* 0x060c2124 */
uint64_t aspect_display_get_setting(uint32_t setting); /* 0x060ca270 */
char *image_size_stock_count(uint32_t digits); /* 0x060d6f7c */
uint32_t aspect_bright_frame_scale_x(uint32_t value); /* 0x060e03bc */
uint32_t aspect_bright_frame_scale_y(uint32_t value); /* 0x060e0408 */
uint32_t aspect_bright_frame_rect(uint32_t component); /* 0x060eacec */
uint32_t image_size_megapixels(uint32_t width, uint32_t height); /* 0x060f31b4 */
char *image_size_stock_dimensions(void); /* 0x060f3478 */
int image_size_read_visible_row(uint32_t node, uint32_t setting, uint32_t first_visible_row, uint32_t visible_row, uint32_t *descriptor); /* 0x060f393c */
char *image_size_stock_row_count(uint32_t visible_row, uint32_t digits, uint32_t mode); /* 0x060f7b58 */
int image_size_read_context(struct FM_PopupContext *context); /* 0x0610cf8c */
int image_size_read_row(uint32_t node, uint32_t setting, int row, uint32_t *descriptor); /* 0x0610def4 */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x064f88cc */
int jpeg_profile_select(int kind, unsigned width, unsigned height, int format, int slot, int arg5, void *limits, void *state, void *out); /* 0x069f4a58 */
int wlan_sta_init(unsigned int a0, unsigned int a1); /* 0x06b193ac */
int wlan_sta_connect(unsigned int mode); /* 0x06b1980c */
int wlan_sta_register(unsigned int a0, const void *cfg); /* 0x06b19a74 */
void rpmsg_shell_exec(const char *command, char *out, unsigned int out_size); /* 0x06b1a32c */
int setup_dma_wait_and_enable(uint32_t channel); /* 0xff80e3e4 */
int setup_dma_query(uint32_t channel, void *status); /* 0xff80e4e0 */
uint32_t setup_flash_jedec_index(uint32_t jedec_id); /* 0xff80ef90 */

#endif /* FM_AARCH64_API_GENERATED_H */
