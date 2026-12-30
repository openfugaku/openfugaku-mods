#ifndef FM_DEBUG_XP5_STOCK_H
#define FM_DEBUG_XP5_STOCK_H
/* The stock routines and state words the implementation uses. lib.json gives
 * routines the ledger names only by address a readable name. */
#include <stdint.h>

/* RTOS */
typedef struct StockTask {
    void (*entry)(void);
    uint32_t priority, pad;
    uint64_t stack_bytes;
    void *stack;
    uint64_t information;
    const char *name;
} StockTask;
extern int32_t task_create(int32_t id, int32_t start, const StockTask *task); /* id 0: any; the new id, or negative */
extern int32_t task_affinity(int32_t id, uint32_t cores);
extern int32_t task_start(uint32_t id);
extern uint32_t task_sleep(uint32_t milliseconds);
extern void kernel_get_tick(uint32_t *tick);

/* Files. Without a callback each call returns after the work is done. */
extern uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle);
extern uint32_t file_seek(uint32_t handle, uint64_t offset, uint32_t from_end_or_current, void *callback);
extern uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count);
extern uint32_t file_close(uint32_t handle, void *callback);
extern int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument);
extern uint32_t file_delete(const char *path);
extern int32_t file_get_information(const char *path, void *record, void *information);

/* Clock and power */
extern int32_t calendar_read(uint8_t out[6]); /* year - 2000, month, day, hour, minute, second */
extern uint32_t calendar_seconds(const void *calendar);
extern int32_t power_off_send(const uint32_t request[3]);
extern void auto_power_off_restart(void);
extern volatile uint32_t auto_power_off_timer; /* 0: no count runs, as with the setting off */
extern volatile uint32_t stock_boot_flags;

/* Saved wireless profiles, 1 to 16 */
extern void wireless_profile_read(uint32_t *out, uint32_t number);

/* Linux and Wi-Fi. Calls into Linux wait for its answer without a limit, and
 * loop forever while the channel is closed. */
extern void linux_link_start(void);
extern void *volatile linux_channel;
extern void linux_shell(const char *command, char *out, uint32_t bytes);
extern void network_power_on(void);
extern void network_power_off(void);
extern int32_t network_configure(int32_t mode, int32_t load_driver);
extern int32_t linux_driver_remove(int32_t zero); /* leaves the module on */
extern volatile uint32_t wireless_system_state, wireless_function, wireless_menu_state;
extern volatile uint32_t linux_transport; /* 0 while linux_channel leads to the camera's own Linux */
extern volatile uint32_t wireless_module_claims[2]; /* [0] is 1 from network_power_on to network_power_off, whoever calls them */

/* Linux sockets: BSD addresses and Linux option numbers */
typedef struct StockTime {
    uint32_t seconds, microseconds;
} StockTime;
extern int32_t socket_open(int32_t family, int32_t type, int32_t protocol);
extern int32_t socket_bind(int32_t socket, const void *address, int32_t bytes);
extern int32_t socket_listen(int32_t socket, int32_t backlog);
extern int32_t socket_accept(int32_t socket, void *address, int32_t *bytes);
extern int32_t socket_option(int32_t socket, int32_t level, int32_t name, const void *value, int32_t bytes);
extern int32_t socket_select(int32_t count, uint64_t *readable, uint64_t *writable, uint64_t *failed,
                             const StockTime *limit);
extern int32_t socket_send(int32_t socket, const void *data, int32_t bytes, int32_t flags);
extern int32_t socket_receive(int32_t socket, void *data, int32_t bytes, int32_t flags); /* fills all of `bytes` */
extern int32_t socket_close(int32_t socket);
extern int32_t socket_set_blocking(int32_t socket, int32_t blocking);
#endif
