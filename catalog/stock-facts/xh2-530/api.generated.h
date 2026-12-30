/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct AfResultRecord;

void kernel_task_enable_fp(void); /* 0x00044588 */
void *kernel_current_task(void); /* 0x00045698 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x01102914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x0110299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011029dc */
uint32_t file_close(uint32_t handle, void *callback); /* 0x01102aec */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x013868d4 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x01386f70 */
void lens_command_send(const uint8_t *record, void (*completion)(uint64_t, const uint16_t *)); /* 0x013e6c3c */
uint32_t lens_reply_dispatch(void); /* 0x013ec3ac */
uint32_t lens_command_build(void); /* 0x013ec5a4 */
void lens_frame_build(uint32_t command, uint32_t priority); /* 0x013edad4 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x01495df0 */
int32_t timer_delete_impl(uint32_t handle); /* 0x01496014 */
uint32_t config_map_key(uint32_t key); /* 0x0149ada0 */
uint32_t config_read_byte(uint32_t key); /* 0x0149ae2c */
int rtos_queue_receive(uint64_t queue, void *descriptor, int timeout); /* 0x014cf354 */
void kernel_get_tick(uint32_t *tick); /* 0x014cf678 */
int32_t get_time_ms(uint32_t *out); /* 0x014cf6e0 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x014d3308 */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x014d3788 */
int get_system_mode_value(void); /* 0x014fe624 */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x0153ce8c */
uint32_t lens_reply_status_bool(uint32_t status); /* 0x0153ec60 */
void lens_position_completion(uint64_t status, const uint16_t *position); /* 0x0153ec6c */
void af_lens_table_state_derive(void); /* 0x0154a62c */
void af_lens_table_state_reset(void); /* 0x0154a6ec */
void af_lens_table_initialize(int32_t); /* 0x0154a73c */
extern volatile uint32_t ui_record_mode; /* 0x026802d0 */
int af_machine0_start_action(uint32_t event, uint32_t context); /* 0x02f92ad4 */
uint32_t af_movie_tick_waiting(void); /* 0x02fad534 */
uint32_t af_movie_tick_measuring(void); /* 0x02fad568 */
uint32_t af_movie_measure_begin(void); /* 0x02fad65c */
void af_phase_start_correlation(void); /* 0x03135338 */
void af_phase_dispatch_stages(void); /* 0x0313546c */
void af_phase_coordinator_task(void); /* 0x031359fc */
uint32_t af_area_setup_request_post(void (*completion)(void), void *frame, void *config, void *record_tail); /* 0x03148e00 */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x0314a4fc */
struct AfResultRecord *af_result_current(void); /* 0x0314c8e0 */
void af_result_mark_whole_area_fallback(struct AfResultRecord *record, uint8_t reason); /* 0x0314cc24 */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x0314dd58 */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x0314ddb0 */
struct AfResultRecord *af_result_work_slot(int32_t id); /* 0x0314e00c */
void af_result_take_candidate_on_new_frame(struct AfResultRecord *record, const struct AfResultRecord *previous); /* 0x0314e324 */
void af_result_copy_to_work(void); /* 0x03152c70 */
uint16_t af_result_ring_counter(void); /* 0x03152d40 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x03152d4c */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x031530a0 */
extern volatile uint8_t movie_recording_state; /* 0x03a4611c */
extern volatile uint8_t af_movie_tracking_sensitivity; /* 0x046514b4 */
extern volatile uint32_t af_movie_lens_command_result; /* 0x049b1208 */
extern volatile uint32_t af_movie_measure_status; /* 0x049b15b0 */
extern volatile uint16_t af_movie_state; /* 0x04ba4f28 */
const void *xm5_get_ico_ptr(uint64_t id); /* 0x05492b70 */

#endif /* FM_AARCH64_API_GENERATED_H */
