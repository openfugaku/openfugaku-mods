#ifndef FM_FOCAL_HOST_DISPLAY_H
#define FM_FOCAL_HOST_DISPLAY_H

/* The display owner: the one place
 * that follows stock's output, standby and failure and says whether Focal may
 * draw, and where. Surfaces read it instead of stock's display facts. */

#include <stdint.h>

enum FM_FocalDisplayOwner {
    FM_FOCAL_DISPLAY_STOCK, /* stock draws; Focal shows nothing */
    FM_FOCAL_DISPLAY_LCD,
    FM_FOCAL_DISPLAY_EVF,
};

/* Why stock owns the display. */
enum FM_FocalDisplayReason {
    FM_FOCAL_DISPLAY_REASON_NONE,
    FM_FOCAL_DISPLAY_REASON_OUTPUT_CHANGE, /* stock is moving to another output */
    FM_FOCAL_DISPLAY_REASON_OUTPUT_NOT_DRAWN, /* an output this body's Focal does not draw */
    FM_FOCAL_DISPLAY_REASON_STANDBY,       /* the output's GL context is gone */
    FM_FOCAL_DISPLAY_REASON_FAILED,        /* a runtime failure is latched */
    /* An output change outlived its deadline: stock left the output half
     * switched (X-E2S: requested state 0 with engine 1 not configured). */
    FM_FOCAL_DISPLAY_REASON_OUTPUT_STUCK,
};

/* A wait the owner bounds with a deadline. */
enum FM_FocalDisplayWait {
    FM_FOCAL_DISPLAY_WAIT_NONE,
    FM_FOCAL_DISPLAY_WAIT_OUTPUT_CHANGE, /* until wait_deadline_ms */
    FM_FOCAL_DISPLAY_WAIT_OUTPUT_HELD,   /* a held switch, until wait_deadline_ms */
};

/* Stock finishes switching outputs within this; longer is reported stuck. */
#define FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS 2000u

/* Written by the host, the owner's fields only by the owner on the UI
 * task; read by kits over USB. */
#define FM_FOCAL_DISPLAY_STATUS_MAGIC 0x31534446u /* "FDS1" */
struct FM_FocalDisplayStatus {
    uint32_t magic;
    uint8_t owner;  /* enum FM_FocalDisplayOwner */
    uint8_t reason; /* enum FM_FocalDisplayReason */
    uint8_t waiting; /* enum FM_FocalDisplayWait */
    uint32_t generation;     /* owner changes since boot */
    uint32_t drawn_sequence; /* the latest frame drawn */
    uint32_t drawn_ms;
    int32_t failure;         /* the last error, 0; latched when reason is FAILED */
    uint32_t failure_ms;
    uint32_t gl_error;       /* the display failure's GL error */
    uint32_t egl_error;      /* and its EGL error */
    uint32_t wait_deadline_ms;
    uint32_t stock_output;   /* the body's output facts, as its half packs them */
};
extern volatile struct FM_FocalDisplayStatus FM_FocalDisplayStatus;

/* The body's output switch, on stock's tasks: while held, no frame step runs,
 * so no layout holds up stock's work. TO_FRAME ends with stock's next frame.
 * Past FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS the owner ends a hold itself and
 * records FM_FOCAL_ERROR_OUTPUT_HOLD. Before Focal first owns the display
 * there is nothing to hold, and the call does nothing. */
enum FM_FocalDisplayHold {
    FM_FOCAL_DISPLAY_FREE,
    FM_FOCAL_DISPLAY_HELD,
    FM_FOCAL_DISPLAY_HELD_TO_FRAME,
};
void FM_FocalDisplay_hold(enum FM_FocalDisplayHold hold);
enum FM_FocalDisplayHold FM_FocalDisplay_held(void);

enum FM_FocalDisplayOwner FM_FocalDisplay_owner(void);
/* Any task: 1 when Focal draws on stock's output as it is now, whatever
 * failure or standby the owner latched. An entry that retries a failed
 * host asks this: the owner stays STOCK until the retry's frame step. */
int FM_FocalDisplay_outputDrawn(void);
enum FM_FocalDisplayReason FM_FocalDisplay_reason(void);
/* Changes with every owner change: work begun under an older one is stale. */
uint32_t FM_FocalDisplay_generation(void);

#endif
