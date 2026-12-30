/* Native layout of the XPP/XP4 metering transport.
 *
 * The transport hooks the same native capture, processor, queue and report routines on every
 * body; their call-site offsets, register roles and request fields move between firmware
 * generations. The defaults are the X-T20 2.11's (lib/exposure/xpp/added-photometry/README.md). A target
 * whose layout differs defines these in its forced header with the evidence beside them
 * (targets/xpro3-200-xp4.h). */
#ifndef FM_METERING_XPP_LAYOUT_H
#define FM_METERING_XPP_LAYOUT_H

/* Capture: the request-copy BL, the first-plane bounded read BL (cell byte offset in r4), and
 * whether the dispatcher storage holds the queued request (0) or a pointer to it (1). */
#ifndef XPP_METERING_CAPTURE_COPY_CALL
#define XPP_METERING_CAPTURE_COPY_CALL 0x2c
#endif
#ifndef XPP_METERING_PRIMARY_CELL_CALL
#define XPP_METERING_PRIMARY_CELL_CALL 0xd38
#endif
#ifndef XPP_METERING_CAPTURE_REQUEST_INDIRECT
#define XPP_METERING_CAPTURE_REQUEST_INDIRECT 0
#endif
/* The received message payload, as the queue receive descriptor names it: the identity the
 * queue tag is matched by (FM_metering_xpp_take_request). */
#define XPP_METERING_QUEUED_PAYLOAD(storage) ((storage) + 12)
/* The queued request the dispatcher hands both the capture and the processor job: the payload
 * itself, or (X-Pro3) the pointer the 8-byte payload carries. */
#if XPP_METERING_CAPTURE_REQUEST_INDIRECT
#define XPP_METERING_QUEUED_REQUEST(storage) (*(unsigned char *const *)((storage) + 12))
#else
#define XPP_METERING_QUEUED_REQUEST(storage) ((storage) + 12)
#endif
#ifndef XPP_METERING_CAPTURE_REQUEST_BYTES
#define XPP_METERING_CAPTURE_REQUEST_BYTES 0xb4
#endif

/* Capture request (queued and working copy): the native photometry byte, the history seed and
 * the frame bias halfwords, and the measurement predicate (a measured frame, as opposed to a
 * copy of the retained source row). Byte 5 is the reset request on every bound body. */
#ifndef XPP_METERING_CAPTURE_PHOTOMETRY
#define XPP_METERING_CAPTURE_PHOTOMETRY 0x0c
#endif
#ifndef XPP_METERING_REQUEST_SEED
#define XPP_METERING_REQUEST_SEED 0x0a
#endif
#ifndef XPP_METERING_REQUEST_BIAS
#define XPP_METERING_REQUEST_BIAS 0x0e
#endif
/* A target's located defines are numbers only (targets/<id>.json "defines"): such a target names the
 * predicate as byte, mask and value, ((request)[BYTE] & MASK) == VALUE. */
#ifndef XPP_METERING_REQUEST_MEASURES
#if defined(XPP_METERING_MEASURE_BYTE)
#define XPP_METERING_REQUEST_MEASURES(request) \
    (((request)[XPP_METERING_MEASURE_BYTE] & XPP_METERING_MEASURE_MASK) == XPP_METERING_MEASURE_VALUE)
#else
#define XPP_METERING_REQUEST_MEASURES(request) ((request)[6] == 1)
#endif
#endif

/* Processor: the request-copy BL, the copied request's size and its photometry byte. */
#ifndef XPP_METERING_PROCESS_COPY_CALL
#define XPP_METERING_PROCESS_COPY_CALL 0x54
#endif
#ifndef XPP_METERING_PROCESS_REQUEST_BYTES
#define XPP_METERING_PROCESS_REQUEST_BYTES 0x9c
#endif
#ifndef XPP_METERING_PROCESS_PHOTOMETRY
#define XPP_METERING_PROCESS_PHOTOMETRY 0x4a
#endif

/* Message send: the payload-copy BL and the register holding the queue there. Message receive
 * (both variants): the replaced header instruction `ldr r2, [r1, #4]` and the register holding
 * the destination descriptor there (r1 is the packet, r6 the queue on every bound body). */
