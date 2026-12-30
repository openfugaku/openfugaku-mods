#ifndef FM_INPUT_PROVIDER_H
#define FM_INPUT_PROVIDER_H

#include "../fm_input.h"

struct FM_InputCapabilities FM_Input_providerCapabilities(void);
unsigned int FM_Input_providerControlCount(void);
int FM_Input_providerControl(unsigned int index, struct FM_InputControl *out);
int FM_Input_providerTake(unsigned int control);
void FM_Input_providerGive(unsigned int control);
void FM_Input_providerSendToStock(const struct FM_InputEvent *event);
int FM_Input_providerPosition(unsigned int control);
void FM_Input_providerHandPosition(unsigned int control, int position);
int FM_Input_providerTouchDecide(unsigned int identity, int claimed);
int FM_Input_providerTouchPresent(void);
int FM_Input_providerTouchStockEnabled(void);
/* FM_Input_codeKind: what a filter code is on this body. */
enum FM_InputCodeKind FM_Input_providerCodeKind(unsigned int code);

/* Provider-owned storage for the portable touch ring and wake registry. */
struct FM_InputTouchRing {
    volatile unsigned int *head;
    struct FM_InputTouch *slots;
    unsigned int capacity;
};
const struct FM_InputTouchRing *FM_Input_providerTouchRing(void);
int FM_Input_providerTouchWake(void (*wake)(void));
void FM_Input_providerTouchNotify(void);

/* Provider-owned storage for the key filter chain: the filters and their
 * feature keys, each live press's reached-filter mask, and the result
 * observers. lib/input orders and dispatches them. */
struct FM_InputKeyFilterEntry {
    FM_InputKeyFilterFn filter;
    unsigned int feature;
};
/* redirect: the key the press went on as, plus one; zero when it kept its
 * own code. */
struct FM_InputKeyEvent {
    unsigned int code, filters, active, redirect;
};
struct FM_InputKeyFilterStore {
    volatile struct FM_InputKeyFilterEntry *entries;
    volatile unsigned int *count;
    volatile struct FM_InputKeyEvent *events;
    volatile FM_InputKeyFilterResultFn *results;
    volatile unsigned int *result_count;
};
const struct FM_InputKeyFilterStore *FM_Input_providerKeyFilters(void);

/* Providers publish into the shared subscription table. */
void FM_Input_publish(const struct FM_InputEvent *event);
void FM_Input_touchPublish(const struct FM_InputTouch *touch);

/* The stock key packet reader. A body's UI consumer registers here; the
 * provider owns the two dispatch-loop read sites and calls it for each packet. */
typedef int (*FM_InputKeyPacketFn)(void *packet);
int FM_Input_providerKeyPacket(FM_InputKeyPacketFn fn);

/* A provider whose key events another library reads (X-Processor 4: lib/menu)
 * is handed that library's key poster at boot: post(code) queues a whole key
 * of stock's code, its press then its release, for stock's UI task, behind
 * what stock queued; 0 when queued. */
typedef int (*FM_InputKeyPoster)(unsigned int code);
void FM_Input_providerKeyPoster(FM_InputKeyPoster post);

unsigned int FM_Input_providerEnter(void);
void FM_Input_providerLeave(unsigned int token);

#endif
