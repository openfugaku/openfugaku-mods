/* The host check's stand-in for the body's generated target header: the sender and the power-off are host functions. */
#ifndef RESTART_XP5_TARGET_GENERATED_H
#define RESTART_XP5_TARGET_GENERATED_H
extern void check_sender(const unsigned int *parameters);
extern void check_power_off(void);
extern const unsigned int *volatile check_received;
#define RESTART_XP5_RESTART_SENDER ((unsigned long)&check_sender)
#define RESTART_XP5_RESTART_POWER_OFF ((unsigned long)&check_power_off)
#define RESTART_XP5_RESTART_POWER_OFF_PARAMETERS ((unsigned long)&check_received)
#endif
