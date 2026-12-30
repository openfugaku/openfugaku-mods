/* A camera for host checks of a series: the platform part of capture-sequence,
 * camera-state and the UI task, on work's host clock. The check sets what the
 * photographer and stock do, presses the shutter and lets time pass. */
#ifndef FAKE_CAMERA_H
#define FAKE_CAMERA_H

#include "target/fm_capture_sequence_provider.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) \
    do { if (!(condition)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

struct FakeCamera {
    /* The photographer. */
    int mode;                   /* enum FM_CameraStateMode; set it with camera_mode */
    bool drive_single;          /* DRIVE is STILL IMAGE */
    bool covered;               /* a menu, Q or the DRIVE screen is over live view */
    unsigned int timer_ms;      /* SELF-TIMER */
    /* Each picture, from the end of its countdown. */
    unsigned int exposure_ms;
    unsigned int file_ms;       /* the file is numbered this long after the exposure */
    unsigned int finish_ms;     /* and stock takes a press again this long after that */
    bool no_file;               /* the SD card takes no file */
    /* What becomes of a press by a mod. */
    bool press_refused;         /* the full press never reaches stock */
    bool press_ignored;         /* stock takes no picture for it */
    /* The rest of the camera. */
    bool (*busy)(void);         /* something else keeps it from being at rest */
    bool ui_stalled;            /* the UI task runs nothing */
    /* What it did. */
    unsigned int pictures, files;       /* begun, saved */
    unsigned int presses, releases;     /* by a mod */
    bool shutter_down;                  /* by a mod */
};
extern struct FakeCamera camera;

/* Starts work, camera and events. Call it once, first. */
void camera_start(void);
/* The photographer presses the shutter button fully. */
void camera_shoot(void);
/* The countdown ends with no picture. */
void camera_cancel_timer(void);
/* REC, PLAYBACK, ... OTHER is the camera switching off. */
void camera_mode(int mode);
/* Time passes. A sleeping camera's timers stand still: change the mode without it. */
void camera_run(unsigned int ms);
/* The camera sleeps and wakes in REC. */
void camera_sleep(void);

#endif
