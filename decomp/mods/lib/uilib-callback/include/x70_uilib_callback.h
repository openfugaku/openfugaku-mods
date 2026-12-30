#ifndef X70_UILIB_CALLBACK_H
#define X70_UILIB_CALLBACK_H
/* Stock copies the callback packet before returning. Zero means queued, not
 * completed. Retain callback code and data until it returns on UILIB. Never
 * wait inside the callback; post another bounded unit of work if needed. */
int x70_uilib_post(void (*callback)(void));
#endif
