/* Host stand-in: the check runs the boot subscriber itself. */
#ifndef DECLARED_HOST_FM_EVENT_H
#define DECLARED_HOST_FM_EVENT_H
#define FM_ON(event, function) void (*const boot_subscriber)(void) = function
#endif