#ifndef XPP_METERING_SEND_COPY_CALL
#define XPP_METERING_SEND_COPY_CALL 0x118
#endif
/* A target with numbers-only defines names these registers by number (_REGNO, r4..r8). */
#define XPP_METERING_REG_NAME_4 "r4"
#define XPP_METERING_REG_NAME_5 "r5"
#define XPP_METERING_REG_NAME_6 "r6"
#define XPP_METERING_REG_NAME_7 "r7"
#define XPP_METERING_REG_NAME_8 "r8"
#if !defined(XPP_METERING_SEND_QUEUE_REG) && defined(XPP_METERING_SEND_QUEUE_REGNO)
#if XPP_METERING_SEND_QUEUE_REGNO == 4
#define XPP_METERING_SEND_QUEUE_REG XPP_METERING_REG_NAME_4
#elif XPP_METERING_SEND_QUEUE_REGNO == 5
#define XPP_METERING_SEND_QUEUE_REG XPP_METERING_REG_NAME_5
#elif XPP_METERING_SEND_QUEUE_REGNO == 6
#define XPP_METERING_SEND_QUEUE_REG XPP_METERING_REG_NAME_6
#elif XPP_METERING_SEND_QUEUE_REGNO == 7
#define XPP_METERING_SEND_QUEUE_REG XPP_METERING_REG_NAME_7
#elif XPP_METERING_SEND_QUEUE_REGNO == 8
#define XPP_METERING_SEND_QUEUE_REG XPP_METERING_REG_NAME_8
#else
#error "XPP_METERING_SEND_QUEUE_REGNO must name r4..r8"
#endif
#endif
#ifndef XPP_METERING_SEND_QUEUE_REG
#define XPP_METERING_SEND_QUEUE_REG "r5"
#endif
#ifndef XPP_METERING_RECEIVE_HEADER
#define XPP_METERING_RECEIVE_HEADER 0x80
#endif
#if !defined(XPP_METERING_RECEIVE_DESCRIPTOR_REG) && defined(XPP_METERING_RECEIVE_DESCRIPTOR_REGNO)
#if XPP_METERING_RECEIVE_DESCRIPTOR_REGNO == 4
#define XPP_METERING_RECEIVE_DESCRIPTOR_REG XPP_METERING_REG_NAME_4
#elif XPP_METERING_RECEIVE_DESCRIPTOR_REGNO == 5
#define XPP_METERING_RECEIVE_DESCRIPTOR_REG XPP_METERING_REG_NAME_5
#elif XPP_METERING_RECEIVE_DESCRIPTOR_REGNO == 7
#define XPP_METERING_RECEIVE_DESCRIPTOR_REG XPP_METERING_REG_NAME_7
#elif XPP_METERING_RECEIVE_DESCRIPTOR_REGNO == 8
#define XPP_METERING_RECEIVE_DESCRIPTOR_REG XPP_METERING_REG_NAME_8
#else
#error "XPP_METERING_RECEIVE_DESCRIPTOR_REGNO must name r4, r5, r7 or r8 (r6 holds the queue)"
#endif
#endif
#ifndef XPP_METERING_RECEIVE_DESCRIPTOR_REG
#define XPP_METERING_RECEIVE_DESCRIPTOR_REG "r4"
#endif

/* Scene job and report. */
#ifndef XPP_METERING_JOB_LUMA
#define XPP_METERING_JOB_LUMA 0x1c
#endif
#ifndef XPP_METERING_JOB_BASELINE
#define XPP_METERING_JOB_BASELINE 0x2c
#endif
#ifndef XPP_METERING_JOB_SECONDARY
#define XPP_METERING_JOB_SECONDARY 0x48
#endif
#ifndef XPP_METERING_JOB_PROFILE
#define XPP_METERING_JOB_PROFILE 0x45
#endif
#ifndef XPP_METERING_JOB_OPTION
#define XPP_METERING_JOB_OPTION 0x69
#endif
#ifndef XPP_METERING_WORKING_WEIGHT
#define XPP_METERING_WORKING_WEIGHT 0x20
#endif
/* The scene report's secondary feature value and the copy stock publishes beside it (the X-S10 3.11
 * keeps the report's fields from +0x24 on 4 bytes lower: 0x240 and 0x23c). */
#ifndef XPP_METERING_REPORT_SECONDARY
#define XPP_METERING_REPORT_SECONDARY 0x244
#endif
#ifndef XPP_METERING_REPORT_SECONDARY_COPY
#define XPP_METERING_REPORT_SECONDARY_COPY 0x240
#endif

/* The idle live-view target substitution (report.c) is bound only where its register roles and
 * request predicate are checked: the X-T20 defines it by default. */
#if !defined(XPP_METERING_NO_PREVIEW_TARGET) && !defined(XPP_METERING_PREVIEW_TARGET)
#define XPP_METERING_PREVIEW_TARGET 1
#endif

#endif
