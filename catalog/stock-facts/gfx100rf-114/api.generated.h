/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct configuration_message;

uint32_t tx_system_state(void); /* 0x00086658 */
void *tx_thread_identify(void); /* 0x000866a0 */
uint32_t tx_thread_terminate(void *thread); /* 0x00088214 */
extern uint64_t mmu_ttbr0_root; /* 0x000eee98 */
int fuji_get_property(int property, int index); /* 0x011f37ac */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x01474968 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x01475004 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x0157699c */
int32_t timer_delete_impl(uint32_t handle); /* 0x01576bc0 */
int dispatch_receive_message(unsigned int channel, struct configuration_message *output, unsigned int timeout); /* 0x015ae3e0 */
int32_t get_time_ms(uint32_t *out); /* 0x015ae7e0 */
extern uint32_t lcdc_publish_route; /* 0x02677f88 */
extern uint32_t ui_record_mode; /* 0x02849358 */
extern uint32_t ui_mode; /* 0x0288eba8 */
void auto_power_off_timer_update(void); /* 0x02da1e4c */

#endif /* FM_AARCH64_API_GENERATED_H */
