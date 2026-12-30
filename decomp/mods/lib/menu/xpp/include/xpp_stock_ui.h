/* Stock's `ui` message queue (ui_post_message) and the key events a mod posts to it the
 * way stock's own debug shell `key` command does. Implemented in lib/menu/xpp/post.c.
 *
 * A queue entry is {code, argument, payload}; stock copies the whole entry, whose size
 * the target field ui_message_size gives (X-T20 2.11 0x34, X-T3 5.11 0x38, X100F 2.12
 * 0x4c: the copy length in each body's ui queue send routine). */
#ifndef XPP_STOCK_UI_H
#define XPP_STOCK_UI_H

/* Post {code, argument} with a zeroed payload. Any thread. 0 queued, nonzero refused
 * (the queue is full). */
int xpp_stock_ui_post(unsigned int code, unsigned int argument);

/* Post one key edge as the debug shell's `key CODE on|off` does (X-T3 5.11 0x1f1c074):
 * {code | 0x800 for a release, argument 0}; stock splits it into the key code and the
 * phase flags. The code may not carry the phase bits (0xc00). Each post is listed so the
 * event stock delivers for it is told from the camera's own key
 * (xpp_stock_key_event_injected) and is left out of xpp_stock_physical_keys_down.
 * A press is refused (nonzero) when the queue is full or a release is still owed. A
 * release is never lost: when the queue refuses it, it is owed and posted again at the
 * next `ui` event, in order, before any later press; nonzero only when no release can
 * be owed any more. UI task only. */
int xpp_stock_key_post(unsigned int code, int release);

/* Nonzero while the event the `ui` task routes now (the key filters' event) is one
 * xpp_stock_key_post posted. UI task only. */
int xpp_stock_key_event_injected(void);

/* Bit n: the camera's key n (n < 16) is down, its press received and its release not
 * yet. Keys posted by xpp_stock_key_post or by lib/menu's own injection are not
 * counted. UI task only. */
unsigned int xpp_stock_physical_keys_down(void);

/* Bit n set: the camera's own presses of key n (n < 16) are consumed, so stock sees
 * neither them nor their releases; a press taken while set has its release taken even
 * after the mask is cleared, so stock never sees an unpaired edge. A key already down
 * when the bit is set keeps its release for stock. Posted keys are not affected.
 * Zero releases all. UI task only. */
void xpp_stock_keys_consume(unsigned int mask);

#endif
