#ifndef UILIB_CALLBACK_HOST_API_H
#define UILIB_CALLBACK_HOST_API_H

struct configuration_message;
int overlay_unit_wait_loaded(unsigned int unit, int timeout);
int dispatch_current_task(void);
int dispatch_send_message(unsigned int channel, const struct configuration_message *message);
#endif
